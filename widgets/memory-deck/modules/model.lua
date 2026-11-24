-- memory-deck/modules/model.lua - pure content model for the memory deck.
-- No host API: tests and lint can load this module directly. Everything is
-- plain JSON-like Lua so the caller persists it through storage strings.

local json = module.require("modules/json.lua")

local model = {}

model.MODES = { "memorize", "daily", "note", "todo" }
model.MAX_CARDS = 40
model.MAX_TODOS = 100
model.MAX_HISTORY = 120
model.MAX_FRONT_BYTES = 240
model.MAX_BACK_BYTES = 600
model.MAX_QUOTE_BYTES = 320

local FULLWIDTH_COLON = utf8.char(0xFF1A)

function model.trim(value)
    if type(value) ~= "string" then return "" end
    return (value:gsub("^%s+", ""):gsub("%s+$", ""))
end

function model.clampInt(value, minimum, maximum, fallback)
    local number = tonumber(value)
    if not number or number ~= number then return fallback end
    number = math.floor(number)
    return math.max(minimum, math.min(maximum, number))
end

function model.isMode(value)
    for _, mode in ipairs(model.MODES) do
        if mode == value then return true end
    end
    return false
end

function model.text(value, limit)
    if type(value) ~= "string" then return "" end
    local cleaned = value:gsub("[\r\n]+", " "):gsub("%s+", " ")
    cleaned = model.trim(cleaned)
    if #cleaned <= limit then return cleaned end
    local cut = limit
    -- Never split a UTF-8 sequence: back off continuation bytes.
    while cut > 0 do
        local byte = cleaned:byte(cut + 1)
        if not byte or byte < 0x80 or byte >= 0xC0 then break end
        cut = cut - 1
    end
    return model.trim(cleaned:sub(1, cut))
end

--- Decode a persisted collection. Accepts either a bare array or the
--- `{"items":[...]}` wrapper shape some earlier previews used.
function model.decodeList(raw, field)
    if type(raw) ~= "string" or raw == "" then return {} end
    local value = json.decode(raw)
    if type(value) ~= "table" then return {} end
    if #value == 0 and field and type(value[field]) == "table" then
        return value[field]
    end
    return value
end

function model.encodeList(value)
    return json.encode(value or {})
end

local function assignId(rawId, index, kind, seen)
    local id = type(rawId) == "string" and rawId ~= "" and rawId or
        (kind .. index)
    if seen[id] then
        local suffix = 2
        while seen[id .. "-" .. suffix] do suffix = suffix + 1 end
        id = id .. "-" .. suffix
    end
    seen[id] = true
    return id
end

