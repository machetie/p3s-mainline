"""Offline tests: every path is in a temporary directory, all hardware is fake."""

import contextlib
import importlib.machinery
import importlib.util
import io
import os
import struct
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))


def load():
    path = os.path.join(HERE, "p3s-charge-mode")
    loader = importlib.machinery.SourceFileLoader("charge_mode", path)
    spec = importlib.util.spec_from_loader("charge_mode", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


cm = load()

LINE = ("[    1.0] x: reset_reason: PMU RST_STAT=%s(0) INFORM2=0x70000000(0) "
        "INFORM3=0x25b7ce71(0) PMIC PWRONSRC=%s(0) OFFSRC1=%s(0/clr:0) "
        "OFFSRC2=0x00(0/clr:0) 0x1B=0xd2(0)\n")
CABLE = LINE % ("0x80010000", "0x20", "0x10")
POWER, TOUCH = 10, 11
PRESS = (cm.EV_KEY, cm.KEY_POWER, 1)
RELEASE = (cm.EV_KEY, cm.KEY_POWER, 0)
TAP = (cm.EV_ABS, 0x35, 100)


class Runaway(BaseException):
    pass


class Fake:
    """A Config in a temporary directory with a fake clock and input devices."""

    def __init__(self, test, width=90, height=200, stride=384, log=CABLE):
        tmp = tempfile.TemporaryDirectory()
        test.addCleanup(tmp.cleanup)
        self.root = tmp.name
        cfg = self.cfg = cm.Config(self.root)
        for name, value in (("brightness", 900), ("bl_power", 0),
                            ("max_brightness", 2047)):
            self.put(os.path.join(cfg.backlight, name), value)
        self.put(os.path.join(cfg.fb_sys, "virtual_size"), "%d,%d\n" % (width, height))
        self.put(os.path.join(cfg.fb_sys, "stride"), stride)
        self.put(os.path.join(cfg.fb_sys, "bits_per_pixel"), 32)
        self.put(cfg.fb_dev, "")
        self.put(cfg.tty, "")
        for event, name in (("event3", cfg.touch_name), ("event7", cfg.power_name)):
            self.put(os.path.join(cfg.input_sys, event, "device", "name"), name + "\n")
        self.put(os.path.join(cfg.charger, "online"), 1)
        self.put(os.path.join(cfg.battery, "capacity"), 42)
        self.put(os.path.join(cfg.battery, "status"), "Charging")
        self.put(cfg.idle_marker, "")
        os.makedirs(os.path.dirname(cfg.done_marker))

        self.now = 0.0
        self.events = []        # (time, fd, [events]) in time order
        self.pending = {}
        self.calls = []         # ioctl, run and wait calls
        self.screens = []       # (time, "show"/"blank")
        self.log = log
        self.unplug = lambda t: False
        cfg.clock = lambda: self.now
        cfg.select = self.select
        cfg.open_device = lambda path: POWER if path.endswith("event7") else TOUCH
        cfg.close = lambda fd: None
        cfg.ioctl = lambda fd, req, arg: self.calls.append((req, arg))
        cfg.read_events = lambda fd: self.pending.pop(fd)
        cfg.run = self.run
        cfg.wait_for_sigterm = lambda: self.calls.append("wait")
        cfg.install_signals = cfg.ignore_signals = lambda: None
        cfg.unplugged = lambda: self.unplug(self.now)

    def put(self, path, value):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(str(value))

    def backlight(self, name):
        return int(cm.read(os.path.join(self.cfg.backlight, name)))

    def run(self, argv):
        self.calls.append(argv[0])
        return self.log

    def select(self, fds, timeout):
        assert 0 <= timeout <= 1
        if self.now > 500:
            raise Runaway("the loop never ended")
        state = "blank" if self.backlight("bl_power") == 4 else "show"
        if not self.screens or self.screens[-1][1] != state:
            self.screens.append((self.now, state))
        if self.events and self.events[0][0] <= self.now + timeout:
            when, fd, events = self.events.pop(0)
            self.now = max(self.now, when)
            self.pending[fd] = events
            return [fd]
        self.now += timeout or 0.001
        return []

    def key(self, when, *events, fd=POWER):
        self.events.append((when, fd, list(events)))
        self.events.sort(key=lambda e: e[0])

    def main(self, *argv):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            status = cm.main(list(argv), self.cfg)
        self.output = out.getvalue()
        return status


class Decision(unittest.TestCase):
    def check(self, text, online=1):
        fake = Fake(self, log=text)
        fake.put(os.path.join(fake.cfg.charger, "online"), online)
        fake.cfg.unplugged = fake.cfg._charger_offline
        with contextlib.redirect_stdout(io.StringIO()):
            return cm.decide(fake.cfg)[0]

    def test_table_rows(self):
        for rst, on, off, enter in (
                ("0x80010000", "0x20", "0x10", True),
                ("0x80010000", "0x04", "0x10", True),
                ("0x80010000", "0x01", "0x10", False),
                ("0x40000000", "0x04", "0x00", False),
                ("0x80010000", "0x01", "0x00", False),
                ("0x80010000", "0x21", "0x10", False),
                ("0x80010000", "0x20", "0x00", False),
                ("0x80010000", "0x02", "0x10", False)):
            with self.subTest(rst=rst, on=on, off=off):
                self.assertEqual(self.check(LINE % (rst, on, off)), enter)

    def test_parse(self):
        self.assertEqual(cm.parse_reset_reason(CABLE), (0x80010000, 0x20, 0x10))
        warm = LINE % ("0x40000000", "0x04", "0x00")
        self.assertFalse(self.check(CABLE + warm))      # the last line counts
        self.assertTrue(self.check(warm + CABLE))

    def test_malformed_and_missing(self):
        for text in ("", "nothing here\n", "reset_reason: PMU RST_STAT=zz\n",
                     CABLE + "reset_reason: cut\n"):
            self.assertFalse(self.check(text), text)

    def test_charger_offline(self):
        self.assertFalse(self.check(CABLE, online=0))

    def test_journal_fallback(self):
        for dmesg in ("", OSError("denied")):
            fake = Fake(self)

            def run(argv):
                if argv[0] != "dmesg":
                    return CABLE
                if isinstance(dmesg, Exception):
                    raise dmesg
                return dmesg
            fake.cfg.run = run
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertTrue(cm.decide(fake.cfg)[0])


class Drawing(unittest.TestCase):
    def test_stride_and_bounds(self):
        for width, height, pad in ((90, 200, 24), (320, 240, 4), (7, 9, 0)):
            stride = width * 4 + pad
            canvas = cm.Canvas(width, height, stride)
            for percent in (0, 7, 99, 100):
                cm.draw_screen(canvas, percent, True)
                self.assertEqual(len(canvas.data), stride * height)
                for row in range(height):
                    self.assertEqual(canvas.data[row * stride + width * 4:
                                                 (row + 1) * stride], bytes(pad))

    def test_rect_clips(self):
        canvas = cm.Canvas(4, 3, 20)
        canvas.rect(-2, -2, 100, 100, cm.WHITE)
        self.assertEqual(canvas.data, (b"\xff\xff\xff\x00" * 4 + bytes(4)) * 3)
        canvas.rect(9, 0, 5, 5, cm.RED)
        canvas.rect(0, 9, 5, 5, cm.RED)
        self.assertEqual(len(canvas.data), 60)

    def test_font_covers_text(self):
        for char in cm.HINT.replace(" ", "") + "0123456789%⚡":
            self.assertEqual(len(cm.FONT[char]), 7, char)

    def test_text_fits_the_phone(self):
        self.assertLess((len(cm.HINT) * 6 - 1) * (1440 * 92 // 100 // 186), 1440)

    def test_charging_mark(self):
        on, off = cm.Canvas(90, 200, 360), cm.Canvas(90, 200, 360)
        cm.draw_screen(on, 50, True)
        cm.draw_screen(off, 50, False)
        self.assertNotEqual(on.data, off.data)


class Loop(unittest.TestCase):
    def assert_restored(self, fake):
        self.assertEqual(fake.backlight("brightness"), 900)
        self.assertEqual(fake.backlight("bl_power"), 0)
        tty = [c[1] for c in fake.calls if c[0] == cm.KDSETMODE]
        grab = [c[1] for c in fake.calls if c[0] == cm.EVIOCGRAB]
        self.assertIn(tty, ([], [cm.KD_GRAPHICS, cm.KD_TEXT]))
        self.assertIn(grab, ([], [1, 0]))

    def assert_no_poweroff(self, fake):
        self.assertNotIn("systemctl", fake.calls)
        self.assertTrue(os.path.exists(fake.cfg.idle_marker))

    def test_power_key_continues(self):
        fake = Fake(self)
        fake.key(3, PRESS)
        fake.key(3.2, RELEASE)
        self.assertEqual(fake.main(), 0)
        self.assertEqual(fake.now, 3.2)
        self.assertIn("leaving: power", fake.output)
        self.assert_restored(fake)
        self.assert_no_poweroff(fake)

    def test_stray_release_ignored(self):
        fake = Fake(self)
        fake.key(2, RELEASE)
        fake.key(8, PRESS)
        fake.key(9, RELEASE)
        fake.main()
        self.assertEqual(fake.now, 9)

    def test_blank_and_touch_wake(self):
        fake = Fake(self)
        fake.key(25, TAP, fd=TOUCH)
        fake.key(40, PRESS, RELEASE)
        fake.main()
        self.assertEqual(fake.screens,
                         [(0, "show"), (10, "blank"), (25, "show"), (35, "blank")])
        self.assert_restored(fake)

    def test_fresh_values_on_wake(self):
        fake = Fake(self)
        seen = []
        real = cm.draw_screen
        self.addCleanup(setattr, cm, "draw_screen", real)
        cm.draw_screen = lambda c, p, ch: (seen.append(p), real(c, p, ch))
        fake.key(15, TAP, fd=TOUCH)
        fake.key(16, PRESS, RELEASE)
        capacity = os.path.join(fake.cfg.battery, "capacity")
        fake.unplug = lambda t: t > 11 and bool(fake.put(capacity, 43))
        fake.main()
        self.assertEqual(seen, [42, 43])        # no redraw while unchanged

    def test_unplug_powers_off(self):
        fake = Fake(self)
        fake.unplug = lambda t: t >= 20
        self.assertEqual(fake.main(), 0)
        self.assertEqual(fake.now, 24)
        self.assertEqual(fake.calls[-3:], ["sync", "systemctl", "wait"])
        self.assertFalse(os.path.exists(fake.cfg.idle_marker))
        self.assert_restored(fake)

    def test_three_seconds_unplugged_with_touch_flood(self):
        fake = Fake(self)
        fake.unplug = lambda t: 2 <= t < 5
        for i in range(100):
            fake.key(2 + i * 0.03, TAP, fd=TOUCH)
        fake.key(20, PRESS, RELEASE)
        fake.main()
        self.assertEqual(fake.now, 20)
        self.assert_no_poweroff(fake)

    def test_poweroff_failure_continues_boot(self):
        fake = Fake(self)
        fake.unplug = lambda t: t >= 1
        run = fake.cfg.run

        def failing(argv):
            if argv[0] == "systemctl":
                raise cm.subprocess.CalledProcessError(1, argv)
            return run(argv)
        fake.cfg.run = failing
        self.assertEqual(fake.main(), 0)
        self.assertNotIn("wait", fake.calls)
        self.assert_restored(fake)

    def test_missing_power_key(self):
        fake = Fake(self)
        fake.cfg.power_name = "absent"
        self.assertEqual(fake.main(), 0)
        self.assertEqual(fake.screens, [])
        self.assertEqual([c for c in fake.calls if c != "dmesg"], [])
        self.assert_restored(fake)

    def test_grab_refused(self):
        fake = Fake(self)

        def ioctl(fd, req, arg):
            raise OSError("busy")
        fake.cfg.ioctl = ioctl
        self.assertEqual(fake.main(), 0)
        self.assertEqual(fake.screens, [])

    def test_missing_touch_is_fine(self):
        fake = Fake(self)
        fake.cfg.touch_name = "absent"
        fake.key(2, PRESS, RELEASE)
        fake.main()
        self.assertIn("leaving: power", fake.output)

    def test_long_power_key_name(self):
        fake = Fake(self)
        fake.put(os.path.join(fake.cfg.input_sys, "event7", "device", "name"),
                 "pmic-keys: KEY_POWER\n")
        fake.key(2, PRESS, RELEASE)
        fake.main()
        self.assertIn("leaving: power", fake.output)

    def test_lost_touch_is_fine(self):
        fake = Fake(self)

        def read_events(fd):
            if fd == TOUCH:
                raise OSError("gone")
            return fake.pending.pop(fd)
        fake.cfg.read_events = read_events
        fake.key(2, TAP, fd=TOUCH)
        fake.key(3, PRESS, RELEASE)
        fake.main()
        self.assertIn("leaving: power", fake.output)
        self.assert_restored(fake)

    def test_exception_restores(self):
        for error in (RuntimeError("boom"), KeyboardInterrupt(), cm.Stop("SIGTERM")):
            fake = Fake(self)

            def unplug(t, error=error):
                if t >= 12:             # screen is blanked by now
                    raise error
                return False
            fake.unplug = unplug
            self.assertEqual(fake.main(), 0)
            self.assert_restored(fake)
            self.assert_no_poweroff(fake)

    def test_one_failing_restore_step(self):
        fake = Fake(self)
        ioctl = fake.cfg.ioctl

        def failing(fd, req, arg):
            ioctl(fd, req, arg)
            if req == cm.KDSETMODE and arg == cm.KD_TEXT:
                raise OSError("no tty")
        fake.cfg.ioctl = failing
        fake.key(2, PRESS, RELEASE)
        self.assertEqual(fake.main(), 0)
        self.assert_restored(fake)

    def test_restore_twice(self):
        fake = Fake(self)
        hw = cm.Hardware(fake.cfg)
        hw.open_power()
        hw.take_screen()
        hw.blank()
        hw.restore()
        hw.restore()
        self.assert_restored(fake)

    def test_bad_framebuffer(self):
        fake = Fake(self, stride=4)
        self.assertEqual(fake.main(), 0)
        self.assert_restored(fake)

    def test_runs_once(self):
        fake = Fake(self)
        fake.key(2, PRESS, RELEASE)
        fake.main()
        fake.calls.clear()
        self.assertEqual(fake.main(), 0)
        self.assertEqual(fake.calls, [])

    def test_no_entry_leaves_hardware_alone(self):
        fake = Fake(self, log="")
        self.assertEqual(fake.main(), 0)
        self.assertEqual(fake.calls, ["dmesg", "journalctl"])
        self.assertEqual(fake.screens, [])

    def test_check(self):
        fake = Fake(self)
        self.assertEqual(fake.main("--check"), 0)
        self.assertIn("would hold", fake.output)
        self.assertEqual(fake.calls, ["dmesg"])
        self.assertFalse(os.path.exists(fake.cfg.done_marker))

    def test_demo(self):
        fake = Fake(self, log="")
        fake.unplug = lambda t: True
        self.assertEqual(fake.main("--demo", "30"), 0)
        self.assertEqual(fake.now, 30)
        self.assert_no_poweroff(fake)
        self.assert_restored(fake)
        self.assertFalse(os.path.exists(fake.cfg.done_marker))

    def test_bad_arguments_exit_zero(self):
        self.assertEqual(Fake(self).main("--nonsense"), 0)


class Splash(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = temp.name
        os.makedirs(os.path.join(self.root, "run"))
        os.makedirs(os.path.join(self.root, "proc/77"))
        self.cfg = cm.Config(self.root)
        self.killed, self.naps = [], 0
        self.cfg.sleep = self.nap
        self.cfg.kill = self.kill

    def nap(self, seconds):
        self.naps += 1

    def kill(self, pid, sig):
        self.killed.append((pid, sig))
        os.remove(os.path.join(self.root, "proc/77/stat"))

    def put(self, path, text):
        with open(os.path.join(self.root, path), "w") as f:
            f.write(text)

    def test_signals_the_splash(self):
        self.put("run/p3s-splash.pid", "77\n")
        self.put("proc/77/stat", "77 (p3s-splash) S 1 1")
        cm.stop_splash(self.cfg)
        self.assertEqual(self.killed, [(77, 15)])

    def test_waits_but_gives_up(self):
        self.put("run/p3s-splash.pid", "77\n")
        self.put("proc/77/stat", "77 (p3s-splash) S 1 1")
        self.cfg.kill = lambda pid, sig: None
        with contextlib.redirect_stdout(io.StringIO()):
            cm.stop_splash(self.cfg)
        self.assertEqual(self.naps, 25)

    def test_no_pid_file_bad_pid_file_and_gone(self):
        cm.stop_splash(self.cfg)
        for text in ("", "x", "-1", "1", "78"):
            self.put("run/p3s-splash.pid", text)
            cm.stop_splash(self.cfg)
        self.assertEqual(self.killed, [])

    def test_stale_pid_of_another_program_or_zombie(self):
        self.put("run/p3s-splash.pid", "77\n")
        for stat in ("77 (bash) S 1 1", "77 (p3s-splash) Z 1 1"):
            self.put("proc/77/stat", stat)
            cm.stop_splash(self.cfg)
        self.assertEqual(self.killed, [])


class Events(unittest.TestCase):
    def test_read_events(self):
        r, w = os.pipe()
        self.addCleanup(os.close, r)
        os.set_blocking(r, False)
        self.assertEqual(cm.read_events(r), [])
        os.write(w, struct.pack("llHHi", 1, 2, cm.EV_KEY, cm.KEY_POWER, 1))
        self.assertEqual(cm.read_events(r), [PRESS])
        os.close(w)
        with self.assertRaises(OSError):
            cm.read_events(r)


if __name__ == "__main__":
    unittest.main()
