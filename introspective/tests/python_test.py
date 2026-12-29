"""The binding for Python 3. Usage: python_test.py DIRECTORY_OF_THE_MODULE"""
import gc
import sys
import unittest

sys.path.insert(0, sys.argv.pop(1))
from house import Sensor, Thermostat  # noqa: E402


class Binding(unittest.TestCase):
    def error(self, kind, text, function):
        with self.assertRaises(kind) as caught:
            function()
        self.assertEqual(str(caught.exception), text)

    def test_functions_and_properties(self):
        t = Thermostat()
        self.assertEqual((t.target, t.current, t.heating), (20.0, 18.0, True))
        self.assertEqual((t.step(2.5), t.step(), t.step(1)), (22.5, 23.0, 24.0))
        t.target = 17
        self.assertEqual((t.target, t.heating), (17.0, False))
        self.assertEqual((Thermostat.clamp(30, 5, 25), t.clamp(1, 5, 25)), (25.0, 5.0))
        self.assertEqual(Thermostat(5).target, 5.0)
        self.assertEqual((Thermostat.mean([1, 2.0, 6]), Thermostat.mean([])), (3.0, None))
        t.code = 77
        self.assertIsNone(t.unlock(77))

    def test_mistakes(self):
        t = Thermostat()
        self.error(TypeError, "step: no form fits these arguments, possible are step(float), step()", lambda: t.step("a"))
        self.error(TypeError, "clamp: 3 arguments expected, got 2", lambda: Thermostat.clamp(1, 2))
        self.error(TypeError, "clamp: argument 3: float expected, got str", lambda: Thermostat.clamp(1, 2, "3"))
        self.error(TypeError, "clamp: argument 1: float expected, got bool", lambda: Thermostat.clamp(True, 2, 3))
        self.error(TypeError, "clamp: argument 1: float expected, got int", lambda: Thermostat.clamp(10**400, 2, 3))
        self.error(TypeError, "mean: argument 1: list of float expected, got list", lambda: Thermostat.mean([1, "2"]))
        self.error(TypeError, "mean: argument 1: list of float expected, got int", lambda: Thermostat.mean(1))
        self.error(TypeError, "Sensor: argument 1: str expected, got int", lambda: Sensor(5))
        self.error(TypeError, "Sensor: 1 argument expected, got 0", Sensor)
        self.error(TypeError, "Sensor: argument 1: str expected, got str", lambda: Sensor("\ud800"))
        self.error(TypeError, "a C++ constructor has no arguments with names", lambda: Sensor(name="x"))
        self.error(ValueError, "wrong code", lambda: t.unlock(1))
        for wrong in (2**31, -(2**31) - 1, 10**30, 1.0, True, None, "1"):
            with self.assertRaises(TypeError):
                t.code = wrong
        t.code = 2**31 - 1
        with self.assertRaises(TypeError):
            t.target = "warm"
        with self.assertRaises(AttributeError):
            t.current = 1
        with self.assertRaises(AttributeError):
            t.colour
        with self.assertRaises(AttributeError):
            t.colour = 1
        with self.assertRaises(AttributeError):
            t.code
        with self.assertRaises(AttributeError):
            del t.target
        with self.assertRaises(TypeError):
            t.sensor.offset = 1e300  # too large for a float of C++
        t.sensor.offset = float("inf")
        self.assertEqual(t.sensor.offset, float("inf"))
        with self.assertRaises(TypeError):
            Thermostat.step(Sensor("x"), 1)
        self.assertEqual(t.target, 20.0)

    def test_references(self):
        t = Thermostat()
        sensor = t.sensor
        sensor.offset = 2
        self.assertEqual((t.sensor.offset, sensor.name), (2.0, "window"))
        mine = Sensor("d\u00f6r \U0001f600\0")
        t.sensor = mine
        self.assertEqual(sensor.name, "d\u00f6r \U0001f600\0")
        mine.offset = 9
        self.assertEqual(sensor.offset, 0.0)  # the thermostat has a copy
        with self.assertRaises(TypeError):
            t.sensor = t
        del t
        gc.collect()
        sensor.offset = 3  # the thermostat is still there because its part is used
        self.assertEqual(sensor.offset, 3.0)

    def test_nothing_is_left_over(self):
        def work():
            for _ in range(2000):
                t = Thermostat(5)
                part = t.sensor
                t.sensor = Sensor("a long name that needs memory of its own")
                part.name, t.heating, t.mean([1, 2])
                for mistake in (lambda: t.step("a"), lambda: t.unlock(5), lambda: Sensor(1)):
                    try:
                        mistake()
                    except (TypeError, ValueError):
                        pass

        work()
        gc.collect()
        before = sys.getallocatedblocks()
        work()
        gc.collect()
        self.assertLess(sys.getallocatedblocks() - before, 200)


if __name__ == "__main__":
    unittest.main()
