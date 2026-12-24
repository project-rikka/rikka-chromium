"""Drives a packed engine the way Rikka does: over its socket, with its frames in shared memory."""

import base64
import collections
import http.server
import json
import math
import mmap
import os
import selectors
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import urllib.parse
from pathlib import Path

from rikka.protocol import browser_pb2, engine_pb2, profile_pb2, surface_pb2, view_pb2

ENGINE = Path(os.environ["RIKKA_ENGINE"])
# With RIKKA_ENGINE_DEBUG set, a crash leaves its stack in the log.
DEBUGGER = [
    "gdb", "-batch", "-ex", "handle SIG34 SIGPIPE nostop noprint pass", "-ex", "run", "-ex", "bt 40", "--args",
] if "RIKKA_ENGINE_DEBUG" in os.environ else []
WIDTH, HEIGHT = 640, 480
MAX_PACKET = 64 * 1024 + 1
MAX_DESCRIPTORS = 16
PATIENCE_SECONDS = 60
SETTLING_SECONDS = 2

RED = (255, 0, 0)
GREEN = (0, 128, 0)
BLUE = (0, 0, 255)

LINUX_KEY_A = 30

STORE = "https://chromewebstore.google.com/"
UPDATES = "update.googleapis.com"
DICTIONARIES = "redirector.gvt1.com"
# What a check for updates could tell people apart by.
COUNTING = {"ping", "installdate", "iid", "events"}

PAGE = """<!doctype html>
<title>loaded</title>
<style>html, body { margin: 0; height: 100%; background: rgb(255, 0, 0) } input { opacity: 0 }</style>
<body><input autofocus>
<script>
  const input = document.querySelector("input");
  addEventListener("mousedown", (event) => {
    event.preventDefault();
    document.documentElement.style.background = document.body.style.background = "rgb(0, 128, 0)";
    input.focus();
  });
  input.addEventListener("input", () => document.title = `typed ${input.value}`);
</script>
"""

ASKING_PAGE = """<!doctype html>
<title>asking</title>
<body><a id="link" href="/linked">link</a> <a id="file" href="/file" download="note.txt">file</a>
<script>
  const ask = async (what) => document.title = `${what}: ${await questions[what]()}`;
  const questions = {
    dialog: () => prompt("name?", "nobody"),
    place: async () => (await navigator.permissions.query({name: "geolocation"})).state,
    notifications: () => Notification.requestPermission(),
    copied: async () => { await navigator.clipboard.writeText("from the page"); return "done"; },
    pasted: () => navigator.clipboard.readText(),
  };
</script>
"""

ADVERTISED_PAGE = """<!doctype html>
<title>page</title>
<script>if (window.early) document.title += " early"</script>
<script src="/ad.js"></script><script src="/hop"></script><script src="/metrics.js"></script>
<div class="banner">a</div><div class="sponsored">b</div>
<script>
  const later = document.createElement("div");
  later.className = "sponsored";
  document.body.append(later);
  const shown = () => [...document.querySelectorAll("div")].map((element) => getComputedStyle(element).display);
</script>
"""

CHOOSING_PAGE = """<!doctype html>
<title>choosing</title>
<select style="width: 300px"><option>one<option>two<option>three</select>
"""

SCROLLING_PAGE = """<!doctype html>
<title>scrolling</title>
<style>html, body { margin: 0; background: rgb(255, 0, 0) } div { width: 10px; height: 10000px }</style>
<div></div>
<script>
  let offsets = [], ended = false, turned;
  const look = (time) => { offsets.push([time / 1000, scrollY]); requestAnimationFrame(look); };
  requestAnimationFrame(look);
  addEventListener("scrollend", () => ended = true);
  addEventListener("wheel", (event) => turned = [event.deltaY, event.wheelDeltaY], {passive: true});
</script>
"""

STRICT_PAGE = """<!doctype html>
<meta http-equiv="Content-Security-Policy" content="default-src 'none'">
<title>strict</title>
"""

FILES = {
    "/strict": ("text/html", STRICT_PAGE),
    "/scrolling": ("text/html", SCROLLING_PAGE),
    "/choosing": ("text/html", CHOOSING_PAGE),
    "/asking": ("text/html", ASKING_PAGE),
    "/advertised": ("text/html", ADVERTISED_PAGE),
    "/ad.js": ("text/javascript", "document.title += ' ad'"),
    "/metrics.js": ("text/javascript", "document.title += ' metrics'"),
    "/file": ("application/octet-stream", PAGE),
}

