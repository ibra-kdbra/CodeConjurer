local t = Thermostat.new(21)
print(t:step(2.5), t:step())
print(Thermostat.clamp(30, 5, 25))
t.target = 17
print(t.target, t.heating)

-- The object `kitchen` belongs to the C++ program.
kitchen.target = 22

-- The sensor goes to the thermostat for good; what comes back is a reference to it.
local window = t:add(Sensor.new("window"))
window.offset = -0.25
print(window.name, window.offset, #t:names())

-- Mistakes are errors of Lua.
for _, mistake in ipairs {
    function() t:step("warm") end,
    function() t.step(1) end,
    function() Thermostat.clamp(1, 2) end,
    function() t.current = 1 end,
    function() print(t.colour) end,
    function() t:add(nil) end,
} do
    print(select(2, pcall(mistake)))
end