--- Keep well-formed cards only, bounded by `limit` and the pack maximum.
function model.normalizeCards(value, limit)
    local cards = {}
    local maximum = math.max(1,
        math.min(limit or model.MAX_CARDS, model.MAX_CARDS))
    if type(value) ~= "table" then return cards end
    local seen = {}
    for index = 1, #value do
        local entry = value[index]
        if type(entry) == "table" then
            local front = model.text(entry.front, model.MAX_FRONT_BYTES)
            local back = model.text(entry.back, model.MAX_BACK_BYTES)
            if front ~= "" and back ~= "" then
                local state = "new"
                if entry.state == "known" or entry.state == "learning" then
                    state = entry.state
                end
                cards[#cards + 1] = {
                    id = assignId(entry.id, #cards + 1, "c", seen),
                    front = front,
                    back = back,
                    state = state,
                    reviews = math.max(0,
                        model.clampInt(entry.reviews, 0, 9999, 0)),
                }
            end
        end
        if #cards >= maximum then break end
    end
    return cards
end

--- Longest run of non-space characters. A word that cannot wrap must fit the
--- card width on its own, otherwise the host trims it with an ellipsis.
function model.longestToken(value)
    local longest = ""
    for token in tostring(value or ""):gmatch("%S+") do
        if #token > #longest then longest = token end
    end
    return longest
end

--- 1-based index of the first card that is not mastered, or nil.
function model.firstOpenIndex(cards)
    for index = 1, #cards do
        if cards[index].state ~= "known" then return index end
    end
    return nil
end

function model.progress(cards)
    local known = 0
    for index = 1, #cards do
        if cards[index].state == "known" then known = known + 1 end
    end
    return known, #cards
end

--- Apply one review. Returns a new array; "again" moves the card to the end.
function model.review(cards, index, remembered)
    local result = {}
    local target = cards[index]
    if not target then return result, nil end
    for position = 1, #cards do
        local card = cards[position]
        result[position] = {
            id = card.id,
            front = card.front,
            back = card.back,
            state = card.state,
            reviews = card.reviews or 0,
        }
    end
    local reviewed = result[index]
    reviewed.reviews = reviewed.reviews + 1
    reviewed.state = remembered and "known" or "learning"
    if not remembered then
        table.remove(result, index)
        result[#result + 1] = reviewed
    end
    return result, reviewed
end

function model.normalizeTodos(value, limit)
    local todos = {}
    local maximum = math.min(limit or model.MAX_TODOS, model.MAX_TODOS)
    if type(value) ~= "table" then return todos end
    local seen = {}
    for index = 1, #value do
        local entry = value[index]
        if type(entry) == "table" then
            local text = model.text(entry.text, 240)
            if text ~= "" then
                todos[#todos + 1] = {
                    id = assignId(entry.id, #todos + 1, "t", seen),
                    text = text,
                    done = entry.done == true,
                }
            end
        end
        if #todos >= maximum then break end
    end
    return todos
end

function model.todoCounts(todos)
    local completed = 0
    for index = 1, #todos do
        if todos[index].done then completed = completed + 1 end
    end
    return completed, #todos
end

function model.addTodo(todos, text, nextId)
    local clean = model.trim(text)
    if clean == "" or #todos >= model.MAX_TODOS then return todos, nextId end
    local id = tostring(nextId)
    local result = {}
    for index = 1, #todos do result[index] = todos[index] end
    result[#result + 1] = { id = id, text = clean, done = false }
    return result, nextId + 1
end

function model.toggleTodo(todos, id)
    local result = {}
    for index = 1, #todos do
        local todo = todos[index]
        local done = todo.done
        if todo.id == id then done = not done end
        result[index] = { id = todo.id, text = todo.text, done = done }
    end
    return result
end

function model.removeTodo(todos, id)
    local result = {}
    for index = 1, #todos do
        if todos[index].id ~= id then result[#result + 1] = todos[index] end
    end
    return result
end

function model.clearCompletedTodos(todos)
    local result = {}
    for index = 1, #todos do
        if not todos[index].done then result[#result + 1] = todos[index] end
    end
    return result
end

function model.normalizeHistory(value, limit)
    local history = {}
    local maximum = math.min(limit or model.MAX_HISTORY, model.MAX_HISTORY)
    if type(value) ~= "table" then return history end
    for index = 1, #value do
        local entry = value[index]
        if type(entry) == "table" and type(entry.at) == "number" then
            history[#history + 1] = entry
        end
        if #history >= maximum then break end
    end
    return history
end

--- Newest last. Older entries beyond `limit` are dropped.
function model.appendHistory(history, entry, limit)
    local maximum = limit or model.MAX_HISTORY
    local result = {}
    local start = math.max(1, #history - maximum + 2)
    for index = start, #history do
        result[#result + 1] = history[index]
    end
    result[#result + 1] = entry
    return result
end

--- Parse `front | back` / `front: back` / `front - back` lines as a
--- last-resort fallback for replies that contain prose instead of JSON.
local CARD_SEPARATORS = { "|", FULLWIDTH_COLON, ":", " - " }

function model.parseCardLines(value, limit)
    local cards = {}
    local maximum = limit or model.MAX_CARDS
    for rawLine in tostring(value or ""):gmatch("[^\n]+") do
        local line = model.trim(rawLine)
        -- Drop a leading bullet or ordinal: "- ", "* ", "1. ", "2) ".
        line = line:gsub("^[%-%*]%s+", ""):gsub("^%d+[%.%)]%s+", "")
        for _, separator in ipairs(CARD_SEPARATORS) do
            local position = line:find(separator, 1, true)
            if position and position > 1 then
                local front = model.text(line:sub(1, position - 1),
                    model.MAX_FRONT_BYTES)
                local back = model.text(line:sub(position + #separator),
                    model.MAX_BACK_BYTES)
                if front ~= "" and back ~= "" then
                    cards[#cards + 1] = { front = front, back = back }
                end
                break
            end
        end
        if #cards >= maximum then break end
    end
    return cards
end

return model
