from house import Sensor, Thermostat

t = Thermostat(21)
print(t.step(2.5), t.step(), Thermostat.clamp(30, 5, 25))
t.target = 17
print(t.target, t.heating, Thermostat.mean([1, 2, 6]), Thermostat.mean([]))
t.sensor.offset = -0.25
print(t.sensor.name, t.sensor.offset)

for mistake in (
    lambda: t.step("warm"),
    lambda: Thermostat.clamp(1, 2),
    lambda: setattr(t, "current", 1),
    lambda: t.colour,
    lambda: t.unlock(5),
    lambda: Sensor(5),
):
    try:
        mistake()
    except Exception as error:
        print(f"{type(error).__name__}: {error}")
