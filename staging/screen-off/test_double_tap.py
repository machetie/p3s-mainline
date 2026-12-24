#!/usr/bin/env python3
"""Host tests of the double tap detector in p3s-panel-power."""
import importlib.machinery
import importlib.util
import os
import unittest

path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "p3s-panel-power")
spec = importlib.util.spec_from_loader("pp", importlib.machinery.SourceFileLoader("pp", path))
pp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pp)
A = pp.EV_ABS


def run(*touches, tap=None):
    """touches: (down, up, x, y[, x at the end]); returns the wake times."""
    tap, out = tap or pp.DoubleTap(), []
    for down, up, x, y, *end in touches:
        events = [(down, A, pp.MT_ID, 1), (down, A, pp.MT_X, x), (down, A, pp.MT_Y, y), (down, 0, 0, 0)]
        if end:
            events += [(up, A, pp.MT_X, end[0]), (up, 0, 0, 0)]
        events += [(up, A, pp.MT_ID, -1), (up, 0, 0, 0)]
        out += [e[0] for e in events if tap.feed(*e)]
    return out


class Test(unittest.TestCase):
    def test_double(self):
        self.assertEqual(run((1, 1.08, 2000, 2000), (1.25, 1.33, 2050, 2020)), [1.33])

    def test_single_and_slow(self):
        self.assertEqual(run((1, 1.08, 2000, 2000)), [])
        self.assertEqual(run((1, 1.08, 2000, 2000), (1.6, 1.7, 2000, 2000)), [])

    def test_long_press(self):
        self.assertEqual(run((1, 1.5, 2000, 2000), (1.6, 1.7, 2000, 2000)), [])

    def test_far_apart(self):
        self.assertEqual(run((1, 1.08, 500, 2000), (1.25, 1.33, 3500, 2000)), [])

    def test_swipes(self):
        self.assertEqual(run((1, 1.1, 1000, 2000, 2000), (1.25, 1.35, 1000, 2000, 2000)), [])

    def test_triple_wakes_once(self):
        self.assertEqual(run(*[(1 + i * .2, 1.08 + i * .2, 2000, 2000) for i in range(3)]), [1.28])

    def test_slow_then_double(self):
        self.assertEqual(run((1, 1.08, 9, 9), (2, 2.08, 9, 9), (2.2, 2.28, 9, 9)), [2.28])

    def test_two_fingers(self):
        t = pp.DoubleTap()
        got = []
        for n in (1.0, 1.2):
            for e in ((n, A, pp.MT_SLOT, 0), (n, A, pp.MT_ID, 1), (n, A, pp.MT_SLOT, 1), (n, A, pp.MT_ID, 2),
                      (n, 0, 0, 0), (n + .05, A, pp.MT_ID, -1), (n + .05, A, pp.MT_SLOT, 0),
                      (n + .05, A, pp.MT_ID, -1), (n + .05, 0, 0, 0)):
                got.append(t.feed(*e))
        self.assertFalse(any(got))
        self.assertEqual(run((3, 3.08, 9, 9), (3.2, 3.28, 9, 9), tap=t), [3.28])

    def test_unchanged_position_is_not_resent(self):
        t = pp.DoubleTap(0, [2000], [2000])
        got = [t.feed(*e) for n in (1.0, 1.2) for e in
               ((n, A, pp.MT_ID, 1), (n, 0, 0, 0), (n + .05, A, pp.MT_ID, -1), (n + .05, 0, 0, 0))]
        self.assertEqual(got.count(True), 1)

    def test_finger_already_down(self):
        t = pp.DoubleTap()
        t.feed(1, A, pp.MT_ID, -1)
        self.assertEqual(run((1.1, 1.18, 9, 9), tap=t), [])


unittest.main()
