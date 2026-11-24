local recurrence = module.require("modules/recurrence.lua")

return {
    ["a valid clock string is parsed"] = function()
        local hour, minute = recurrence.parseClock("07:05", 6, 0)
        assert(hour == 7 and minute == 5)
    end,

    ["invalid clock strings fall back to the default"] = function()
        for _, value in ipairs({ nil, "", "7", "25:00", "06:60", "aa:bb" }) do
            local hour, minute = recurrence.parseClock(value, 6, 30)
            assert(hour == 6 and minute == 30,
                "bad clock value must use the default: " .. tostring(value))
        end
    end,

    ["a later target time stays inside today"] = function()
        assert(recurrence.minutesUntil(9, 0, 6, 0) == 180)
        assert(recurrence.minutesUntil(9, 30, 9, 0) == 30)
    end,

    ["an earlier or equal target time rolls to tomorrow"] = function()
        assert(recurrence.minutesUntil(6, 0, 9, 0) == 1260)
        assert(recurrence.minutesUntil(6, 0, 6, 0) == 1440,
            "an exact match must wait a full day, never fire immediately")
    end,

    ["the minute offset never leaves the day range"] = function()
        for hour = 0, 23 do
            for minute = 0, 59 do
                local delta = recurrence.minutesUntil(hour, minute, 21, 17)
                assert(delta > 0 and delta <= 1440,
                    "delta must be positive and bounded")
                assert(delta == math.floor(delta), "delta must be integral")
            end
        end
    end,
}
