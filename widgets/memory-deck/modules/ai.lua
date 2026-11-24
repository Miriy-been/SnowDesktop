-- memory-deck/modules/ai.lua - pure prompt/response helpers for OpenAI-style
-- chat completion endpoints (DeepSeek, Zhipu GLM, OpenAI, compatible relays).
-- Network I/O stays in main.lua; this module only builds requests and turns a
-- reply body into bounded deck content so it can be unit tested.

local json = module.require("modules/json.lua")
local model = module.require("modules/model.lua")

local ai = {}

ai.providers = {
    {
        id = "deepseek",
        label = "DeepSeek",
        endpoint = "https://api.deepseek.com/chat/completions",
        model = "deepseek-chat",
        billing = "Bearer",
    },
    {
        id = "glm",
        label = "Zhipu GLM",
        endpoint = "https://open.bigmodel.cn/api/paas/v4/chat/completions",
        model = "glm-4-flash",
        billing = "Bearer",
    },
    {
        id = "openai",
        label = "OpenAI",
        endpoint = "https://api.openai.com/v1/chat/completions",
        model = "gpt-4o-mini",
        billing = "Bearer",
    },
    {
        id = "custom",
        label = "Custom (OpenAI-compatible)",
        endpoint = "",
        model = "",
        billing = "Bearer",
    },
}

function ai.provider(id)
    for _, provider in ipairs(ai.providers) do
        if provider.id == id then return provider end
    end
    return ai.providers[1]
end

ai.GENERATED = { "memorize", "daily" }

--- Modes that render AI output. Note/todo are always hand-written.
function ai.supportsMode(mode)
    for _, value in ipairs(ai.GENERATED) do
        if value == mode then return true end
    end
    return false
end

local OUTPUT_FORMAT = [[
Reply with a single JSON object and nothing else (no prose, no markdown fence):
{"intro":"short one-line deck title","cards":[{"front":"...","back":"..."}]}]]

local function deckPrompt(target, topic, count, language)
    local subject = model.trim(topic)
    if subject == "" then
        subject = target == "memorize" and
            "a mixed set of English vocabulary words" or
            "gentle daily encouragement"
    end
    if target == "memorize" then
        return string.format(
            "You build a flashcard deck for memorization.\n" ..
            "Topic: %s\nLanguage of the deck: %s\n" ..
            "Produce exactly %d cards. `front` is the prompt the learner " ..
            "sees first (keep it under 60 characters). `back` is the answer " ..
            "with at most one short example (keep it under 120 characters). " ..
            "Never repeat a card.\n%s",
            subject, language, count, OUTPUT_FORMAT)
    end
    return string.format(
        "You write a small set of warm, sincere daily messages.\n" ..
        "Topic: %s\nLanguage: %s\n" ..
        "Produce exactly %d independent messages. `front` is a short " ..
        "poetic label (under 20 characters). `back` is the message itself " ..
        "(under 120 characters). No clichés, no emoji spam.\n%s",
        subject, language, count, OUTPUT_FORMAT)
end

--- Build a chat message list for the requested deck.
function ai.buildMessages(kind, topic, count, language)
    local target = ai.supportsMode(kind) and kind or "memorize"
    local count = model.clampInt(count, 1, 20, 6)
    local messages = {
        { role = "system", content =
            "You are a precise content generator for a desktop memory " ..
            "widget. You always answer with valid JSON." },
        { role = "user", content =
            deckPrompt(target, topic, count, language or "the user's language") },
    }
    return messages
end

--- Request body as a JSON string. `modelName` falls back to the provider.
function ai.buildBody(kind, options)
    local provider = ai.provider(options.provider)
    local modelName = model.trim(options.model or "")
    if modelName == "" then modelName = provider.model end
    return json.encode({
        model = modelName,
        messages = ai.buildMessages(kind, options.topic,
            options.count, options.language),
        temperature = kind == "daily" and 1.0 or 0.7,
        max_tokens = 1200,
        stream = false,
    })
end

--- Strip ```json fences and isolate the first balanced JSON object.
function ai.extractObject(text)
    if type(text) ~= "string" then return nil end
    local body = text:match("```[%w]*%s*(.-)%s*```") or text
    local start = body:find("{", 1, true)
    if not start then return nil end
    local depth = 0
    local inString = false
    local escaped = false
    for index = start, #body do
        local char = body:sub(index, index)
        if inString then
            if escaped then
                escaped = false
            elseif char == "\\" then
                escaped = true
            elseif char == '"' then
                inString = false
            end
        elseif char == '"' then
            inString = true
        elseif char == "{" then
            depth = depth + 1
        elseif char == "}" then
            depth = depth - 1
            if depth == 0 then
                local value = json.decode(body:sub(start, index))
                if type(value) == "table" then return value end
                return nil
            end
        end
    end
    return nil
end

--- Read `choices[1].message.content` from an OpenAI-style body.
function ai.extractContent(body)
    local payload = json.decode(body)
    if type(payload) ~= "table" then return nil, "invalidJson" end
    local choices = payload.choices
    if type(choices) == "table" and type(choices[1]) == "table" then
        local message = choices[1].message
        if type(message) == "table" and type(message.content) == "string" then
            return message.content
        end
        if type(choices[1].text) == "string" then
            return choices[1].text
        end
    end
    if type(payload.error) == "table" and
        type(payload.error.message) == "string" then
        return nil, model.text(payload.error.message, 160)
    end
    return nil, "noContent"
end

--- Turn a model reply into a normalized card list (front/back only).
function ai.parseCards(content, limit)
    local maximum = model.clampInt(limit, 1, model.MAX_CARDS, 6)
    local cards = {}
    local payload = ai.extractObject(content)
    if type(payload) == "table" and type(payload.cards) == "table" then
        for _, entry in ipairs(payload.cards) do
            if type(entry) == "table" then
                local front = model.text(entry.front or entry.term or
                    entry.question or entry.word, model.MAX_FRONT_BYTES)
                local back = model.text(entry.back or entry.definition or
                    entry.answer or entry.explanation, model.MAX_BACK_BYTES)
                if front ~= "" and back ~= "" then
                    cards[#cards + 1] = { front = front, back = back }
                end
            end
            if #cards >= maximum then break end
        end
    end
    if #cards == 0 then
        cards = model.parseCardLines(content, maximum)
    end
    return cards
end

--- Read the optional deck title out of the model reply.
function ai.parseIntro(content)
    local payload = ai.extractObject(content)
    if type(payload) == "table" and type(payload.intro) == "string" then
        return model.text(payload.intro, 60)
    end
    return ""
end

return ai
