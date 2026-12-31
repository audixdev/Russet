#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""russet-window on a screen of its own (Xvfb), with a stand-in for macOS that writes down the input it gets.

window_test.py RUSSET_WINDOW LIBX11"""
import ctypes, os, select, shutil, socket, struct, subprocess, sys, tempfile, threading, time

window, libx11 = sys.argv[1:3]
if not (shutil.which("Xvfb") and shutil.which("xdotool")):
    print("Xvfb or xdotool is missing")
    sys.exit(77)

folder = tempfile.mkdtemp(prefix="russet-window-")
run = os.path.join(folder, "run")
os.mkdir(run)
failures = 0


def check(what, ok):
    global failures
    print(("ok      " if ok else "FAILED  ") + what)
    failures += not ok


def until(condition, seconds=5):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if condition():
            return True
        time.sleep(0.02)
    return False


class Mac:
    """The other end of the panel link: 1280x800, a black frame and then a grey one."""

    def __init__(self):
        self.input, self.frozen, self.link, self.light = [], False, None, threading.Event()
        self.server = socket.socket(socket.AF_UNIX)
        self.server.bind(run + "/panel")
        self.server.listen()
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        self.link, _ = self.server.accept()
        self.link.sendall(struct.pack("<4s3I", b"IDFN", 1280, 800, 0))
        until(lambda: os.path.exists(run + "/frames"))
        self.draw(b"\x00\x00\x00\xff", 1)
        self.light.wait(20)
        self.draw(b"\x80\x80\x80\xff", 2)
        while True:
            if self.frozen or not select.select([self.link], [], [], 0.05)[0]:
                time.sleep(0.01)
                continue
            record = self.link.recv(20, socket.MSG_WAITALL)
            if len(record) < 20:
                return
            kind = record[:4]
            if kind == b"IDKY":
                page, usage, down = struct.unpack_from("<3I", record, 4)
                self.input.append(("key", page, usage, down))
            elif kind == b"IDPT":
                buttons, _, x, y = struct.unpack_from("<2I2f", record, 4)
                self.input.append(("pointer", buttons, round(x, 2), round(y, 2)))

    def draw(self, pixel, number):
        with open(run + "/frames", "r+b") as f:
            f.seek(4096)
            f.write(pixel * 1280 * 800)
            f.seek(64)
            f.write(struct.pack("<Q", number))
            f.seek(40)
            f.write(struct.pack("<I", 0))
            f.seek(32)
            f.write(struct.pack("<Q", number))
        self.link.sendall(struct.pack("<4s3I", b"IDPW", 1, 0, 0))

    def keys(self):
        return [(u, d) for kind, *rest in self.input if kind == "key" for _, u, d in [rest]]


read, write = os.pipe()
xvfb = subprocess.Popen(["Xvfb", "-displayfd", str(write), "-screen", "0", "1280x800x24", "-nolisten", "tcp"],
                        pass_fds=[write], stderr=subprocess.DEVNULL)
os.close(write)
display = ":" + os.read(read, 16).decode().strip()
env = {**os.environ, "DISPLAY": display, "SDL_VIDEO_DRIVER": "x11", "SDL_AUDIO_DRIVER": "dummy", "SDL_RENDER_DRIVER": "software"}
env.pop("WAYLAND_DISPLAY", None)
x = ctypes.CDLL(libx11)
x.XOpenDisplay.restype = ctypes.c_void_p
x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
x.XGrabKeyboard.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_ulong]
x.XUngrabKeyboard.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
x.XFlush.argtypes = [ctypes.c_void_p]
other = x.XOpenDisplay(display.encode())


def free():
    """Whether another program could have the keyboard: the window does not hold it."""
    got = x.XGrabKeyboard(other, x.XDefaultRootWindow(other), 1, 1, 1, 0)
    if got == 0:
        x.XUngrabKeyboard(other, 0)
    x.XFlush(other)
    return got == 0


class ClientMessage(ctypes.Structure):
    _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong), ("send_event", ctypes.c_int), ("display", ctypes.c_void_p),
                ("window", ctypes.c_ulong), ("message_type", ctypes.c_ulong), ("format", ctypes.c_int), ("data", ctypes.c_long * 5),
                ("room", ctypes.c_long * 24)]


def close(window):
    """What a window manager does for Alt+F4."""
    x.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
    x.XInternAtom.restype = ctypes.c_ulong
    x.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.c_void_p]
    atom = lambda name: x.XInternAtom(other, name, 0)
    e = ClientMessage(type=33, window=window, message_type=atom(b"WM_PROTOCOLS"), format=32)
    e.data[0] = atom(b"WM_DELETE_WINDOW")
    x.XSendEvent(other, window, 0, 0, ctypes.byref(e))
    x.XFlush(other)


said = []


def listen():
    for line in app.stdout:
        said.append(line.strip())


def do(*words):
    subprocess.run(["xdotool", *words], env=env, check=True)


starting = run + "/starting"
with open(starting, "w") as f:
    f.write(f"{int(time.clock_gettime(time.CLOCK_BOOTTIME)) - 100} Preparing macOS's files\n")
mac = Mac()
app = subprocess.Popen([window, "--machine", folder, "--release-key", "Ctrl+Alt+G"], env=env, stdout=subprocess.PIPE, text=True)
threading.Thread(target=listen, daemon=True).start()
try:
    found = subprocess.run(["xdotool", "search", "--sync", "--name", "^Russet$"], env=env, capture_output=True, text=True, timeout=15).stdout.split()[0]
    do("windowfocus", "--sync", found)
    check("the window takes the keyboard as it opens", until(lambda: not free()))
    until(lambda: mac.link is not None)
    time.sleep(1)
    check("a black screen is still the start", os.path.exists(starting))
    mac.light.set()
    check("a picture ends it", until(lambda: not os.path.exists(starting)))
    time.sleep(0.5)
    do("key", "a")
    check("macOS gets the keys", until(lambda: mac.keys() == [(4, 1), (4, 0)]))
    do("mousemove", "640", "400", "click", "1")
    check("macOS gets the mouse", until(lambda: ("pointer", 1, 0.5, 0.5) in mac.input and mac.input[-1][:2] == ("pointer", 0)))

    mac.input.clear()
    do("keydown", "ctrl", "keydown", "alt", "keydown", "g")
    check("the release keys give the keyboard back", until(free))
    check("and macOS has no key left down", until(lambda: mac.keys() == [(0xE0, 1), (0xE2, 1), (0xE0, 0), (0xE2, 0)]))
    do("keyup", "g", "keyup", "alt", "keyup", "ctrl", "key", "b", "mousemove", "100", "100")
    time.sleep(0.3)
    check("what follows is the host's", len(mac.keys()) == 4 and mac.input[-1][0] == "key")

    mac.input.clear()
    do("click", "1")
    check("a click takes them again", until(lambda: not free()))
    do("key", "b")
    check("and macOS gets the keys again", until(lambda: mac.keys() == [(5, 1), (5, 0)]))
    check("but not that click", not any(e[0] == "pointer" and e[1] for e in mac.input))

    # macOS stops reading; its link fills up
    mac.frozen = True
    do(*[w for i in range(1500) for w in ("mousemove", str(200 + i % 800), str(200 + i % 400))])
    began = time.monotonic()
    do("keydown", "ctrl", "keydown", "alt", "key", "g", "keyup", "alt", "keyup", "ctrl")
    check("with macOS frozen the release keys still work", until(free, 2))
    print(f"        {time.monotonic() - began:.2f} s")
    check("and the window is alive", app.poll() is None)

    check("and says so", until(lambda: said.count("here") > 3))
    close(int(found))
    time.sleep(0.5)
    check("closing asks first", app.poll() is None and "close" not in said)
    do("key", "Escape")
    do("key", "Return")
    time.sleep(0.3)
    check("Escape goes on", "close" not in said)
    close(int(found))
    time.sleep(0.3)
    do("key", "Return")
    check("Enter asks for macOS to shut down", until(lambda: "close" in said))
    app.terminate()
    check("SIGTERM ends the window", app.wait(3) is not None)
finally:
    for p in (app, xvfb):
        if p.poll() is None:
            p.kill()
            p.wait()
    shutil.rmtree(folder)
sys.exit(1 if failures else 0)
