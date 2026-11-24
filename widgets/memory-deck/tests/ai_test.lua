local ai = module.require("modules/ai.lua")

-- Non-English answers are built from code points so this file stays ASCII.
local BOARDING = utf8.char(0x767B, 0x673A, 0x724C)
local LAYOVER = utf8.char(0x4E2D, 0x9014, 0x8F6C, 0x673A, 0x505C, 0x7559)

local REPLY = [[
```json
{"intro":"Travel English","cards":[
  {"front":"boarding pass","back":"]] .. BOARDING .. [["},
  {"front":"layover","back":"]] .. LAYOVER .. [["}
]}
```
]]

return {
    ["provider presets expose an endpoint and model"] = function()
        for _, id in ipairs({ "deepseek", "glm", "openai", "custom" }) do
            local provider = ai.provider(id)
            assert(provider.id == id, "provider lookup must be stable")
            assert(type(provider.model) == "string")
        end
        assert(ai.provider("missing").id == "deepseek",
            "unknown providers fall back to the first preset")
    end,

    ["only generated modes talk to the model"] = function()
        assert(ai.supportsMode("memorize"))
        assert(ai.supportsMode("daily"))
        assert(not ai.supportsMode("note"))
        assert(not ai.supportsMode("todo"))
    end,

    ["request body carries the model and the requested count"] = function()
        local body = ai.buildBody("memorize", {
            provider = "deepseek",
            topic = "travel",
            count = 8,
            language = "en-US",
        })
        assert(body:find('"model":"deepseek-chat"', 1, true),
            "default model must follow the provider preset")
        assert(body:find("travel", 1, true), "topic must reach the prompt")
        assert(body:find("exactly 8 cards", 1, true),
            "card count must reach the prompt")
        assert(not body:find("streamed", 1, true))
    end,

    ["a custom model name overrides the preset"] = function()
        local body = ai.buildBody("daily", {
            provider = "glm",
            model = "glm-4-plus",
            count = 3,
            language = "zh-CN",
        })
        assert(body:find('"model":"glm-4-plus"', 1, true))
    end,

    ["fenced JSON replies are parsed into cards"] = function()
        local cards = ai.parseCards(REPLY, 6)
        assert(#cards == 2, "expected two parsed cards, got " .. #cards)
        assert(cards[1].front == "boarding pass")
        assert(cards[2].back == LAYOVER)
        assert(ai.parseIntro(REPLY) == "Travel English")
    end,

    ["the reply body yields the assistant message"] = function()
        local body = '{"choices":[{"message":{"role":"assistant",' ..
            '"content":"hello"}}]}'
        local message = ai.extractContent(body)
        assert(message == "hello")
        local _, error = ai.extractContent(
            '{"error":{"message":"bad key"}}')
        assert(error == "bad key", "provider errors must surface")
        assert(ai.extractContent("not json") == nil)
    end,

    ["plain text replies fall back to line parsing"] = function()
        local content = "1. ephemeral | " ..
            utf8.char(0x77ED, 0x6682, 0x7684) .. "\n" ..
            "2. to wind down | " ..
            utf8.char(0x653E, 0x677E, 0x4E0B, 0x6765)
        local cards = ai.parseCards(content, 5)
        assert(#cards == 2, "expected two fallback cards, got " .. #cards)
        assert(cards[1].front == "ephemeral")
        assert(cards[2].front == "to wind down")
    end,

    ["parsed cards obey the requested limit"] = function()
        local many = {}
        for index = 1, 30 do
            many[index] = '{"front":"f' .. index .. '","back":"b' ..
                index .. '"}'
        end
        local cards = ai.parseCards(
            '{"cards":[' .. table.concat(many, ",") .. "]}", 4)
        assert(#cards == 4, "limit must cap the parsed deck")
    end,

    ["cards missing a side are skipped"] = function()
        local cards = ai.parseCards(
            '{"cards":[{"front":"only front"},' ..
            '{"front":"a","back":"b"}]}', 6)
        assert(#cards == 1 and cards[1].front == "a")
    end,
}
