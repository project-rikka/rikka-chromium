"""Drives a packed engine the way Rikka does: over its socket, with its frames in shared memory."""

import http.server
import json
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
from pathlib import Path

from rikka.protocol import engine_pb2, surface_pb2, view_pb2

ENGINE = Path(os.environ["RIKKA_ENGINE"])
# With RIKKA_ENGINE_DEBUG set, a crash leaves its stack in the log.
DEBUGGER = [
    "gdb", "-batch", "-ex", "handle SIG34 SIGPIPE nostop noprint pass", "-ex", "run", "-ex", "bt 40", "--args",
] if "RIKKA_ENGINE_DEBUG" in os.environ else []
WIDTH, HEIGHT = 640, 480
MAX_PACKET = 64 * 1024 + 1
MAX_DESCRIPTORS = 16
PATIENCE_SECONDS = 60

RED = (255, 0, 0)
GREEN = (0, 128, 0)
BLUE = (0, 0, 255)

LINUX_KEY_A = 30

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

EXTENSION = {
    "manifest.json": json.dumps({
        "manifest_version": 3,
        "name": "Rikka test",
        "version": "1",
        "content_scripts": [{"matches": ["http://127.0.0.1/extended*"], "js": ["content.js"], "run_at": "document_end"}],
        "background": {"service_worker": "background.js"},
    }),
    "background.js": """
        chrome.runtime.onMessage.addListener((message, sender, respond) => respond(sender.tab.id));
    """,
    "content.js": """
        chrome.runtime.sendMessage("tab").then((tab) => {
          document.documentElement.style.background = document.body.style.background = "rgb(0, 0, 255)";
          document.title = `extended ${tab}`;
        });
    """,
}


class Pages(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        body = PAGE.encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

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
    def __init__(self, folder):
        self.log = folder / "log"
        ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.connection = ours
        commands, self.devtools_in = os.pipe()
        self.devtools_out, answers = os.pipe()
        environment = os.environ | {"RIKKA_ENGINE_SOCKET": str(theirs.fileno())}
        command = [
            "bash", "-c", f'exec "$0" "$@" 3<&{commands} 4>&{answers}', *DEBUGGER, str(ENGINE / "chrome"),
            f"--user-data-dir={folder}/profile", "--no-startup-window", "--no-first-run", "--no-sandbox",
            "--disable-gpu", "--password-store=basic", "--remote-debugging-pipe",
            "--enable-unsafe-extension-debugging", "--enable-logging=stderr",
        ]
        with self.log.open("wb") as log:
            self.process = subprocess.Popen(
                command, env=environment, pass_fds=[theirs.fileno(), commands, answers], stdout=log, stderr=log)
        theirs.close()
        os.close(commands)
        os.close(answers)
        self.selector = selectors.DefaultSelector()
        self.selector.register(ours, selectors.EVENT_READ, self.handle)
        self.messages = []
        self.surfaces = {}
        self.tabs = {}
        self.views = {}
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
        os.close(self.devtools_in)
        os.close(self.devtools_out)
        return status

    def send(self, **message):
        self.connection.send(b"\0" + engine_pb2.ToEngine(**message).SerializeToString())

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
        else:
            for descriptor in descriptors:
                os.close(descriptor)
        if kind == "tab_opened":
            self.views[message.tab_opened.tab] = message.tab_opened.view
            self.tabs[message.tab_opened.tab] = message.tab_opened.state
        elif kind == "tab_changed":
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

    def open(self, url):
        """Opens a window on the page and shows its view; returns the tab."""
        self.messages.clear()
        self.send(open_window={"request": 7, "url": url})
        assert self.message("window_opened").request == 7
        tab = self.message("tab_opened").tab
        view = self.views[tab]
        self.send(configure_view={
            "view": view, "bounds": {"width": WIDTH, "height": HEIGHT}, "scale": 1, "visible": True})
        self.send(focus_view={"view": view, "focused": True})
        return tab

    def click(self, tab):
        for kind in ("KIND_MOVE", "KIND_PRESS", "KIND_RELEASE"):
            self.send(pointer={
                "view": self.views[tab], "time": time.monotonic_ns(), "kind": kind,
                "position": {"x": WIDTH / 2, "y": HEIGHT / 2},
                "button": "BUTTON_UNSPECIFIED" if kind == "KIND_MOVE" else "BUTTON_PRIMARY"})

    def type_a(self, tab):
        for pressed in (True, False):
            self.send(key={
                "view": self.views[tab], "time": time.monotonic_ns(), "pressed": pressed,
                "code": LINUX_KEY_A, "key": "a", "serial": 1})

    def devtools(self, method, **parameters):
        """Calls a DevTools method on the browser; events in between are dropped."""
        request = {"id": 1, "method": method, "params": parameters}
        os.write(self.devtools_in, json.dumps(request).encode() + b"\0")
        text = b""
        while True:
            text += os.read(self.devtools_out, MAX_PACKET)
            *answers, text = text.split(b"\0")
            for answer in map(json.loads, answers):
                if answer.get("id") == 1:
                    assert "error" not in answer, answer
                    return answer["result"]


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
        folder = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.host = Host(self.folder)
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

    def test_extension_changes_page(self):
        host = self.host
        extension = self.folder / "extension"
        extension.mkdir()
        for name, text in EXTENSION.items():
            (extension / name).write_text(text)
        host.devtools("Extensions.loadUnpacked", path=str(extension))
        tab = host.open(f"{self.origin}/extended")
        host.wait("blue page", lambda: host.color(tab) == BLUE)
        host.wait("the tab's id in the extension", lambda: host.tabs[tab].title == f"extended {tab}")

    def test_tabs_open_switch_and_close(self):
        host = self.host
        first = host.open(f"{self.origin}/first")
        host.wait("red page", lambda: host.color(first) == RED)
        window = host.message("window_opened").window
        host.messages.clear()
        host.send(open_tab={"window": window, "url": f"{self.origin}/second", "active": True})
        opened = host.message("tab_opened")
        self.assertEqual((opened.window, opened.index), (window, 1))
        self.assertEqual(host.message("tab_activated").tab, opened.tab)
        host.messages.clear()
        host.send(activate_tab={"tab": first})
        self.assertEqual(host.message("tab_activated").tab, first)
        host.messages.clear()
        host.send(close_tab={"tab": first})
        self.assertEqual(host.message("tab_closed").tab, first)
        self.assertEqual(host.message("tab_activated").tab, opened.tab)

    def test_window_closes(self):
        host = self.host
        tab = host.open(f"{self.origin}/page")
        host.wait("red page", lambda: host.color(tab) == RED)
        window = host.message("window_opened").window
        host.send(close_window={"window": window})
        self.assertEqual(host.message("tab_closed").tab, tab)
        self.assertEqual(host.message("window_closed").window, window)

    def test_engine_ends_with_host(self):
        self.assertEqual(self.host.close(), 0)


if __name__ == "__main__":
    unittest.main(argv=sys.argv, verbosity=2, warnings="ignore")
