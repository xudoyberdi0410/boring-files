#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Khudoberdi
# SPDX-License-Identifier: GPL-2.0-or-later
"""An invisible KWin with the theme, where a script can click and type.

  boring/dev/stand.py start [--theme system|dark|light] [--size 1400x900] [-- CMD...]   starts boring-files by default
  boring/dev/stand.py do 'move 300 200; click; wait 0.4; shot /tmp/a.png'
  boring/dev/stand.py stop

Steps: move X Y | click [X Y] | rclick [X Y] | mclick [X Y] | dclick [X Y] | down | up | drag X1 Y1 X2 Y2
      wheel N | key ctrl+shift+n | type text | wait S | shot FILE [X,Y,WxH] | run CMD
The home folder and the settings are temporary, but the disks are the real ones. Do not press "Empty Trash":
the trash also shows what was deleted on other partitions.
"""
import argparse, os, shlex, shutil, signal, subprocess, sys, tempfile, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# several at once: STAND=name boring/dev/stand.py ...
STATE = ROOT / f"build/stand-{os.environ.get('STAND', 'main')}"
KEYS = {"esc": 1, "minus": 12, "equal": 13, "backspace": 14, "tab": 15, "enter": 28, "ctrl": 29, "shift": 42, "slash": 53, "comma": 51,
        "alt": 56, "space": 57, "home": 102, "up": 103, "pgup": 104, "left": 105, "right": 106, "end": 107, "down": 108,
        "pgdn": 109, "ins": 110, "del": 111, "super": 125, "menu": 127, ".": 52, "/": 53, "-": 12, " ": 57}
KEYS |= {c: 2 + i for i, c in enumerate("1234567890")}
for start, row in ((16, "qwertyuiop"), (30, "asdfghjkl"), (44, "zxcvbnm")):
    KEYS |= {c: start + i for i, c in enumerate(row)}
KEYS |= {f"f{i}": 58 + i for i in range(1, 11)} | {"f11": 87, "f12": 88}


