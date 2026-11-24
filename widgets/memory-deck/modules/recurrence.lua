-- memory-deck/modules/recurrence.lua - refresh cadence math.
-- Pure Lua so the daily/interval rules are unit tested instead of only being
-- exercised by hand in the running widget.

local recurrence = {}

--- Parse "HH:MM" into `{ hour, minute }`, falling back to the default.
function recurrence.parseClock(value, defaultHour, defaultMinute)
    local hour, minute = tostring(value or ""):match("^(%d%d?):(%d%d)$")
    hour = tonumber(hour)
    minute = tonumber(minute)
    if not hour or not minute or hour > 23 or minute > 59 then
        return defaultHour or 6, defaultMinute or 0
    end
    return hour, minute
end

--- Minutes remaining until the next occurrence of the daily target time.
--- A target equal to the current minute waits a full day, never zero.
function recurrence.minutesUntil(hour, minute, currentHour, currentMinute)
    local delta = (hour * 60 + minute) - (currentHour * 60 + currentMinute)
    if delta <= 0 then delta = delta + 1440 end
    return delta
end

return recurrence
