#!/usr/bin/env python3
"""End-to-end tests of the stub build: plain file as fb0, a pty as tty1."""

import concurrent.futures
import fcntl
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
STUB = os.path.join(HERE, "build", "p3s-splash-stub")
HOST = os.path.join(HERE, "build", "p3s-splash-host")
W, H, STRIDE = 360, 800, 1536


class Rig:
    def __init__(self, **values):
        self.dir = tempfile.mkdtemp(prefix="splash-")
        self.master, slave = os.openpty()
        self.slave = slave
        os.symlink(os.ttyname(slave), self.path("tty"))
        os.mkdir(self.path("run"))
        state = dict(width=W, height=H, stride=STRIDE, bpp=32, kdmode=0, vtmode=0)
        state.update(values)
        for name, value in state.items():
            self.set(name, value)
        with open(self.path("fb"), "wb") as f:
            f.write(b"\xaa" * (STRIDE * H))
        fcntl.fcntl(self.master, fcntl.F_SETFL, os.O_NONBLOCK)
        self.proc = None

    def path(self, name):
        return os.path.join(self.dir, name)

    def set(self, name, value):
        with open(self.path(name + ".new"), "w") as f:
            f.write("%d\n" % value)
        os.replace(self.path(name + ".new"), self.path(name))

    def get(self, name):
        with open(self.path(name)) as f:
            return int(f.read())

    def start(self, *args, **env):
        self.t0 = time.monotonic()
        self.proc = subprocess.Popen([STUB, *args], env={"STUB": self.dir, **env})
        return self

    def wait(self, timeout=5):
        code = self.proc.wait(timeout)
        return code, time.monotonic() - self.t0

    def log(self):
        try:
            with open(self.path("log")) as f:
                return [(l.split()[0], int(l.split()[1]), int(l.split()[2]),
                         float(l.split()[3])) for l in f if len(l.split()) == 4]
        except FileNotFoundError:
            return []

    def tty(self):
        data = b""
        try:
            while True:
                data += os.read(self.master, 4096)
        except (BlockingIOError, OSError):
            return data

    def close(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()
        os.close(self.master)
        os.close(self.slave)
        shutil.rmtree(self.dir)


def running(rig, style="sweep", seconds=0.8):
    rig.start("--style", style)
    time.sleep(seconds)
    assert rig.proc.poll() is None, "exited early"
    assert rig.get("kdmode") == 1, "not in graphics mode"
    return rig


def test_sigterm(rig):
    running(rig)
    with open(rig.path("run/p3s-splash.pid")) as f:
        assert int(f.read()) == rig.proc.pid
    with open("/proc/%d/cmdline" % rig.proc.pid, "rb") as f:
        assert f.read().startswith(b"@"), "argv[0] is not marked"
    t = time.monotonic()
    rig.proc.send_signal(signal.SIGTERM)
    assert rig.wait()[0] == 0
    assert time.monotonic() - t < 0.2
    assert rig.get("kdmode") == 1, "SIGTERM changed the VT mode"
    out = rig.tty()
    assert b"\x1b[2J" in out and b"\x1b[?25l" in out and b"\x1b[?25h" not in out
    assert not os.path.exists(rig.path("run/p3s-splash.pid"))


def test_sigusr1(rig):
    running(rig, "draw")
    rig.proc.send_signal(signal.SIGUSR1)
    assert rig.wait()[0] == 0
    assert rig.get("kdmode") == 0
    assert rig.tty().endswith(b"\x1b[?25h")
    assert not os.path.exists(rig.path("run/p3s-splash.pid"))


def test_session(rig):
    running(rig)
    rig.set("vtmode", 1)
    t = time.monotonic()
    assert rig.wait()[0] == 0
    took = time.monotonic() - t
    assert 1.9 < took < 2.4, took
    late = [w for w in rig.log() if w[0] == "write" and w[3] > t + 1.5]
    assert late, "stopped drawing during the 2 s"
    assert rig.get("kdmode") == 1
    assert b"\x1b[?25h" not in rig.tty()


def test_session_gives_text_back(rig):
    running(rig)
    rig.set("vtmode", 1)
    time.sleep(0.3)
    rig.set("kdmode", 0)
    assert rig.wait(1)[0] == 0
    assert rig.get("kdmode") == 0, "took the text console away from a session"


def test_timeout(rig):
    running(rig)
    code, took = rig.wait(40)
    assert code == 0 and 29.9 < took < 31, took
    assert rig.get("kdmode") == 0
    assert rig.tty().endswith(b"\x1b[?25h")


def test_tty_reset(rig):
    running(rig, "draw", 2.0)
    before = len(rig.log())
    rig.set("kdmode", 0)
    time.sleep(0.3)
    new = rig.log()[before:]
    assert rig.get("kdmode") == 1, "graphics mode not set again"
    assert ("write", 0, STRIDE * H) in [w[:3] for w in new], "no full redraw"
    i = [w[:3] for w in new].index(("write", 0, STRIDE * H))
    assert new[i + 1][0] == "write" and new[i + 1][2] > 100 * STRIDE
    rig.proc.terminate()
    rig.wait()


def test_hangup_reopen(rig):
    """TTYVHangup + TTYReset: EIO on the old fd, then a session takes the VT."""
    running(rig, "draw", 2.0)
    os.rename(rig.path("tty"), rig.path("tty.away"))    # not reopenable yet
    rig.set("hangup", 1)
    rig.set("kdmode", 0)
    time.sleep(0.15)
    before = len(rig.log())
    time.sleep(0.4)
    assert rig.log()[before:] == [], "wrote while the VT state was unknown"
    assert rig.proc.poll() is None
    os.rename(rig.path("tty.away"), rig.path("tty"))
    time.sleep(0.3)
    new = [w[:3] for w in rig.log()[before:]]
    assert new[0][0] == "open" and ("kdset", 1, 0) in new, new[:4]
    assert ("write", 0, STRIDE * H) in new, "no full redraw"
    rig.set("hangup", 2)                                # reopenable at once
    time.sleep(0.2)
    rig.set("vtmode", 1)
    t = time.monotonic()
    assert rig.wait()[0] == 0
    assert 1.9 < time.monotonic() - t < 2.4, "missed VT_PROCESS after a hangup"
    assert rig.get("kdmode") == 1
    assert b"\x1b[?25h" not in rig.tty()


def owned(rig, **env):
    rig.start(**env)
    time.sleep(0.5)
    rig.set("vtmode", 1)
    time.sleep(0.2)
    return len([w for w in rig.log() if w[0] == "kdset"])


def test_limit_under_session(rig):
    sets = owned(rig, STUB_LIMIT_MS="1000")
    code, took = rig.wait()
    assert code == 0 and 2.4 < took < 3.0, took         # 0.5 s + 2 s linger
    assert rig.get("kdmode") == 1
    assert len([w for w in rig.log() if w[0] == "kdset"]) == sets
    assert b"\x1b[?25h" not in rig.tty()


def test_limit_without_session(rig):
    rig.start(STUB_LIMIT_MS="1000")
    code, took = rig.wait()
    assert code == 0 and 0.9 < took < 1.6, took
    assert rig.get("kdmode") == 0


def test_sigusr1_under_session(rig):
    sets = owned(rig)
    rig.proc.send_signal(signal.SIGUSR1)
    assert rig.wait()[0] == 0
    assert rig.get("kdmode") == 1
    assert len([w for w in rig.log() if w[0] == "kdset"]) == sets
    assert b"\x1b[?25h" not in rig.tty()


def test_sigusr1_after_hangup(rig):
    running(rig)
    rig.set("hangup", 1)
    rig.proc.send_signal(signal.SIGUSR1)
    assert rig.wait()[0] == 0
    assert rig.get("kdmode") == 0, "no text console after a hangup"


def check_writes(rig, style):
    running(rig, style, 2.5)
    rig.proc.terminate()
    rig.wait()
    writes = [w for w in rig.log() if w[0] == "write"]
    assert writes[0][1:3] == (0, STRIDE * H), "screen not cleared first"
    top, end = H, 0
    for _, off, n, _ in writes[1:]:
        assert off % STRIDE == 0 and n % STRIDE == 0 and n > 0
        top, end = min(top, off // STRIDE), max(end, (off + n) // STRIDE)
    assert H * 0.2 < top and end < H * 0.62, (top, end)
    with open(rig.path("fb"), "rb") as f:
        fb = f.read()
    assert len(fb) == STRIDE * H
    assert not any(fb[:top * STRIDE]) and not any(fb[end * STRIDE:])
    assert any(fb[top * STRIDE:end * STRIDE])
    rate = (len(writes) - 2) / (writes[-1][3] - writes[1][3])
    assert 20 < rate < 31, rate


def test_writes_sweep(rig):
    check_writes(rig, "sweep")


def test_writes_draw(rig):
    check_writes(rig, "draw")


def test_stall(rig):
    """A stopped process resumes on the clock, without a burst of frames."""
    running(rig)
    rig.proc.send_signal(signal.SIGSTOP)
    time.sleep(1.0)
    t = time.monotonic()
    rig.proc.send_signal(signal.SIGCONT)
    time.sleep(0.5)
    rig.proc.terminate()
    rig.wait()
    after = [w for w in rig.log() if w[0] == "write" and w[3] >= t]
    assert 8 <= len(after) <= 18, len(after)


def untouched(rig, args=()):
    rig.start(*args)
    assert rig.wait()[0] == 0
    assert [w for w in rig.log() if w[0] != "open"] == [], rig.log()
    assert rig.tty() == b""
    with open(rig.path("fb"), "rb") as f:
        assert f.read() == b"\xaa" * (STRIDE * H)


def test_errors(rig):
    untouched(rig, ["--style", "nope"])
    for name, bad, good in (("bpp", 16, 32), ("vtmode", 1, 0), ("width", 32, W),
                            ("stride", 8, STRIDE)):
        rig.set(name, bad)
        untouched(rig)
        rig.set(name, good)
    for name in ("kdmode", "vtmode", "tty", "fb"):
        os.rename(rig.path(name), rig.path(name + ".away"))
        rig.start()
        assert rig.wait()[0] == 0, name
        assert all(w[0] == "open" for w in rig.log()) and rig.tty() == b"", name
        os.rename(rig.path(name + ".away"), rig.path(name))


def test_no_run_dir(rig):
    os.rmdir(rig.path("run"))
    running(rig)
    rig.proc.terminate()
    assert rig.wait()[0] == 0


def test_dump(rig):
    subprocess.run([HOST, "--dump", rig.dir, "--frames", "3", "--size", "360x800"],
                   check=True)
    for i in range(3):
        with open(rig.path("frame%04d.ppm" % i), "rb") as f:
            data = f.read()
        assert data.startswith(b"P6\n360 800\n255\n")
        assert len(data) == 15 + 360 * 800 * 3


def run_one(test):
    rig = Rig()
    try:
        test(rig)
        return None
    except Exception:
        return traceback.format_exc()
    finally:
        rig.close()


def main():
    tests = [v for k, v in sorted(globals().items()) if k.startswith("test_")]
    with concurrent.futures.ThreadPoolExecutor(len(tests)) as pool:
        results = list(pool.map(run_one, tests))
    for test, error in zip(tests, results):
        print(("FAIL " if error else "ok   ") + test.__name__)
        if error:
            print(error)
    print("%d/%d passed" % (results.count(None), len(tests)))
    return any(results)


if __name__ == "__main__":
    sys.exit(main())
