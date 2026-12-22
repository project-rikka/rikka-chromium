//! The filter engine behind the C interface of `rikka/blocking/library.h`.
//!
//! Every function may run on any thread. Text goes in as UTF-8 and comes back through a sink,
//! which takes it before it returns.

use std::collections::HashSet;
use std::ffi::c_void;
use std::fmt::Write;
use std::slice;

use adblock::Engine;
use adblock::cosmetic_filter_cache::ProceduralOrActionFilter;
use adblock::lists::{FilterSet, ParseOptions};
use adblock::request::Request;
use adblock::resources::{PermissionMask, Resource};

const TRUSTED: PermissionMask = PermissionMask::from_bits(0b0000_0001);

/// Borrowed UTF-8.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Text {
    data: *const u8,
    length: usize,
}

impl Text {
    pub fn new(text: &str) -> Text {
        Text {
            data: text.as_ptr(),
            length: text.len(),
        }
    }

    /// # Safety
    /// The caller keeps `data` readable for `length` bytes while the text is in use.
    unsafe fn read<'a>(self) -> &'a str {
        if self.length == 0 {
            return "";
        }
        std::str::from_utf8(unsafe { slice::from_raw_parts(self.data, self.length) })
            .unwrap_or_default()
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct FilterList {
    pub text: Text,
    /// Whether the list may use scriptlets that reach into pages deeply.
    pub trusted: bool,
}

/// Receives one piece of an answer.
pub type Sink = extern "C" fn(context: *mut c_void, text: Text);

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Verdict {
    Allow = 0,
    Block = 1,
    /// The sink received the `data:` address of what stands in for the request.
    Replace = 2,
}

pub struct Rules {
    engine: Engine,
}

impl Rules {
    pub fn new(lists: impl IntoIterator<Item = (String, bool)>, resources: &str) -> Rules {
        let mut filters = FilterSet::new(false);
        for (text, trusted) in lists {
            let permissions = if trusted {
                TRUSTED
            } else {
                PermissionMask::default()
            };
            filters.add_filter_list(
                text,
                ParseOptions {
                    permissions,
                    ..ParseOptions::default()
                },
            );
        }
        let mut engine = Engine::new_with_filter_set(filters);
        engine.use_resources(serde_json::from_str::<Vec<Resource>>(resources).unwrap_or_default());
        Rules { engine }
    }

    pub fn check(&self, url: &str, source: &str, kind: &str) -> (Verdict, Option<String>) {
        let Ok(request) = Request::new(url, source, kind, "get") else {
            return (Verdict::Allow, None);
        };
        let result = self.engine.check_network_request(&request);
        match (result.should_block(), result.redirect) {
            (false, _) => (Verdict::Allow, None),
            (true, Some(replacement)) => (Verdict::Replace, Some(replacement)),
            (true, None) => (Verdict::Block, None),
        }
    }

    /// The style sheet and script of a page, and the selectors that its generic rules leave alone,
    /// one per line. No exceptions mean that the page takes no generic rules at all.
    pub fn page(&self, url: &str) -> (String, String, Option<String>) {
        let found = self.engine.url_cosmetic_resources(url);
        let mut style = String::new();
        for selector in &found.hide_selectors {
            hide(&mut style, selector);
        }
        let styled = found
            .procedural_actions
            .iter()
            .filter_map(|action| serde_json::from_str::<ProceduralOrActionFilter>(action).ok())
            .filter_map(|action| action.as_css());
        for (selector, declarations) in styled {
            let _ = writeln!(style, "{selector}{{{declarations}}}");
        }
        let exceptions = (!found.generichide).then(|| {
            let mut exceptions: Vec<String> = found.exceptions.into_iter().collect();
            exceptions.sort_unstable();
            exceptions.join("\n")
        });
        (style, found.injected_script, exceptions)
    }

    pub fn generic(&self, classes: &str, ids: &str, exceptions: &str) -> String {
        let exceptions: HashSet<String> = exceptions.lines().map(str::to_owned).collect();
        let mut style = String::new();
        for selector in
            self.engine
                .hidden_class_id_selectors(classes.lines(), ids.lines(), &exceptions)
        {
            hide(&mut style, &selector);
        }
        style
    }
}

/// One rule per selector, because an unknown selector voids the whole rule.
fn hide(style: &mut String, selector: &str) {
    let _ = writeln!(style, "{selector}{{display:none!important}}");
}

/// # Safety
/// `lists` holds `count` lists.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rikka_blocking_new(
    lists: *const FilterList,
    count: usize,
    resources: Text,
) -> *mut Rules {
    let lists = if count == 0 {
        &[]
    } else {
        unsafe { slice::from_raw_parts(lists, count) }
    };
    let lists = lists
        .iter()
        .map(|list| (unsafe { list.text.read() }.to_owned(), list.trusted));
    Box::into_raw(Box::new(Rules::new(lists, unsafe { resources.read() })))
}

/// # Safety
/// `rules` came from [`rikka_blocking_new`] and is not used again.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rikka_blocking_free(rules: *mut Rules) {
    drop(unsafe { Box::from_raw(rules) });
}

/// # Safety
/// `rules` came from [`rikka_blocking_new`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rikka_blocking_check(
    rules: *const Rules,
    url: Text,
    source: Text,
    kind: Text,
    sink: Sink,
    context: *mut c_void,
) -> Verdict {
    let rules = unsafe { &*rules };
    let (verdict, replacement) =
        rules.check(unsafe { url.read() }, unsafe { source.read() }, unsafe {
            kind.read()
        });
    if let Some(replacement) = replacement {
        sink(context, Text::new(&replacement));
    }
    verdict
}

/// Gives the sink the style sheet and the script, and then the exceptions if the page takes
/// generic rules.
///
/// # Safety
/// `rules` came from [`rikka_blocking_new`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rikka_blocking_page(
    rules: *const Rules,
    url: Text,
    sink: Sink,
    context: *mut c_void,
) {
    let (style, script, exceptions) = unsafe { &*rules }.page(unsafe { url.read() });
    sink(context, Text::new(&style));
    sink(context, Text::new(&script));
    if let Some(exceptions) = exceptions {
        sink(context, Text::new(&exceptions));
    }
}

/// Gives the sink the style sheet for classes and ids that a page uses, one per line.
///
/// # Safety
/// `rules` came from [`rikka_blocking_new`].
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rikka_blocking_generic(
    rules: *const Rules,
    classes: Text,
    ids: Text,
    exceptions: Text,
    sink: Sink,
    context: *mut c_void,
) {
    let style = unsafe { &*rules }.generic(
        unsafe { classes.read() },
        unsafe { ids.read() },
        unsafe { exceptions.read() },
    );
    sink(context, Text::new(&style));
}
