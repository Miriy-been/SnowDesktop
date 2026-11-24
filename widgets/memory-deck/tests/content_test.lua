local content = module.require("modules/model.lua")

-- Two CJK characters are six UTF-8 bytes; a five-byte limit must keep one.
local TWO_CHARS = utf8.char(0x4E2D, 0x6587)
local ONE_CHAR = utf8.char(0x4E2D)

return {
    ["history keeps the newest entries and drops the oldest"] = function()
        local history = {}
        for index = 1, 10 do
            history = content.appendHistory(history,
                { at = index, title = "t" .. index }, 5)
        end
        assert(#history == 5, "history must be capped at the limit")
        assert(history[#history].at == 10, "newest entry must be last")
        assert(history[1].at == 6, "oldest entries must be dropped first")
    end,

    ["history entries without a timestamp are rejected"] = function()
        local history = content.normalizeHistory({
            { at = 1, title = "ok" },
            { title = "no timestamp" },
            "junk",
            { at = 2, title = "ok too" },
        })
        assert(#history == 2)
    end,

    ["mode names are validated"] = function()
        assert(content.isMode("memorize"))
        assert(content.isMode("daily"))
        assert(content.isMode("note"))
        assert(content.isMode("todo"))
        assert(not content.isMode("cards"))
        assert(not content.isMode(nil))
    end,

    ["text normalization collapses whitespace and bounds bytes"] = function()
        assert(content.text("  a   b  ", 20) == "a b")
        assert(content.text("line1\nline2", 40) == "line1 line2")
        assert(content.text("abc", 2) == "ab")
        assert(content.text(nil, 5) == "")
    end,

    ["byte clipping never splits a multi-byte character"] = function()
        local value = content.text(TWO_CHARS, 5)
        assert(value == ONE_CHAR,
            "clipped text must end on a UTF-8 boundary")
    end,

    ["clampInt accepts strings and rejects garbage"] = function()
        assert(content.clampInt("7", 1, 10, 3) == 7)
        assert(content.clampInt(99, 1, 10, 3) == 10)
        assert(content.clampInt(-4, 1, 10, 3) == 1)
        assert(content.clampInt("abc", 1, 10, 3) == 3)
        assert(content.clampInt(nil, 1, 10, 3) == 3)
    end,

    ["decodeList survives corrupt persisted JSON"] = function()
        assert(#content.decodeList("not json") == 0)
        assert(#content.decodeList("") == 0)
        assert(#content.decodeList(nil) == 0)
        local ok = content.decodeList('[{"a":1}]')
        assert(type(ok) == "table" and #ok == 1)
    end,

    ["card line fallback understands common separators"] = function()
        local cards = content.parseCardLines(
            "- alpha | first\n" ..
            "* beta : second\n" ..
            "1. gamma - third\n" ..
            "no separator here")
        assert(#cards == 3, "expected three fallback cards, got " .. #cards)
        assert(cards[1].front == "alpha" and cards[1].back == "first")
        assert(cards[2].front == "beta" and cards[2].back == "second")
        assert(cards[3].front == "gamma" and cards[3].back == "third")
    end,
}
