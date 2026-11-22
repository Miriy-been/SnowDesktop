-- weather/tests/test_codes.lua - WMO mapping, weekday and night helpers.
local codes = module.require("modules/codes.lua")

return {
    ["maps WMO codes to day and night glyphs"] = function()
        assert(codes.wmoKind(0, false) == "sun", "0 day")
        assert(codes.wmoKind(0, true) == "moon", "0 night")
        assert(codes.wmoKind(2, false) == "cloudSun", "2 day")
        assert(codes.wmoKind(2, true) == "cloudMoon", "2 night")
        assert(codes.wmoKind(3, false) == "cloud", "overcast")
        assert(codes.wmoKind(nil, false) == "cloud", "nil code")
        return true
    end,
    ["maps WMO codes to precipitation and sky glyphs"] = function()
        assert(codes.wmoKind(45, false) == "fog", "fog")
        assert(codes.wmoKind(51, false) == "rain", "drizzle")
        assert(codes.wmoKind(61, false) == "rain", "rain")
        assert(codes.wmoKind(65, false) == "rain", "heavy rain falls back")
        assert(codes.wmoKind(82, false) == "rainHeavy", "violent showers")
        assert(codes.wmoKind(71, false) == "snow", "snow")
        assert(codes.wmoKind(86, false) == "snow", "snow showers")
        assert(codes.wmoKind(95, false) == "thunder", "thunderstorm")
        return true
    end,
    ["maps WMO codes to localization keys"] = function()
        assert(codes.wmoTextKey(0) == "lua_widget.weather.wmo_0", "clear")
        assert(codes.wmoTextKey(2) == "lua_widget.weather.wmo_2", "partly")
        assert(codes.wmoTextKey(48) == "lua_widget.weather.wmo_45", "rime fog")
        assert(codes.wmoTextKey(57) == "lua_widget.weather.wmo_51", "drizzle")
        assert(codes.wmoTextKey(65) == "lua_widget.weather.wmo_65", "heavy")
        assert(codes.wmoTextKey(99) == "lua_widget.weather.wmo_95", "storm")
        return true
    end,
    ["maps wind bearings to eight sectors"] = function()
        assert(codes.windKey(0) == "lua_widget.weather.wind_n", "north")
        assert(codes.windKey(135) == "lua_widget.weather.wind_se", "southeast")
        assert(codes.windKey(270) == "lua_widget.weather.wind_w", "west")
        assert(codes.windKey(359) == "lua_widget.weather.wind_n", "wrap")
        assert(codes.windKey(-90) == "lua_widget.weather.wind_n", "negative")
        return true
    end,
    -- Geo fixtures use real Open-Meteo names and coordinates so the scoring
    -- rules are exercised against actual responses. The CJK values are built
    -- from code points precisely so that no user-facing text lives here.
    ["picks geocoding candidates by match quality"] = function()
        local hangzhou = { name = "\u{676D}\u{5DDE}", latitude = 30.29, longitude = 120.16 }
        local binjiang = { name = "\u{6EE8}\u{6C5F}", latitude = 30.21, longitude = 120.21 }
        local changhe = { name = "\u{957F}\u{6CB3}", latitude = 30.20, longitude = 120.19 }
        local exact = codes.pickLocation(
            { hangzhou, binjiang, changhe }, binjiang.name)
        assert(exact == binjiang, "exact match")
        local prefix = codes.pickLocation(
            { hangzhou, binjiang, changhe }, binjiang.name:sub(1, 2))
        assert(prefix == binjiang, "prefix match")
        local fallback = codes.pickLocation(
            { hangzhou, binjiang }, "\u{65E0}\u{5173}")
        assert(fallback == hangzhou, "fallback")
        assert(codes.pickLocation(nil, "x") == nil, "no results")
        return true
    end,
    ["prefers the larger administrative unit among equal name matches"] = function()
        -- Real Open-Meteo response: a Zhejiang city (PPLA, 11.9M) and a
        -- Sichuan village (PPL, no population) 1725 km away share one name.
        -- The village must never win, whatever order the API returns.
        local zhejiang = { name = "\u{676D}\u{5DDE}", latitude = 30.29365,
            longitude = 120.16142, feature_code = "PPLA",
            population = 11936010 }
        local sichuan = { name = "\u{676D}\u{5DDE}", latitude = 30.06517,
            longitude = 102.19527, feature_code = "PPL" }
        local forward = codes.pickLocation(
            { zhejiang, sichuan }, zhejiang.name)
        assert(forward == zhejiang, "correct city first")
        local reversed = codes.pickLocation(
            { sichuan, zhejiang }, zhejiang.name)
        assert(reversed == zhejiang, "correct city survives API reordering")
        return true
    end,
    ["leaves pinyin queries to the API relevance order"] = function()
        -- Open-Meteo performs the transliteration match itself and already
        -- ranks Shanghai's district (PPLA4, 5.68M) before a Shanxi village
        -- literally spelled "Pudong". Re-ranking a latin query would let that
        -- village's exact literal match win, so the API order must be kept.
        local district = { name = "\u{6D66}\u{4E1C}\u{65B0}\u{533A}", latitude = 31.23995,
            longitude = 121.50094, feature_code = "PPLA4",
            population = 5681512 }
        local literalVillage = { name = "Pudong", latitude = 35.2,
            longitude = 111.4, feature_code = "PPL" }
        local chosen = codes.pickLocation(
            { district, literalVillage }, "Pudong")
        assert(chosen == district, "pinyin query keeps API order")
        -- A CJK query is re-ranked normally.
        local cjk = codes.pickLocation(
            { literalVillage, district }, "\u{6D66}\u{4E1C}")
        assert(cjk == district, "CJK query matches on text")
        return true
    end,
    ["rejects candidates without usable coordinates"] = function()
        local broken = { name = "\u{676D}\u{5DDE}", latitude = 30.29 }
        local usable = { name = "\u{676D}\u{5DDE}", latitude = 30.29,
            longitude = 120.16 }
        assert(codes.pickLocation({ broken, usable }, usable.name) == usable,
            "candidate missing longitude is skipped")
        -- Nothing usable still returns a candidate so the caller can raise
        -- its own error instead of crashing on nil.
        assert(codes.pickLocation({ broken }, broken.name) == broken,
            "unusable-only fallback")
        return true
    end,
    ["distinguishes a missing location from a network failure"] = function()
        local title, hint = codes.failureTextKeys("location")
        assert(title == "lua_widget.weather.location_not_found",
            "location miss gets its own title")
        assert(hint == "lua_widget.weather.location_hint",
            "location miss points at the city setting")
        title, hint = codes.failureTextKeys("network")
        assert(title == "lua_widget.weather.request_failed",
            "network keeps the generic title")
        assert(hint == "lua_widget.weather.settings_hint",
            "network keeps the generic hint")
        title, hint = codes.failureTextKeys(nil)
        assert(title == "lua_widget.weather.request_failed",
            "unknown failure falls back to network copy")
        return true
    end,
    ["parses manual coordinate pairs"] = function()
        local lat, lon = codes.parseCoords("26.43,106.67")
        assert(lat == 26.43 and lon == 106.67, "plain pair")
        lat, lon = codes.parseCoords(" 26.43 , 106.67 ")
        assert(lat == 26.43 and lon == 106.67, "spaced pair")
        lat, lon = codes.parseCoords("-34.6,-58.4")
        assert(lat == -34.6 and lon == -58.4, "negative pair")
        assert(codes.parseCoords("杭州") == nil, "place name") -- l10n-allow: 地名应被拒绝解析为坐标
        assert(codes.parseCoords("91,10") == nil, "latitude range")
        assert(codes.parseCoords("10,200") == nil, "longitude range")
        return true
    end,
    ["computes weekdays from ISO dates"] = function()
        -- 2026-09-13 is a Sunday, 2026-09-19 a Saturday.
        assert(codes.weekdayFromISO("2026-09-13") == 0, "Sunday")
        assert(codes.weekdayFromISO("2026-09-14") == 1, "Monday")
        assert(codes.weekdayFromISO("2026-09-19") == 6, "Saturday")
        -- 2000-01-01 was a Saturday.
        assert(codes.weekdayFromISO("2000-01-01") == 6, "millennium")
        assert(codes.weekdayFromISO("bad") == nil, "malformed")
        return true
    end,
    ["resolves night time against sunrise and sunset"] = function()
        assert(codes.isNight("23:00", "06:00", "18:00") == true, "late")
        assert(codes.isNight("03:00", "06:00", "18:00") == true, "early")
        assert(codes.isNight("12:00", "06:00", "18:00") == false, "noon")
        assert(codes.isNight("18:00", "06:00", "18:00") == true, "sunset")
        assert(codes.isNight("12:00", nil, "18:00") == false, "missing rise")
        return true
    end,
    ["extracts hours from ISO datetimes"] = function()
        assert(codes.hourFromISO("2026-09-15T21:00") == 21, "21h")
        assert(codes.hourFromISO("bad") == nil, "malformed")
        return true
    end,
}
