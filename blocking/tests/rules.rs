use rikka_blocking::{Rules, Verdict};

const RESOURCES: &str = r#"[
  {"name": "noop.js", "aliases": ["noopjs"], "kind": {"mime": "application/javascript"}, "content": "KCgpID0+IHt9KSgpOw=="},
  {"name": "mark.js", "kind": {"mime": "application/javascript"}, "content": "ZG9jdW1lbnQudGl0bGUgPSAne3sxfX0nOw=="}
]"#;

fn rules(list: &str) -> Rules {
    Rules::new([(list.to_owned(), false)], RESOURCES)
}

#[test]
fn requests_are_blocked_replaced_or_let_through() {
    let rules = rules("||ads.test^\n||metrics.test^$script,redirect=noopjs\n@@||ads.test/ok$image");
    let check = |url: &str, kind: &str| rules.check(url, "https://page.test/", kind);
    assert_eq!(check("https://ads.test/a.js", "script").0, Verdict::Block);
    assert_eq!(check("https://ads.test/ok.png", "image").0, Verdict::Allow);
    assert_eq!(check("https://page.test/a.js", "script").0, Verdict::Allow);
    let (verdict, replacement) = check("https://metrics.test/a.js", "script");
    assert_eq!(verdict, Verdict::Replace);
    assert!(replacement.is_some_and(|data| data.starts_with("data:application/javascript")));
}

#[test]
fn pages_get_their_own_and_the_generic_rules() {
    let rules = rules(
        "page.test##.banner\npage.test##+js(mark.js, marked)\n##.sponsored\n##.wanted\npage.test#@#.wanted\n@@||plain.test^$generichide",
    );
    let (style, script, exceptions) = rules.page("https://page.test/");
    assert_eq!(style, ".banner{display:none!important}\n");
    assert!(script.contains("document.title = 'marked'"), "{script}");
    let exceptions = exceptions.expect("generic rules apply");
    assert_eq!(
        rules.generic("sponsored\nwanted\nother", "", &exceptions),
        ".sponsored{display:none!important}\n"
    );
    assert_eq!(rules.page("https://plain.test/").2, None);
}