def fake_home(home):
    for d in ("Desktop", "Documents/Reports/2026", "Downloads", "Music", "Pictures/Trip", "Videos", "Projects/site"):
        (home / d).mkdir(parents=True)
    (home / "Documents/notes.txt").write_text("Some notes\n" * 40)
    (home / "Documents/plan.md").write_text("# Plan\n\n- one\n- two\n")
    (home / "Documents/Quarterly report with a very long file name that does not fit in one line.txt").write_text("x" * 5000)
    (home / "Projects/site/index.html").write_text("<h1>Hi</h1>\n")
    (home / "Projects/site/app.py").write_text("print('hi')\n")
    (home / ".hidden").write_text("hidden\n")
    shutil.make_archive(str(home / "Downloads/archive"), "zip", home, "Documents")
    from PIL import Image
    for i, c in enumerate(((200, 90, 60), (60, 120, 200), (80, 160, 90), (210, 180, 70))):
        im = Image.linear_gradient("L").resize((1200, 800))
        Image.merge("RGB", [im.point(lambda v, k=k: v * k // 255) for k in c]).save(home / f"Pictures/photo-{i + 1}.jpg")
    for i in range(60):
        (home / f"Downloads/file-{i:02}.txt").write_text("line\n" * i)


def env_for(tmp):
    e = dict(os.environ)
    for k in ("WAYLAND_DISPLAY", "DISPLAY", "HYPRLAND_INSTANCE_SIGNATURE", "QT_STYLE_OVERRIDE", "QT_QPA_PLATFORMTHEME",
              "DBUS_SESSION_BUS_ADDRESS"):
        e.pop(k, None)
    pre = Path(os.environ.get("PREFIX", ROOT / "build/prefix"))  # another build: PREFIX=...
    e.update({"HOME": f"{tmp}/home", "XDG_CONFIG_HOME": f"{tmp}/config", "XDG_DATA_HOME": f"{tmp}/data",
              "XDG_CACHE_HOME": f"{tmp}/cache", "XDG_STATE_HOME": f"{tmp}/state", "XDG_RUNTIME_DIR": f"{tmp}/run",
              "XDG_CURRENT_DESKTOP": "KDE", "KDE_FULL_SESSION": "true", "KDE_SESSION_VERSION": "6", "QT_QPA_PLATFORM": "wayland",
              "PATH": f"{pre}/bin:{e['PATH']}", "QT_PLUGIN_PATH": f"{pre}/lib/plugins",
              "KWIN_SCREENSHOT_NO_PERMISSION_CHECKS": "1", "KWIN_WAYLAND_NO_PERMISSION_CHECKS": "1"})
    return e


def start(a):
    stop()
    tmp = Path(tempfile.mkdtemp(prefix="boring-stand."))
    subprocess.run([sys.executable, ROOT / "boring/theme/generate.py", tmp, "--theme", a.theme,
                    "--system-colors", os.environ.get("KDEGLOBALS", os.path.expanduser("~/.config/kdeglobals")),
                    *(["--maximize"] if a.maximize else [])], check=True, stdout=subprocess.DEVNULL)
    fake_home(tmp / "home")
    (tmp / "run").mkdir(mode=0o700)
    cmd = a.cmd or ["boring-files", "--new-window", f"{tmp}/home"]
    run = tmp / "run.sh"
    run.write_text(f"#!/usr/bin/env bash\nenv -0 > '{tmp}/env.part'; mv '{tmp}/env.part' '{tmp}/env'\n"
                   f"{shlex.join(cmd)} > '{tmp}/app.log' 2>&1\necho \"exit $?\" >> '{tmp}/app.log'\nsleep infinity\n")
    run.chmod(0o755)
    w, h = a.size.split("x")
    log = open(tmp / "kwin.log", "wb")
    p = subprocess.Popen(["dbus-run-session", "--", "kwin_wayland", "--virtual", "--no-lockscreen", "--socket", "stand",
                          "--width", w, "--height", h, "--exit-with-session", str(run)],
                         env=env_for(tmp), stdout=log, stderr=log, stdin=subprocess.DEVNULL, start_new_session=True)
    STATE.parent.mkdir(parents=True, exist_ok=True)
    STATE.write_text(f"{p.pid}\n{tmp}\n")
    for _ in range(100):
        if (tmp / "env").exists():
            break
        time.sleep(0.1)
    else:
        sys.exit("KWin did not start:\n" + (tmp / "kwin.log").read_text()[-2000:])
    time.sleep(a.wait)
    print(tmp)


def stop():
    if not STATE.exists():
        return
    pid, tmp = STATE.read_text().split()
    try:
        os.killpg(int(pid), signal.SIGTERM)
    except ProcessLookupError:
        pass
    for _ in range(20):
        if not Path(f"/proc/{pid}").exists():
            break
        time.sleep(0.05)
    subprocess.run(["fusermount3", "-u", "-z", f"{tmp}/run/doc"], stderr=subprocess.DEVNULL)
    if Path(tmp).name.startswith("boring-stand."):
        # KWin needs a moment to quit and may still write its config into the removed folder
        for _ in range(3):
            shutil.rmtree(tmp, ignore_errors=True)
            time.sleep(0.4)
    STATE.unlink()


class Input:
    def __init__(self, tmp):
        gen = ROOT / "build/fake-input"
        if not gen.exists():
            subprocess.run([sys.executable, "-m", "pywayland.scanner", "-i", "/usr/share/wayland/wayland.xml",
                            "/usr/share/plasma-wayland-protocols/fake-input.xml", "-o", str(gen)], check=True)
        sys.path.insert(0, str(gen.parent))
        import importlib
        from pywayland.client import Display
        proto = importlib.import_module("fake-input.fake_input").OrgKdeKwinFakeInput
        self.d = Display(f"{tmp}/run/stand")
        self.d.connect()
        self.dev = None
        reg = self.d.get_registry()

        def found(r, name, iface, ver):
            if iface == "org_kde_kwin_fake_input":
                self.dev = r.bind(name, proto, min(ver, 4))
        reg.dispatcher["global"] = found
        self.d.roundtrip()
        if not self.dev:
            sys.exit("KWin did not offer fake-input")
        self.dev.authenticate("stand", "test")
        self.d.roundtrip()

    def flush(self, pause=0.03):
        self.d.roundtrip()
        time.sleep(pause)

    def move(self, x, y):
        # two steps: some widgets only notice the pointer when it moves inside them
        self.dev.pointer_motion_absolute(float(x) - 1, float(y))
        self.flush()
        self.dev.pointer_motion_absolute(float(x), float(y))
        self.flush()

    def button(self, code, down):
        self.dev.button(code, int(down))
        self.flush()

    def click(self, code=0x110, pos=(), times=1):
        if pos:
            self.move(*pos)
        for _ in range(times):
            self.button(code, True)
            self.button(code, False)

    def key(self, combo):
        codes = [KEYS[k] for k in (combo.split("+") if len(combo) > 1 else [combo])]
        for c in codes:
            self.dev.keyboard_key(c, 1)
            self.flush(0.01)
        for c in reversed(codes):
            self.dev.keyboard_key(c, 0)
            self.flush(0.01)


def do(text):
    if not STATE.exists():
        sys.exit("not running: boring/dev/stand.py start")
    tmp = STATE.read_text().split()[1]
    env = dict(x.split("=", 1) for x in Path(tmp, "env").read_text().split("\0") if "=" in x)
    env["WAYLAND_DISPLAY"] = "stand"
    inp = Input(tmp)
    for step in filter(None, (s.strip() for s in text.replace("\n", ";").split(";"))):
        op, *a = step.split()
        if op == "move":
            inp.move(*a)
        elif op in ("click", "rclick", "mclick", "dclick"):
            inp.click({"rclick": 0x111, "mclick": 0x112}.get(op, 0x110), a, 2 if op == "dclick" else 1)
        elif op in ("down", "up"):
            inp.button(0x110, op == "down")
        elif op == "drag":
            x1, y1, x2, y2 = map(float, a)
            inp.move(x1, y1)
            inp.button(0x110, True)
            for i in range(1, 13):
                inp.move(x1 + (x2 - x1) * i / 12, y1 + (y2 - y1) * i / 12)
            inp.button(0x110, False)
        elif op == "wheel":
            for _ in range(abs(int(a[0]))):
                inp.dev.axis(0, 15.0 if int(a[0]) > 0 else -15.0)
                inp.flush()
        elif op == "key":
            inp.key(a[0])
        elif op == "type":
            for c in step.split(None, 1)[1]:
                inp.key("shift+" + c.lower() if c.isupper() else c)
        elif op == "wait":
            time.sleep(float(a[0]))
        elif op == "shot":
            out = Path(a[0]).resolve()
            out.unlink(missing_ok=True)
            subprocess.run(["spectacle", "-b", "-n", "-f", "-p", "-o", str(out)], env=env, timeout=15,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            for _ in range(30):
                if out.exists():
                    break
                time.sleep(0.1)
            else:
                sys.exit(f"no screenshot {out}")
            if len(a) > 1:
                from PIL import Image
                x, y, wh = a[1].split(",")
                w, h = wh.split("x")
                time.sleep(0.2)
                im = Image.open(out)
                im.crop((int(x), int(y), int(x) + int(w), int(y) + int(h))).save(out)
        elif op == "run":
            subprocess.Popen(step.split(None, 1)[1], shell=True, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        else:
            sys.exit(f"unknown step: {step}")
    log = Path(tmp, "app.log").read_text().splitlines()
    if log and log[-1].startswith("exit "):
        print("the program has quit:", *log[-8:], sep="\n")
    # pywayland crashes when it takes its objects apart at exit
    sys.stdout.flush()
    os._exit(0)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="op", required=True)
    s = sub.add_parser("start")
    s.add_argument("--theme", choices=("system", "dark", "light"), default="dark")
    s.add_argument("--size", default="1400x900")
    s.add_argument("--maximize", action="store_true", help="main window takes the whole screen, as in try.sh")
    s.add_argument("--wait", type=float, default=3)
    s.add_argument("cmd", nargs="*")
    sub.add_parser("do").add_argument("steps")
    sub.add_parser("stop")
    a = ap.parse_args()
    start(a) if a.op == "start" else do(a.steps) if a.op == "do" else stop()


main()
