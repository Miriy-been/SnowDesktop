local json = module.require("modules/json.lua")
local content = module.require("modules/model.lua")

-- Non-ASCII definitions are built with utf8.char to keep this file ASCII.
local BACK_A = utf8.char(0x610F, 0x5916, 0x53D1, 0x73B0)
local BACK_B = utf8.char(0x52A1, 0x5B9E)
local SAMPLE = '{"cards":[' ..
    '{"front":"serendipity","back":"' .. BACK_A .. '"},' ..
    '{"front":"pragmatic","back":"' .. BACK_B .. '"}]}'

return {
    ["decoding the stored card document yields both cards"] = function()
        local decoded = json.decode(SAMPLE)
        assert(type(decoded) == "table", "sample must decode")
        local cards = content.normalizeCards(decoded.cards)
        assert(#cards == 2, "expected two cards, got " .. #cards)
        assert(cards[1].front == "serendipity")
        assert(cards[1].state == "new")
        assert(cards[2].back == BACK_B, "non-ASCII back must survive")
    end,

    ["encode and decode round-trips a deck"] = function()
        local original = {
            { id = "c1", front = "a", back = "b", state = "known",
                reviews = 2 },
            { id = "c2", front = "c", back = "d", state = "new", reviews = 0 },
        }
        local restored = content.normalizeCards(
            json.decode(json.encode(original)))
        assert(#restored == 2)
        assert(restored[1].id == "c1" and restored[1].state == "known")
        assert(restored[2].reviews == 0)
    end,

    ["mixed key shapes encode as an object without the array keys"] =
        function()
            local mixed = { [1] = "a", [3] = "b", name = "x" }
            assert(json.encode(mixed) == '{"name":"x"}',
                "only string keys may survive a mixed table")
        end,
}
