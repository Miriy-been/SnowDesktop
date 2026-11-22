-- weather/modules/codes.lua - pure mapping helpers for the weather widget.
-- WMO weather-code classification (Open-Meteo), weekday math and day/night
-- resolution. Only string/table/math are used, so the module runs in the
-- widget test sandbox.

local codes = {}

local KIND_KEYS = {
    "lua_widget.weather.wmo_0",
    "lua_widget.weather.wmo_1",
    "lua_widget.weather.wmo_2",
    "lua_widget.weather.wmo_3",
    "lua_widget.weather.wmo_45",
    "lua_widget.weather.wmo_51",
    "lua_widget.weather.wmo_61",
    "lua_widget.weather.wmo_63",
    "lua_widget.weather.wmo_65",
    "lua_widget.weather.wmo_71",
    "lua_widget.weather.wmo_75",
    "lua_widget.weather.wmo_95",
}

--- Map a WMO weather code to a localization key for the condition text.
function codes.wmoTextKey(code)
    local numeric = tonumber(code) or 3
    if numeric == 0 then return KIND_KEYS[1]
    elseif numeric == 1 then return KIND_KEYS[2]
    elseif numeric == 2 then return KIND_KEYS[3]
    elseif numeric == 3 then return KIND_KEYS[4]
    elseif numeric == 45 or numeric == 48 then return KIND_KEYS[5]
    elseif numeric >= 51 and numeric <= 57 then return KIND_KEYS[6]
    elseif numeric == 61 or numeric == 66 or numeric == 80 then
        return KIND_KEYS[7]
    elseif numeric == 63 or numeric == 81 then return KIND_KEYS[8]
    elseif numeric == 65 or numeric == 67 or numeric == 82 then
        return KIND_KEYS[9]
    elseif numeric == 71 or numeric == 73 or numeric == 77 or
        numeric == 85 then
        return KIND_KEYS[10]
    elseif numeric == 75 or numeric == 86 then return KIND_KEYS[11]
    elseif numeric >= 95 then return KIND_KEYS[12]
    end
    return KIND_KEYS[4]
end

--- Map a WMO weather code to a drawable glyph kind: sun, moon, cloudSun,
-- cloudMoon, cloud, rain, rainHeavy, thunder, snow, fog.
function codes.wmoKind(code, isNight)
    local numeric = tonumber(code) or 3
    if numeric == 0 then
        return isNight and "moon" or "sun"
    elseif numeric == 1 or numeric == 2 then
        return isNight and "cloudMoon" or "cloudSun"
    elseif numeric == 45 or numeric == 48 then
        return "fog"
    elseif numeric >= 51 and numeric <= 67 then
        return "rain"
    elseif numeric == 80 or numeric == 81 then
        return "rain"
    elseif numeric == 82 then
        return "rainHeavy"
    elseif numeric >= 71 and numeric <= 77 then
        return "snow"
    elseif numeric == 85 or numeric == 86 then
        return "snow"
    elseif numeric >= 95 then
        return "thunder"
    end
    return "cloud"
end

--- Map a wind bearing in degrees to one of eight localization keys.
function codes.windKey(degrees)
    local numeric = tonumber(degrees) or 0
    if numeric < 0 or numeric >= 360 then numeric = 0 end
    local bearing = math.floor((numeric + 22.5) / 45) % 8
    local keys = {
        "lua_widget.weather.wind_n",
        "lua_widget.weather.wind_ne",
        "lua_widget.weather.wind_e",
        "lua_widget.weather.wind_se",
        "lua_widget.weather.wind_s",
        "lua_widget.weather.wind_sw",
        "lua_widget.weather.wind_w",
        "lua_widget.weather.wind_nw",
    }
    return keys[bearing + 1]
end