EXTENSION = {
    "manifest.json": json.dumps({
        "manifest_version": 3,
        "name": "Rikka test",
        "version": "1",
        "content_scripts": [{"matches": ["http://127.0.0.1/extended*"], "js": ["content.js"], "run_at": "document_end"}],
        "background": {"service_worker": "background.js"},
        "action": {"default_title": "Press me", "default_popup": "popup.html"},
        "permissions": ["contextMenus"],
    }),
    "background.js": """
        chrome.runtime.onMessage.addListener((message, sender, respond) => respond(sender.tab.id));
        chrome.contextMenus.create({id: "extra", title: "Extra", contexts: ["all"]});
        chrome.contextMenus.onClicked.addListener((clicked, tab) =>
          chrome.tabs.update(tab.id, {url: clicked.pageUrl.replace("extended", "chosen")}));
    """,
    "popup.html": "<!doctype html><body style='width: 200px; height: 100px; background: rgb(0, 128, 0)'>",
    "content.js": """
        chrome.runtime.sendMessage("tab").then((tab) => {
          document.documentElement.style.background = document.body.style.background = "rgb(0, 0, 255)";
          document.title = `extended ${tab}`;
        });
    """,
}


class Pages(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        kind, text = FILES.get(self.path, ("text/html", PAGE))
        body = text.encode()
        if self.path == "/hop":
            self.send_response(302)
            self.send_header("Location", "/ad.js")
        elif self.path == "/secret" and "Authorization" not in self.headers:
            self.send_response(401)
            self.send_header("WWW-Authenticate", 'Basic realm="tests"')
        else:
            self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass


class Proxy(http.server.BaseHTTPRequestHandler):
    """Notes what the engine asks of the internet, and answers nothing."""

    def refuse(self):
        host = self.path.partition(":")[0] if self.command == "CONNECT" else urllib.parse.urlsplit(self.path).hostname
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        self.server.asked.append((host, body))
        self.send_error(502)

    do_CONNECT = do_GET = do_POST = refuse

    def log_message(self, *_):
        pass


def receive(connection, message):
    packet, descriptors, _, _ = socket.recv_fds(connection, MAX_PACKET, MAX_DESCRIPTORS)
    if not packet:
        return None
    if packet[0] == 1:
        memory = descriptors.pop()
        message.ParseFromString(os.pread(memory, os.fstat(memory).st_size, 0))
        os.close(memory)
    else:
        message.ParseFromString(packet[1:])
    return descriptors


class Surface:
    """Takes up every frame at once and keeps the color in the middle of the latest."""

    def __init__(self, connection):
        self.connection = connection
        self.buffers = {}
        self.color = None

    def handle(self):
        message = surface_pb2.FromSurface()
        descriptors = receive(self.connection, message)
        if descriptors is None:
            return False
        kind = message.WhichOneof("message")
        if kind == "buffer":
            buffer = message.buffer
            memory = descriptors[buffer.memory.fd]
            pixels = mmap.mmap(memory, buffer.memory.stride * buffer.height, prot=mmap.PROT_READ)
            self.buffers[buffer.buffer] = (buffer, pixels)
        elif kind == "buffer_dropped":
            self.buffers.pop(message.buffer_dropped.buffer)
        elif kind == "frame":
            buffer, pixels = self.buffers[message.frame.buffer]
            middle = buffer.height // 2 * buffer.memory.stride + buffer.width // 2 * 4
            blue, green, red, _ = pixels[middle:middle + 4]
            self.color = (red, green, blue)
            self.reply(latched=surface_pb2.FrameLatched(frame=message.frame.frame))
            self.reply(presented=surface_pb2.FramePresented(
                frame=message.frame.frame, time=time.monotonic_ns(), refresh=16_666_667))
        for descriptor in descriptors:
            os.close(descriptor)
        return True

    def reply(self, **message):
        self.connection.send(b"\0" + surface_pb2.ToSurface(**message).SerializeToString())


class Host:
    def __init__(self, folder, *switches):
        self.log = folder / "log"
        ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.connection = ours
        environment = os.environ | {"RIKKA_ENGINE_SOCKET": str(theirs.fileno())}
        command = [
            *DEBUGGER, str(ENGINE / "chrome"),
            f"--user-data-dir={folder}/profile", "--no-startup-window", "--no-first-run", "--no-sandbox",
            "--disable-gpu", "--password-store=basic", "--enable-unsafe-extension-debugging", "--enable-logging=stderr",
            *switches,
        ]
        with self.log.open("wb") as log:
            self.process = subprocess.Popen(
                command, env=environment, pass_fds=[theirs.fileno()], stdout=log, stderr=log)
        theirs.close()
        self.selector = selectors.DefaultSelector()
        self.selector.register(ours, selectors.EVENT_READ, self.handle)
        self.messages = []
        self.surfaces = {}
        self.tabs = collections.defaultdict(browser_pb2.TabState)
        self.views = {}
        self.targets = {}
        self.published = {}
        self.devtools_calls = 0
        screen = view_pb2.Screen(
            bounds=view_pb2.Rect(width=1920, height=1080), scale=1, refresh_rate=60)
        self.send(start=engine_pb2.Start(screens=[screen]))

    def fail(self, reason):
        if DEBUGGER:
            self.process.wait(PATIENCE_SECONDS)
        seen = "\n".join(str(message) for message in self.messages[-20:])
        log = "\n".join(line for line in self.log.read_text(errors="replace").splitlines() if "dbus" not in line)
        raise AssertionError(f"{reason}\nengine status: {self.process.poll()}\nmessages:\n{seen}\nlog:\n{log}")

    def close(self):
        self.connection.close()
        status = self.process.wait(PATIENCE_SECONDS)
        return status

    def send(self, descriptors=(), **message):
        socket.send_fds(self.connection, [b"\0" + engine_pb2.ToEngine(**message).SerializeToString()], descriptors)

    def handle(self):
        message = engine_pb2.FromEngine()
        descriptors = receive(self.connection, message)
        if descriptors is None:
            self.fail("the engine closed its connection")
        kind = message.WhichOneof("message")
        if kind == "surface_opened":
            connection = socket.socket(fileno=descriptors[message.surface_opened.fd])
            connection.setblocking(True)
            surface = Surface(connection)
            self.surfaces[message.surface_opened.view] = surface
            self.selector.register(
                connection, selectors.EVENT_READ,
                lambda: surface.handle() or self.selector.unregister(connection))
        elif kind == "selection_published":
            self.published = {data.mime_type: read(descriptors[data.fd]) for data in message.selection_published.data}
        for descriptor in descriptors if kind != "surface_opened" else ():
            os.close(descriptor)
        if kind == "tab_opened":
            self.views[message.tab_opened.tab] = message.tab_opened.view
            self.targets[message.tab_opened.tab] = message.tab_opened.target
        elif kind == "tab_changed" and message.tab_changed.HasField("state"):
            self.tabs[message.tab_changed.tab] = message.tab_changed.state
        self.messages.append(message)

    def wait(self, what, condition):
        deadline = time.monotonic() + PATIENCE_SECONDS
        while not (result := condition()):
            remaining = deadline - time.monotonic()
            if remaining <= 0 or self.process.poll() is not None:
                self.fail(f"no {what}")
            for key, _ in self.selector.select(min(remaining, 1)):
                key.data()
        return result

    def message(self, kind):
        return self.wait(kind, lambda: next(
            (getattr(message, kind) for message in self.messages if message.HasField(kind)), None))

    def color(self, tab):
        surface = self.surfaces.get(self.views[tab])
        return surface and surface.color

    def open(self, url, window_key=1, **options):
        """Opens the page in a tab and shows its view; returns the tab."""
        self.messages.clear()
        self.send(open_tab={"request": 7, "window_key": window_key, "url": url, "active": True, **options})
        opened = self.message("tab_opened")
        assert opened.request == 7
        self.show(opened.view)
        return opened.tab

    def show(self, view):
        self.send(configure_view={
            "view": view, "bounds": {"width": WIDTH, "height": HEIGHT}, "scale": 1, "visible": True})
        self.send(focus_view={"view": view, "focused": True})

    def request(self, kind):
        """The engine's latest question of the kind."""
        return self.wait(kind, lambda: next(
            (message.request for message in reversed(self.messages)
             if message.HasField("request") and message.request.HasField(kind)), None))

    def answer(self, request, **content):
        self.send(answer={"request": request.request, **content})

    def ask(self, tab, what):
        """Has the page of ASKING_PAGE put one of its questions."""
        # A dialog holds the script up, and with it the answer to a call that ran it.
        self.evaluate(tab, f"void setTimeout(() => ask('{what}'))")

    def title(self, tab, title):
        self.wait(title, lambda: self.tabs[tab].title == title)

    def click(self, tab, button="BUTTON_PRIMARY"):
        for kind in ("KIND_MOVE", "KIND_PRESS", "KIND_RELEASE"):
            self.send(pointer={
                "view": self.views[tab], "time": time.monotonic_ns(), "kind": kind,
                "position": {"x": WIDTH / 2, "y": HEIGHT / 2},
                "button": "BUTTON_UNSPECIFIED" if kind == "KIND_MOVE" else button})

    def type_a(self, tab):
        for pressed in (True, False):
            self.send(key={
                "view": self.views[tab], "time": time.monotonic_ns(), "pressed": pressed,
                "code": LINUX_KEY_A, "key": "a"})

    def devtools(self, method, session=None, **parameters):
        """Calls a DevTools method, of the browser without a session."""
        self.devtools_calls += 1
        call = {"id": self.devtools_calls, "method": method, "params": parameters}
        self.send(devtools={"message": json.dumps(call | ({"sessionId": session} if session else {}))})
        answer = self.wait(method, lambda: next(
            (answer for message in self.messages if message.HasField("devtools")
             and (answer := json.loads(message.devtools.message)).get("id") == call["id"]), None))
        assert "error" not in answer, answer
        return answer["result"]

    def devtools_event(self, method):
        """The latest event of the kind."""
        return self.wait(method, lambda: next(
            (event["params"] for message in reversed(self.messages) if message.HasField("devtools")
             and (event := json.loads(message.devtools.message)).get("method") == method), None))

    def attach(self, tab):
        return self.devtools("Target.attachToTarget", targetId=self.targets[tab], flatten=True)["sessionId"]

    def evaluate(self, tab, expression, gesture=True):
        session = self.attach(tab)
        evaluated = self.devtools("Runtime.evaluate", session, expression=expression, userGesture=gesture)
        return evaluated["result"].get("value")


def read(descriptor):
    return os.pread(descriptor, os.fstat(descriptor).st_size, 0)


def memory_file(data):
    descriptor = os.memfd_create("test")
    os.write(descriptor, data)
    return descriptor


class EngineTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Pages)
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()
        cls.origin = f"http://127.0.0.1:{cls.server.server_port}"

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()

    def setUp(self):
        self.start()

    def start(self, *switches):
        folder = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.host = Host(self.folder, *switches)
        self.addCleanup(self.host.process.kill)
        self.host.message("ready")

    def test_page_is_shown_and_takes_input(self):
        host = self.host
        tab = host.open(f"{self.origin}/page")
        host.wait("red page", lambda: host.color(tab) == RED)
        self.assertEqual(host.tabs[tab].title, "loaded")
        host.click(tab)
        host.wait("green page", lambda: host.color(tab) == GREEN)
        host.type_a(tab)
        host.wait("typed text", lambda: host.tabs[tab].title == "typed a")
        host.send(commit_text={"view": host.views[tab], "text": "六花"})
        host.wait("composed text", lambda: host.tabs[tab].title == "typed a六花")

    def install_extension(self):
        extension = self.folder / "extension"
        extension.mkdir()
        for name, text in EXTENSION.items():
            (extension / name).write_text(text)
        return self.host.devtools("Extensions.loadUnpacked", path=str(extension))["id"]

    def test_extension_changes_page_and_shows_popup(self):
        host = self.host
        extension = self.install_extension()
        listed = host.wait("installed extension", lambda: next(
            (entry for message in host.messages for entry in message.extensions.extensions), None))
        self.assertEqual((listed.extension, listed.name, listed.enabled), (extension, "Rikka test", True))
        tab = host.open(f"{self.origin}/extended")
        host.wait("blue page", lambda: host.color(tab) == BLUE)
        host.title(tab, f"extended {tab}")

        action = host.wait("button", lambda: next(
            (action for message in host.messages for action in message.extension_actions.actions), None))
        self.assertEqual((action.title, action.enabled), ("Press me", True))
        host.messages.clear()
        host.send(click_extension={"tab": tab, "extension": extension})
        popup = host.message("view_opened")
        self.assertEqual(popup.parent, host.views[tab])

    def test_list_of_page_belongs_to_it(self):
        host = self.host
        tab = host.open(f"{self.origin}/choosing")
        host.title(tab, "choosing")
        host.messages.clear()
        host.evaluate(tab, "void document.querySelector('select').showPicker()")
        popup = host.message("view_opened")
        self.assertEqual((popup.kind, popup.parent), (view_pb2.ViewOpened.KIND_MENU, host.views[tab]))
        host.send(configure_view={"view": popup.view, "bounds": popup.bounds, "scale": 1, "visible": True})
        host.wait("drawn list", lambda: popup.view in host.surfaces and host.surfaces[popup.view].color)

    def test_menu_holds_items_of_extension(self):
        host = self.host
        self.install_extension()
        tab = host.open(f"{self.origin}/extended")
        host.title(tab, f"extended {tab}")
        # A page takes no input before it is painted.
        host.wait("blue page", lambda: host.color(tab) == BLUE)
        host.click(tab, "BUTTON_SECONDARY")
        request = host.request("menu")
        self.assertEqual(request.menu.view, host.views[tab])
        extra = next(item for item in request.menu.items if item.label == "Extra")
        self.assertTrue(extra.foreign)
        host.answer(request, menu={"command": extra.command})
        host.wait("chosen page", lambda: host.tabs[tab].url == f"{self.origin}/chosen")

    def test_host_answers_what_page_asks(self):
        host = self.host
        tab = host.open(f"{self.origin}/asking")
        host.title(tab, "asking")

        host.ask(tab, "dialog")
        dialog = host.request("dialog")
        self.assertEqual((dialog.dialog.message, dialog.dialog.default_text), ("name?", "nobody"))
        host.answer(dialog, dialog={"text": "六花"})
        host.title(tab, "dialog: 六花")

        host.ask(tab, "notifications")
        permission = host.request("permission")
        self.assertEqual([wanted.name for wanted in permission.permission.permissions], ["notifications"])
        host.answer(permission, permission={"decision": "DECISION_ALLOW"})
        host.title(tab, "notifications: granted")
        host.send(list_permissions={"request": 3})
        kept = [(entry.name, entry.origin) for entry in host.message("permissions").entries]
        self.assertIn(("notifications", self.origin), kept)

        host.send(set_permission={"name": "geolocation", "origin": self.origin, "permission": "PERMISSION_BLOCK"})
        host.ask(tab, "place")
        host.title(tab, "place: denied")

    def test_filter_lists_block_replace_and_hide(self):
        host = self.host
        lists = "/ad.js$script\n/metrics.js$script,redirect=mark.js\n127.0.0.1##.banner\n##.sponsored\n127.0.0.1##+js(early.js)"
        resources = json.dumps([{
            "name": name, "kind": {"mime": "application/javascript"},
            "content": base64.b64encode(script.encode()).decode(),
        } for name, script in (("mark.js", "document.title += ' replaced'"), ("early.js", "window.early = true"))])

        def shows(expected):
            """Loads the page anew, and waits for what hides later elements, which comes after them."""
            host.messages.clear()
            host.evaluate(tab, "location.reload()")
            host.message("navigation_finished")
            deadline = time.monotonic() + SETTLING_SECONDS
            while time.monotonic() < deadline:
                shown.append(host.evaluate(
                    tab, "document.readyState === 'complete' && [document.title, ...shown()].join()"))
                if shown[-1] == expected:
                    return True
            return False

        def wait_for(expected):
            """Lists compile in the background."""
            deadline = time.monotonic() + PATIENCE_SECONDS
            while not shows(expected):
                self.assertLess(time.monotonic(), deadline, shown[-1])

        shown = []
        tab = host.open(f"{self.origin}/advertised")
        host.title(tab, "page ad ad metrics")
        descriptors = [memory_file(text.encode()) for text in (lists, resources)]
        host.send(descriptors, set_filter_lists={"lists": [{"fd": 0}], "resources": 1})
        host.send(configure_blocking={"enabled": True})
        wait_for("page early replaced,none,none,none")
        host.wait("count", lambda: host.tabs[tab].blocked == 3)
        host.send(configure_blocking={"enabled": True, "allowed_sites": ["127.0.0.1"]})
        wait_for("page ad ad metrics,block,block,block")

    def test_incognito_keeps_its_permissions_apart(self):
        host = self.host
        tab = host.open(f"{self.origin}/asking", window_key=2, incognito=True)
        host.title(tab, "asking")
        host.send(set_permission={
            "name": "notifications", "origin": self.origin, "permission": "PERMISSION_ALLOW", "incognito": True})
        for request, incognito in ((4, True), (5, False)):
            host.messages.clear()
            host.send(list_permissions={"request": request, "incognito": incognito})
            kept = [(entry.name, entry.origin) for entry in host.message("permissions").entries]
            self.assertEqual(("notifications", self.origin) in kept, incognito)

    def test_devtools_dock_to_page(self):
        host = self.host
        tab = host.open(f"{self.origin}/page")
        host.wait("red page", lambda: host.color(tab) == RED)
        self.assertEqual(host.evaluate(tab, "innerWidth"), WIDTH)
        host.send(command_tab={"tab": tab, "command": "COMMAND_TOGGLE_DEVTOOLS"})
        host.wait("narrower page", lambda: host.evaluate(tab, "innerWidth * innerHeight") < WIDTH * HEIGHT)
        host.send(command_tab={"tab": tab, "command": "COMMAND_TOGGLE_DEVTOOLS"})
        host.wait("whole page", lambda: host.evaluate(tab, "innerWidth * innerHeight") == WIDTH * HEIGHT)

    def test_host_answers_password(self):
        host = self.host
        tab = host.open(f"{self.origin}/secret")
        request = host.request("sign_in")
        self.assertEqual((request.sign_in.origin, request.sign_in.realm), (self.origin, "tests"))
        host.answer(request, sign_in={"username": "a", "password": "b"})
        host.wait("red page", lambda: host.color(tab) == RED)

    def test_host_decides_about_links(self):
        host = self.host
        tab = host.open(f"{self.origin}/asking", asks_navigation=True)
        host.title(tab, "asking")
        host.evaluate(tab, "document.querySelector('#link').click()")
        refused = host.request("navigation")
        self.assertEqual(refused.navigation.url, f"{self.origin}/linked")
        host.answer(refused)
        host.evaluate(tab, "document.title = 'stayed'")
        host.title(tab, "stayed")
        host.evaluate(tab, "document.querySelector('#link').click()")
        host.wait("another question", lambda: host.request("navigation").request != refused.request)
        host.answer(host.request("navigation"), navigation=True)
        host.wait("red page", lambda: host.color(tab) == RED)

    def test_clipboard_goes_both_ways(self):
        host = self.host
        tab = host.open(f"{self.origin}/asking")
        host.title(tab, "asking")
        host.ask(tab, "copied")
        host.title(tab, "copied: done")
        host.wait("copied text", lambda: host.published.get("text/plain;charset=utf-8") == b"from the page")

        text = "text/plain;charset=utf-8"
        host.send(selection_offered={"mime_types": [text]})
        host.send(set_permission={"name": "clipboard", "origin": self.origin, "permission": "PERMISSION_ALLOW"})
        host.ask(tab, "pasted")
        wanted = host.message("selection_wanted")
        self.assertEqual(wanted.mime_type, text)
        descriptor = memory_file("外から".encode())
        host.send([descriptor], selection_data={"request": wanted.request, "fd": 0})
        os.close(descriptor)
        host.title(tab, "pasted: 外から")

    def test_download_is_reported(self):
        host = self.host
        host.send(set_preference={"name": "download.default_directory", "value": json.dumps(str(self.folder))})
        for incognito in (False, True):
            tab = host.open(f"{self.origin}/asking", window_key=1 + incognito, incognito=incognito)
            host.title(tab, "asking")
            host.evaluate(tab, "document.querySelector('#file').click()")
            finished = host.wait("finished download", lambda: next(
                (message.download_changed for message in host.messages
                 if message.download_changed.state == profile_pb2.DownloadChanged.STATE_FINISHED), None))
            self.assertEqual(finished.incognito, incognito)
            saved = Path(finished.path.decode())
            self.assertEqual(saved.parent, self.folder)
            self.assertEqual(saved.read_text(), PAGE)

    def test_saved_tab_comes_back(self):
        host = self.host
        tab = host.open(f"{self.origin}/first")
        host.wait("red page", lambda: host.color(tab) == RED)
        host.send(navigate={"tab": tab, "url": f"{self.origin}/second"})
        host.wait("way back", lambda: host.tabs[tab].can_go_back)
        host.send(save_tab={"tab": tab})
        saved = host.message("tab_saved").saved
        restored = host.open("", window_key=2, saved=saved)
        host.wait("restored page", lambda: host.tabs[restored].url == f"{self.origin}/second")
        self.assertTrue(host.tabs[restored].can_go_back)

    def test_tabs_open_switch_move_and_close(self):
        host = self.host
        first = host.open(f"{self.origin}/first")
        host.wait("red page", lambda: host.color(first) == RED)
        window = host.message("window_opened").window
        second = host.open(f"{self.origin}/second")
        opened = host.message("tab_opened")
        self.assertEqual((opened.window, opened.index), (window, 1))
        host.messages.clear()
        host.devtools("Target.activateTarget", targetId=host.targets[first])
        self.assertEqual(host.message("tab_activated").tab, first)

        host.messages.clear()
        host.send(move_tab={"tab": first, "window_key": 2, "index": 0})
        self.assertEqual(host.message("window_opened").window_key, 2)

        host.messages.clear()
        host.send(close_tab={"tab": second})
        self.assertEqual(host.message("tab_closed").tab, second)
        self.assertEqual(host.message("window_closed").window, window)
        host.click(first)
        host.wait("green page", lambda: host.color(first) == GREEN)

    def test_tab_opens_beside_a_search(self):
        host = self.host
        first = host.open(f"{self.origin}/first")
        host.wait("red page", lambda: host.color(first) == RED)
        host.send(find={"tab": first, "text": "first"})
        host.wait("search", lambda: next(
            (message.find_result for message in host.messages if message.find_result.final), None))
        second = host.open(f"{self.origin}/second", active=False)
        host.wait("second page", lambda: host.tabs[second].url == f"{self.origin}/second")
        host.click(first)
        host.wait("green page", lambda: host.color(first) == GREEN)

    def test_page_enters_and_leaves_fullscreen(self):
        host = self.host
        tab = host.open(f"{self.origin}/")
        host.wait("red page", lambda: host.color(tab) == RED)
        host.messages.clear()
        host.evaluate(tab, """
            document.onfullscreenchange = () => document.title = document.fullscreenElement ? "whole" : "part";
            void document.documentElement.requestFullscreen()""")
        requested = lambda fullscreen: any(
            message.view_requested.HasField("fullscreen") and message.view_requested.fullscreen == fullscreen
            for message in host.messages)
        host.wait("request for fullscreen", lambda: requested(True))
        host.send(configure_view={
            "view": host.views[tab], "bounds": {"width": 2 * WIDTH, "height": 2 * HEIGHT}, "scale": 1,
            "visible": True, "fullscreen": True})
        host.title(tab, "whole")
        host.wait("fullscreen tab", lambda: host.tabs[tab].fullscreen)

        host.messages.clear()
        host.send(command_tab={"tab": tab, "command": "COMMAND_EXIT_FULLSCREEN"})
        host.wait("request to leave fullscreen", lambda: requested(False))
        host.title(tab, "part")
        host.wait("windowed tab", lambda: not host.tabs[tab].fullscreen)

    def script_message(self, handler):
        return self.host.wait(handler, lambda: next(
            (message.script_message for message in self.host.messages
             if message.script_message.handler == handler), None))

    def test_scripts_of_host_talk_with_it(self):
        host = self.host
        tab = host.open("")
        host.send(set_user_content={"tab": tab, "content": {
            "scripts": [
                {"source": "window.early = document.title === ''; window.unseen = 1"},
                {"world": "ours", "at_end": True, "source": """
                    rikka.messageHandlers.ask.postMessage({title: document.title, unseen: typeof unseen})
                      .then((answer) => document.title = answer.name(answer.start));
                    rikka.messageHandlers.tell.postMessage("told");
                """},
            ],
            "styles": [{"id": "tint", "source": "html { color: rgb(1, 2, 3) }"}],
            "handlers": [{"name": "ask", "world": "ours", "replies": True}, {"name": "tell", "world": "ours"}],
        }})
        host.send(navigate={"tab": tab, "url": f"{self.origin}/strict"})
        asked = self.script_message("ask")
        self.assertEqual(json.loads(asked.body), {"title": "strict", "unseen": "undefined"})
        self.assertEqual((asked.url, asked.top_frame), (f"{self.origin}/strict", True))
        self.assertEqual((json.loads(self.script_message("tell").body), self.script_message("tell").message), ("told", 0))
        host.send(answer_script={"message": asked.message, "answer": "{start: 'na', name: (text) => text + 'med'}"})
        host.title(tab, "named")

        def evaluated(source, world=""):
            host.messages.clear()
            host.send(evaluate={"request": 5, "tab": tab, "world": world, "source": source})
            answer = host.message("evaluated")
            return answer.failed or json.loads(answer.result)

        self.assertEqual(evaluated("[early, typeof rikka]"), [True, "undefined"])
        self.assertEqual(evaluated("Promise.resolve(typeof rikka)", "ours"), "object")
        self.assertIs(evaluated("throw new Error('no')"), True)
        self.assertIs(evaluated("Promise.reject('no')"), True)
        self.assertEqual(evaluated("getComputedStyle(document.documentElement).color"), "rgb(1, 2, 3)")
        host.send(set_user_content={"tab": tab, "content": {}})
        self.assertEqual(evaluated("getComputedStyle(document.documentElement).color"), "rgb(0, 0, 0)")

    def test_media_types_are_supported(self):
        host = self.host
        tab = host.open(f"{self.origin}/asking")
        host.title(tab, "asking")
        for media in (
            'video/mp4; codecs="avc1.640028"',
            'video/mp4; codecs="av01.0.08M.08"',
            'video/webm; codecs="vp9"',
            'audio/mp4; codecs="mp4a.40.2"',
            'audio/webm; codecs="opus"',
        ):
            with self.subTest(media):
                self.assertTrue(host.evaluate(tab, f"MediaSource.isTypeSupported({json.dumps(media)})"))

    def test_pages_follow_appearance(self):
        host = self.host
        host.send(set_appearance={"dark": True})
        tab = host.open(f"{self.origin}/asking")
        dark = "matchMedia('(prefers-color-scheme: dark)').matches"
        host.wait("dark page", lambda: host.evaluate(tab, dark))
        host.send(set_appearance={"dark": False})
        host.wait("light page", lambda: not host.evaluate(tab, dark))

    def test_blocked_popup_opens_later(self):
        host = self.host
        tab = host.open(f"{self.origin}/asking")
        host.title(tab, "asking")
        host.evaluate(tab, "void open('/second')", gesture=False)
        host.wait("blocked popup", lambda: host.tabs[tab].blocked_popups == 1)
        host.messages.clear()
        host.send(command_tab={"tab": tab, "command": "COMMAND_OPEN_BLOCKED_POPUPS"})
        self.assertEqual(host.message("tab_opened").opener, tab)
        host.wait("no blocked popup", lambda: host.tabs[tab].blocked_popups == 0)

    def test_only_updates_reach_the_internet(self):
        proxy = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Proxy)
        proxy.asked = []
        threading.Thread(target=proxy.serve_forever, daemon=True).start()
        self.addCleanup(proxy.shutdown)
        self.start(f"--proxy-server=http://127.0.0.1:{proxy.server_port}", "--component-updater=fast-update")
        host = self.host
        host.title(host.open(f"{self.origin}/page"), "loaded")
        checked = host.wait("check for updates", lambda: next(
            (body for asked, body in proxy.asked if asked == UPDATES and body), None))
        for component in json.loads(checked)["request"]["apps"]:
            self.assertFalse(COUNTING & component.keys(), component)
        time.sleep(SETTLING_SECONDS)
        self.assertLessEqual({asked for asked, _ in proxy.asked}, {UPDATES, DICTIONARIES})

    def test_store_may_install_extensions(self):
        host = self.host
        tab = host.open(f"{self.origin}/page")
        host.title(tab, "loaded")
        session = host.attach(tab)
        host.devtools("Fetch.enable", session, patterns=[{"urlPattern": f"{STORE}*"}])
        host.evaluate(tab, f"void setTimeout(() => location = '{STORE}')")
        paused = host.devtools_event("Fetch.requestPaused")
        host.devtools(
            "Fetch.fulfillRequest", session, requestId=paused["requestId"], responseCode=200,
            responseHeaders=[{"name": "Content-Type", "value": "text/html"}],
            body=base64.b64encode(b"<title>store</title>").decode())
        host.title(tab, "store")
        self.assertEqual(host.evaluate(tab, "typeof chrome.webstorePrivate"), "object")

    def open_scrolling(self):
        """Opens a long page under springs so soft that frames show how they move: at rates of 4/s and 2/s."""
        self.start("--enable-features=ToolkitScroll:scroll_stiffness/16/coast_stiffness/4")
        tab = self.host.open(f"{self.origin}/scrolling")
        # Input finds the page only once it is drawn.
        self.host.wait("red page", lambda: self.host.color(tab) == RED)
        return tab

    def scroll(self, tab, move):
        """Has something move the page, and returns when it was where."""
        host = self.host
        host.evaluate(tab, "void (offsets = [], ended = false)")
        move()
        host.wait("end of the scroll", lambda: host.evaluate(tab, "ended"))
        return json.loads(host.evaluate(tab, "JSON.stringify([...offsets, [performance.now() / 1000, scrollY]])"))

    def turn_wheel(self, tab, delta):
        self.host.send(wheel={
            "view": self.host.views[tab], "time": time.monotonic_ns(), "position": {"x": WIDTH / 2, "y": HEIGHT / 2},
            "notches_y": 120, "delta": {"y": delta}})

    def stroke(self, tab, distance, speed):
        for phase, delta in (("PHASE_MOVE", distance), ("PHASE_FLING", speed)):
            self.host.send(touchpad_scroll={
                "view": self.host.views[tab], "time": time.monotonic_ns(), "phase": phase,
                "position": {"x": WIDTH / 2, "y": HEIGHT / 2}, "delta": {"y": delta}})

    @staticmethod
    def seconds_between(offsets, start, end):
        """How long the page took from one share of its way to another."""
        origin, target = offsets[0][1], offsets[-1][1]
        reached = lambda share: next(at for at, offset in offsets if (offset - origin) / (target - origin) >= share)
        return reached(end) - reached(start)

    def test_wheel_sets_off_at_full_speed_and_eases_out(self):
        tab = self.open_scrolling()
        offsets = self.scroll(tab, lambda: self.turn_wheel(tab, 400))
        self.assertEqual(offsets[-1][1], 400)
        self.assertEqual(json.loads(self.host.evaluate(tab, "JSON.stringify(turned)")), [400, -120])
        self.assertAlmostEqual(self.seconds_between(offsets, 0.1, 0.9), math.log(9) / 4, delta=0.1)

    def test_smooth_jump_eases_in_and_out(self):
        tab = self.open_scrolling()
        offsets = self.scroll(tab, lambda: self.host.evaluate(tab, "scrollTo({top: 1000, behavior: 'smooth'})"))
        self.assertEqual(offsets[-1][1], 1000)
        # (1 + x) * exp(-x) is 0.9 at 0.532 and 0.1 at 3.890.
        self.assertAlmostEqual(self.seconds_between(offsets, 0.1, 0.9), (3.890 - 0.532) / 4, delta=0.1)

    def test_touchpad_coasts_until_a_press(self):
        tab = self.open_scrolling()
        offsets = self.scroll(tab, lambda: self.stroke(tab, 100, 1000))
        self.assertAlmostEqual(offsets[-1][1], 100 + 1000 / 2, delta=1)

        def stopped():
            self.stroke(tab, 100, 4000)
            self.host.wait("coasting page", lambda: self.host.evaluate(tab, "scrollY") > 1000)
            self.host.click(tab)

        offsets = self.scroll(tab, stopped)
        self.assertLess(offsets[-1][1], 600 + 100 + 4000 / 2 - 100)

    def test_scrolled_distance_follows_scale(self):
        tab = self.open_scrolling()
        self.host.send(configure_view={
            "view": self.host.views[tab], "bounds": {"width": 2 * WIDTH, "height": 2 * HEIGHT}, "scale": 2,
            "visible": True})
        self.host.wait("scaled page", lambda: self.host.evaluate(tab, "devicePixelRatio") == 2)
        self.assertEqual(self.scroll(tab, lambda: self.turn_wheel(tab, 400))[-1][1], 200)
        self.assertAlmostEqual(self.scroll(tab, lambda: self.stroke(tab, 200, 0))[-1][1], 300, delta=1)

    def test_engine_ends_with_host(self):
        self.assertEqual(self.host.close(), 0)


if __name__ == "__main__":
    unittest.main(argv=sys.argv, verbosity=2, warnings="ignore")
