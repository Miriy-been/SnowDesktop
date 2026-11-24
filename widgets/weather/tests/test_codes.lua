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
    ["plans content for every supported widget size"] = function()
        -- Real geometry from snowwidget preview: 2x2 is 192x240 content units,
        -- 3x2 is 292x240, 4x3 is 392x364, 8x3 is 792x364. Row unit is 28 at
        -- two rows and 34.3 at three rows.
        local function plan(width, height, row, extras)
            local input = { width = width, height = height, row = row,
                scale = row / 28, hourlyCount = 8, dailyCount = 7 }
            for key, value in pairs(extras or {}) do input[key] = value end
            return codes.contentPlan(input)
        end

        -- 2x2: tall and narrow, so a stacked hero; only one daily row.
        local small = plan(168, 216, 28)
        assert(small.heroMode == "stacked", "2x2 uses the stacked hero")
        assert(small.dailyRows == 1, "2x2 keeps exactly one daily row")
        assert(small.showHourly and small.hourlyCells >= 1, "2x2 keeps hours")
        assert(small.dailyBar == false, "2x2 drops the range bar")
        -- 2x2 keeps at most two parts, and the stacked hero drops the line
        -- entirely when the measured block does not fit.
        assert(small.detailParts <= 2, "2x2 caps the detail line")

        -- 3x2: the reported crowded case. Landscape-ish, so the row hero.
        local medium = plan(268, 216, 28)
        assert(medium.heroMode == "row", "3x2 uses the row hero")
        assert(medium.showHourly, "3x2 keeps the hourly strip")
        assert(medium.showDaily, "3x2 keeps at least one daily row")
        assert(medium.detailParts <= 2, "3x2 caps the detail line")
        -- The strip must reserve its precipitation row when one is drawn, or
        -- the percentages render below the strip and bleed into the days.
        local withPop = plan(268, 216, 28, { hasPop = true })
        assert(withPop.hourlyPop, "3x2 shows precipitation with room for it")
        assert(withPop.hourlyHeight > medium.hourlyHeight,
            "reserving the precipitation row makes the strip taller")

        -- 4x3: the default size keeps detail and the range bar.
        local standard = plan(368, 340, 34.3)
        assert(standard.heroMode == "row", "4x3 uses the row hero")
        assert(standard.detailParts == 3, "4x3 keeps the full detail line")
        assert(standard.dailyBar, "4x3 keeps the range bar")
        assert(standard.dailyRows >= 2, "4x3 keeps multiple daily rows")
        assert(small.detailParts < standard.detailParts,
            "2x2 shows less detail than the default size")
        assert(small.dailyRows <= standard.dailyRows,
            "2x2 shows no more days than the default size")

        -- 8x3: wide, hero beside the lists.
        local wide = plan(768, 340, 34.3)
        assert(wide.heroMode == "wide", "8x3 uses the side-by-side hero")
        assert(wide.hourlyCells >= 6, "8x3 shows many hourly cells")
        return true
    end,
    ["drops the precipitation row before letting the strip overflow"] = function()
        -- A strip that cannot afford both the glyphs and the percentage line
        -- must sacrifice the percentage, never draw outside its box.
        local tight = codes.contentPlan({
            width = 292, height = 150, row = 28, scale = 1,
            hourlyCount = 8, dailyCount = 7, hasPop = true,
        })
        if tight.showHourly and tight.hourlyPop then
            assert(tight.hourlyHeight >= 28 * 2.3,
                "a pop-bearing strip must reserve the extra row")
        end
        -- When even the plain strip does not fit, hours are dropped instead.
        local tiny = codes.contentPlan({
            width = 292, height = 60, row = 28, scale = 1,
            hourlyCount = 8, dailyCount = 7, hasPop = true,
        })
        assert(tiny.showHourly == false or tiny.hourlyPop == false,
            "a short surface never keeps an unaffordable pop row")
        return true
    end,
    ["degrades detail and daily rows before dropping the core facts"] = function()
        -- The hero (icon, temperature, condition, city) is never dropped at
        -- any size, and at least one daily row survives whenever data exists.
        for _, box in ipairs({
            { 168, 216, 28 }, { 268, 216, 28 }, { 368, 340, 34.3 },
            { 768, 340, 34.3 }, { 268, 340, 34.3 }, { 168, 340, 34.3 },
        }) do
            local result = codes.contentPlan({
                width = box[1], height = box[2], row = box[3],
                scale = box[3] / 28, hourlyCount = 8, dailyCount = 7,
                hasPop = true,
            })
            assert(result.heroMode ~= nil, "every size keeps a hero")
            assert(result.showDaily and result.dailyRows >= 1,
                "every size keeps at least one daily row")
        end
        -- Degenerate input must not crash or claim content.
        local zero = codes.contentPlan({
            width = 0, height = 0, row = 28, scale = 1,
            hourlyCount = 8, dailyCount = 7,
        })
        assert(zero.hourlyCells == 0 and zero.dailyRows == 0,
            "a zero-size surface plans nothing")
        return true
    end,
    ["keeps the side-by-side split on non-integer free-placement surfaces"] = function()
        -- Free placement stores pixels instead of grid spans, so the surface
        -- can take any ratio. The wide hero is a LEFT COLUMN: it must not
        -- subtract itself from the right column's height, or the hourly strip
        -- and daily list stop being planned and the right half stays blank.
        local surface = { width = 564, height = 138, row = 28, scale = 1,
            hourlyCount = 8, dailyCount = 7, horizontalPad = 24 }
        local plan = codes.contentPlan(surface)
        assert(plan.heroMode == "wide", "a 4:1 surface uses the wide split")
        assert(plan.heroWidth > 0 and plan.rightWidth > 0,
            "the wide split sizes both columns")
        assert(plan.heroWidth + plan.rightWidth < surface.width,
            "the columns leave room for the gap")
        assert(plan.showHourly and plan.hourlyCells >= 1,
            "the right column keeps the hourly strip")
        assert(plan.showDaily and plan.dailyRows >= 1,
            "the right column keeps at least one daily row")

        -- The split is only kept while the right column stays readable. A
        -- tall-but-narrow surface at the same ratio has to stack its content
        -- instead of drawing an empty right half.
        local tight = codes.contentPlan({ width = 300, height = 100,
            row = 28, scale = 1, hourlyCount = 8, dailyCount = 7,
            horizontalPad = 24 })
        assert(tight.rightWidth < 150 or tight.heroMode ~= "wide",
            "a right column narrower than one daily row is not planned")
        local narrow = codes.contentPlan({ width = 300, height = 100,
            row = 28, scale = 1, hourlyCount = 8, dailyCount = 7,
            horizontalPad = 24 })
        assert(narrow.heroMode ~= "wide",
            "a surface too narrow for both columns never plans a split")
        assert(narrow.heroWidth == 0 and narrow.rightWidth == 0,
            "a non-wide plan reports no columns")
        return true
    end,
    ["sizes the hero temperature from its own box, not the arrangement"] = function()
        -- One rule for row, stacked and wide heroes. Before this, a 2x3
        -- temperature (36px) was less than half a 4x3 one (77px) even though
        -- both heroes are the same height, and a short 3x2 (54px) was larger.
        local twoByThree = codes.heroTempFont(164, 150.9, 164, 34.3 / 28)
        local fourByThree = codes.heroTempFont(364, 150.9, 226, 34.3 / 28)
        assert(twoByThree > 0 and fourByThree > 0, "both sizes render")
        -- Equal box height must not mean wildly different number sizes.
        local stacked = codes.heroTempFont(168, 150.9, 168, 1)
        local row = codes.heroTempFont(364, 150.9, 226, 1)
        assert(row / stacked < 2.0,
            "the same hero height keeps the numbers comparable")

        -- A narrow room caps the size before the glyphs overflow.
        local cramped = codes.heroTempFont(168, 150.9, 40, 1)
        assert(cramped < codes.heroTempFont(168, 150.9, 168, 1),
            "a narrow text column caps the number size")
        -- Degenerate boxes stay sane instead of returning zero or infinity.
        assert(codes.heroTempFont(0, 0, 0, 1) > 0, "zero box stays positive")
        assert(codes.heroTempFont(50, 50, 50, 1) >= 12, "tiny box keeps a floor")
        return true
    end,
    ["counts daily rows from the box they actually occupy"] = function()
        -- The wide arrangement puts the daily list beside the hero, so its
        -- row count comes from its own box, not the hero-shortened remainder.
        local rows = codes.dailyRowCount(300, 34.3, 1.2, 7)
        assert(rows >= 4, "a 300-unit tall list fits several rows")
        assert(codes.dailyRowCount(10, 34.3, 1.2, 7) == 0,
            "a sliver fits no row")
        assert(codes.dailyRowCount(300, 34.3, 1.2, 3) == 3,
            "the available-day count caps the rows")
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