--- Admin level encoded in a GeoNames feature code: 1 = country capital,
-- 2 = first-order (province), 3 = second-order (city), 4 = third-order
-- (district/county). Returns 0 for non-administrative or missing codes.
local function featureRank(candidate)
    local code = tostring(candidate and candidate.feature_code or "")
    local digit = code:match("^PPLA([1-4])$")
    if digit then return 5 - tonumber(digit) end
    if code == "PPLA" or code == "PPLC" then return 5 end
    if code:match("^PPL") then return 1 end
    return 0
end

--- Whether a string contains any character outside plain ASCII.
local function hasNonAscii(value)
    for index = 1, #value do
        if value:byte(index) > 127 then return true end
    end
    return false
end

--- Whether a candidate name is comparable to the query by text.
--
-- Pinyin is the crux: querying "Pudong" returns "浦东新区" (Chinese name) and
-- "Pudong" (a village in Shanxi or the Philippines). Comparing those names
-- textually is meaningless — one is transliterated, the other is not — and
-- doing so lets a literal latin village outrank the intended Chinese city.
-- So a text comparison only counts when BOTH sides use the same script:
-- CJK query against CJK name, or latin query against latin name.
local function comparable(name, normalized)
    if name == "" or normalized == "" then return false end
    return hasNonAscii(name) == hasNonAscii(normalized)
end

--- Text match tier of a candidate name against the normalized query:
-- 3 exact, 2 prefix, 1 contains, 0 no comparable text match.
local function matchTier(name, normalized)
    if not comparable(name, normalized) then return 0 end
    if name == normalized then return 3 end
    if name:sub(1, #normalized) == normalized then return 2 end
    if name:find(normalized, 1, true) then return 1 end
    return 0
end

--- Score one geocoding candidate for the query. Higher is better.
-- Only meaningful among candidates of the same match tier; see pickLocation.
local function scoreCandidate(candidate, normalized)
    if type(candidate) ~= "table" then return nil end
    local name = string.lower(tostring(candidate.name or ""))
    if name == "" then return nil end
    local lat = tonumber(candidate.latitude)
    local lon = tonumber(candidate.longitude)
    if not lat or not lon then return nil end
    if lat < -90 or lat > 90 or lon < -180 or lon > 180 then return nil end

    local tier = matchTier(name, normalized)
    -- Population is the strongest signal among equally good name matches.
    -- Log-scale it so one megacity cannot drown out every other factor, and
    -- keep its maximum (60) far below one tier step so it never promotes a
    -- weaker textual match.
    local population = tonumber(candidate.population) or 0
    if population < 0 then population = 0 end
    local populationScore = 0
    if population >= 1 then
        populationScore = math.min(6, math.log(population, 10)) * 10
    end

    return tier * 1000 + populationScore + featureRank(candidate)
end

--- Pick the best geocoding result for a query.
--
-- Ordering rationale:
--
--  * A pinyin/latin query ("Pudong", "Chaoyang") is left entirely to
--    Open-Meteo's own relevance ranking. The API performs the transliteration
--    match itself and already returns 浦东新区 (Shanghai) before 浦东 (a
--    Zhejiang village), and 朝阳市 (Liaoning, 410k) before 朝阳 (Chongqing,
--    13k). Comparing a latin query against latin *transliterations* of Chinese
--    villages is meaningless — a Shanxi village literally spelled "Pudong"
--    would exact-match — so re-ranking there only makes things worse.
--
--  * A CJK query ("杭州") is re-ranked because every candidate name is then
--    directly comparable, and among equally exact matches the larger
--    administrative unit must win. Open-Meteo returns "杭州" twice — Zhejiang
--    (PPLA, population 11.9M) and a Sichuan village (PPL, no population)
--    1725 km away — and the old first-match rule could keep the village.
--
--  * Among CJK candidates of the same match tier, ordering uses population
--    (log-scaled, capped so it never crosses a tier boundary) and then the
--    GeoNames feature code.
--
-- Ties keep the earlier (API relevance order) candidate.
function codes.pickLocation(results, query)
    if type(results) ~= "table" or #results == 0 then return nil end
    local normalized = string.lower(tostring(query or ""))
    -- Latin/pinyin (or empty) query: keep the API's ordering.
    if not hasNonAscii(normalized) then return results[1] end

    local bestTier = 0
    for index = 1, #results do
        local candidate = results[index]
        if type(candidate) == "table" then
            local name = string.lower(tostring(candidate.name or ""))
            local tier = matchTier(name, normalized)
            if tier > bestTier then bestTier = tier end
        end
    end
    -- No candidate shares the query's script: trust the API order.
    if bestTier == 0 then return results[1] end

    local best, bestScore = nil, nil
    for index = 1, #results do
        local candidate = results[index]
        local score = scoreCandidate(candidate, normalized)
        if score and score >= bestTier * 1000 and
            (not bestScore or score > bestScore) then
            best, bestScore = candidate, score
        end
    end
    return best or results[1]
end

--- Parse a "latitude,longitude" coordinate pair such as "26.43, 106.67".
-- Returns two numbers when the value is a valid coordinate pair, otherwise
-- nil (letting the caller treat the value as a place-name query).
function codes.parseCoords(value)
    if type(value) ~= "string" then return nil end
    local latText, lonText = value:match(
        "^%s*(-?%d+%.?%d*)%s*,%s*(-?%d+%.?%d*)%s*$")
    local lat = tonumber(latText)
    local lon = tonumber(lonText)
    if not lat or not lon then return nil end
    if lat < -90 or lat > 90 or lon < -180 or lon > 180 then
        return nil
    end
    return lat, lon
end

--- Localization keys for a refresh failure.
--
-- A geocoding miss is not a network problem: telling the user to "check your
-- network" when the city name simply was not found sends them looking in the
-- wrong place, and the real fix (correct the name or enter coordinates) is
-- in the settings. Returns the title key and the hint key.
function codes.failureTextKeys(failure)
    if failure == "location" then
        return "lua_widget.weather.location_not_found",
            "lua_widget.weather.location_hint"
    end
    return "lua_widget.weather.request_failed",
        "lua_widget.weather.settings_hint"
end

--- Weekday index from an ISO date string "YYYY-MM-DD". 0 = Sunday .. 6 =
-- Saturday, via Zeller's congruence. Returns nil for malformed input.
function codes.weekdayFromISO(date)
    if type(date) ~= "string" then return nil end
    local year, month, day = date:match("^(%d%d%d%d)-(%d%d)-(%d%d)$")
    year = tonumber(year)
    month = tonumber(month)
    day = tonumber(day)
    if not year or not month or not day then return nil end
    if month <= 2 then
        year = year - 1
        month = month + 12
    end
    local century = math.floor(year / 100)
    local yearOfCentury = year % 100
    local h = (day + math.floor((month + 1) * 26 / 10) + yearOfCentury +
        math.floor(yearOfCentury / 4) + math.floor(century / 4) +
        5 * century) % 7
    return (h + 6) % 7
end

--- Whether the moment "HH:MM" falls outside [sunrise, sunset] (inclusive).
-- All arguments are "HH:MM" strings; missing values resolve to daytime.
function codes.isNight(time, sunrise, sunset)
    if type(time) ~= "string" or type(sunrise) ~= "string" or
        type(sunset) ~= "string" then
        return false
    end
    local hour, minute = time:match("^(%d%d?):(%d%d)$")
    local riseHour, riseMinute = sunrise:match("^(%d%d?):(%d%d)$")
    local setHour, setMinute = sunset:match("^(%d%d?):(%d%d)$")
    if not hour or not riseHour or not setHour then return false end
    local minutes = tonumber(hour) * 60 + tonumber(minute or 0)
    local rise = tonumber(riseHour) * 60 + tonumber(riseMinute or 0)
    local set = tonumber(setHour) * 60 + tonumber(setMinute or 0)
    return minutes < rise or minutes >= set
end

--- Numeric hour from an ISO datetime value like "2026-09-15T21:00".
function codes.hourFromISO(value)
    if type(value) ~= "string" then return nil end
    return tonumber(value:match("T(%d%d?):"))
end

return codes
