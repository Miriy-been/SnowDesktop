-- memory-deck/main.lua - API v2 multi-mode memory deck
-- One widget, four jobs: AI flash cards, a daily message, a sticky note and a
-- to-do list. Every mode persists through storage; generated content keeps a
-- history and refreshes on a user-selected schedule.
local descriptor
local json = module.require("modules/json.lua")
local content = module.require("modules/model.lua")
local ai = module.require("modules/ai.lua")
local recurrence = module.require("modules/recurrence.lua")

local REFRESH_SCHEDULE = "deck-refresh"
local DECK_NEXT_KEY = "deck.nextAt"
local DAILY_NEXT_KEY = "daily.nextAt"
local MAX_DECK_HISTORY = 20

local settings = {
    groups = {
        {
            id = "ai",
            label = l10n.tr("lua_widget.memory_deck.settings_group_ai"),
            collapsible = true,
            defaultExpanded = true,
        },
        {
            id = "content",
            label = l10n.tr("lua_widget.memory_deck.settings_group_content"),
            collapsible = true,
            defaultExpanded = true,
        },
        {
            id = "refresh",
            label = l10n.tr("lua_widget.memory_deck.settings_group_refresh"),
            collapsible = true,
            defaultExpanded = true,
        },
        {
            id = "display",
            label = l10n.tr("lua_widget.memory_deck.settings_group_display"),
            collapsible = true,
            defaultExpanded = false,
        },
    },
    fields = {
        {
            key = "provider",
            label = l10n.tr("lua_widget.memory_deck.settings_provider"),
            description = l10n.tr(
                "lua_widget.memory_deck.settings_provider_desc"),
            type = "select",
            default = "deepseek",
            options = { "deepseek", "glm", "openai", "custom" },
            optionLabels = {
                l10n.tr("lua_widget.memory_deck.provider_deepseek"),
                l10n.tr("lua_widget.memory_deck.provider_glm"),
                l10n.tr("lua_widget.memory_deck.provider_openai"),
                l10n.tr("lua_widget.memory_deck.provider_custom"),
            },
            group = "ai",
        },
        {
            key = "endpoint",
            label = l10n.tr("lua_widget.memory_deck.settings_endpoint"),
            description = l10n.tr(
                "lua_widget.memory_deck.settings_endpoint_desc"),
            type = "url",
            default = "",
            group = "ai",
        },
        {
            key = "modelName",
            label = l10n.tr("lua_widget.memory_deck.settings_model"),
            description = l10n.tr(
                "lua_widget.memory_deck.settings_model_desc"),
            type = "text",
            default = "",
            group = "ai",
        },
        {
            key = "apiKey",
            label = l10n.tr("lua_widget.memory_deck.settings_api_key"),
            description = l10n.tr(
                "lua_widget.memory_deck.settings_api_key_desc"),
            type = "password",
            group = "ai",
        },
        {
            key = "topic",
            label = l10n.tr("lua_widget.memory_deck.settings_topic"),
            description = l10n.tr(
                "lua_widget.memory_deck.settings_topic_desc"),
            type = "text",
            default = "",
            group = "content",
        },
        {
            key = "cardCount",
            label = l10n.tr("lua_widget.memory_deck.settings_count"),
            type = "int",
            default = 6,
            min = 3,
            max = 12,
            group = "content",
        },
        {
            key = "genLanguage",
            label = l10n.tr("lua_widget.memory_deck.settings_language"),
            type = "select",
            default = "auto",
            options = { "auto", "en-US", "zh-CN", "zh-TW", "ja-JP",
                "ko-KR", "de-DE", "fr-FR", "es-ES", "pt-BR" },
            optionLabels = {
                l10n.tr("lua_widget.memory_deck.settings_language_auto"),
                -- Language names use each language's own standard spelling
                -- rather than being translated by the interface language.
                "English", -- l10n-allow: 语言名称按该语言自身写法显示
                "简体中文", "繁體中文", "日本語", "한국어", -- l10n-allow: 同上
                "Deutsch", "Français", "Español", "Português",
            },
            group = "content",
        },
        {
            key = "refreshMode",
            label = l10n.tr("lua_widget.memory_deck.settings_refresh_mode"),
            type = "select",
            default = "daily",
            options = { "manual", "daily", "interval" },
            optionLabels = {
                l10n.tr("lua_widget.memory_deck.settings_mode_manual"),
                l10n.tr("lua_widget.memory_deck.settings_mode_daily"),
                l10n.tr("lua_widget.memory_deck.settings_mode_interval"),
            },
            group = "refresh",
        },
        {
            key = "refreshTime",
            label = l10n.tr("lua_widget.memory_deck.settings_refresh_time"),
            type = "time",
            default = "06:00",
            group = "refresh",
        },
        {
            key = "refreshHours",
            label = l10n.tr("lua_widget.memory_deck.settings_refresh_hours"),
            type = "int",
            default = 12,
            min = 1,
            max = 168,
            group = "refresh",
        },
        {
            key = "fontScale",
            label = l10n.tr("lua_widget.memory_deck.settings_font_scale"),
            type = "int",
            default = 100,
            min = 80,
            max = 150,
            group = "display",
        },
    },
}

---------------------------------------------------------------------
-- Configuration and persistence helpers
---------------------------------------------------------------------

local function trim(value)
    return content.trim(value)
end

local function config()
    local providerId = storage.get("provider") or "deepseek"
    local provider = ai.provider(providerId)
    local endpoint = trim(storage.get("endpoint") or "")
    if endpoint == "" then endpoint = provider.endpoint end
    local refreshMode = storage.get("refreshMode") or "daily"
    if refreshMode ~= "manual" and refreshMode ~= "daily" and
        refreshMode ~= "interval" then
        refreshMode = "daily"
    end
    local hour, minute = recurrence.parseClock(
        storage.get("refreshTime"), 6, 0)
    return {
        providerId = providerId,
        provider = provider,
        endpoint = endpoint,
        modelName = trim(storage.get("modelName") or ""),
        apiKey = storage.get("apiKey"),
        topic = trim(storage.get("topic") or ""),
        count = content.clampInt(storage.get("cardCount"), 3, 12, 6),
        language = storage.get("genLanguage") or "auto",
        refreshMode = refreshMode,
        refreshHour = hour,
        refreshMinute = minute,
        refreshHours = content.clampInt(storage.get("refreshHours"),
            1, 168, 12),
        fontScale = content.clampInt(storage.get("fontScale"),
            80, 150, 100) / 100,
    }
end

--- A generation can run once an endpoint exists. The key is optional so that
--- local OpenAI-compatible relays without authentication still work.
local function aiReady(cfg)
    return cfg.endpoint ~= ""
end

local function mode()
    local value = storage.get("mode")
    if content.isMode(value) then return value end
    return "memorize"
end

local function loadCards()
    return content.normalizeCards(
        content.decodeList(storage.get("cards"), "cards"))
end

local function saveCards(cards)
    storage.set("cards", content.encodeList(cards))
end

local function loadHistory(key)
    return content.normalizeHistory(
        content.decodeList(storage.get(key), "history"), MAX_DECK_HISTORY)
end

local function loadDailyHistory()
    return content.normalizeHistory(content.decodeList(
        storage.get("daily.history")), content.MAX_HISTORY)
end

local function loadTodos()
    return content.normalizeTodos(
        content.decodeList(storage.get("todos"), "todos"))
end

local function saveTodos(todos)
    storage.set("todos", content.encodeList(todos))
end

local function dailyMessage()
    local raw = content.decodeList(storage.get("daily.message"))
    local entry = raw[1]
    if type(entry) == "table" and type(entry.back) == "string" then
        return {
            front = content.text(entry.front, 60),
            back = content.text(entry.back, content.MAX_QUOTE_BYTES),
            at = tonumber(entry.at) or 0,
        }
    end
    return nil
end

local function nowMs()
    return math.floor(time.now())
end

local function generationLanguage(cfg)
    if cfg.language == "auto" or cfg.language == "" then
        return l10n.language()
    end
    return cfg.language
end

---------------------------------------------------------------------
-- Refresh scheduling
---------------------------------------------------------------------

local function computeNextAt(cfg, from)
    if cfg.refreshMode == "manual" then return nil end
    if cfg.refreshMode == "interval" then
        return from + cfg.refreshHours * 3600000
    end
    local parts = time.parts(from)
    return time.add(from, {
        minutes = recurrence.minutesUntil(cfg.refreshHour,
            cfg.refreshMinute, parts.hour, parts.min),
    })
end

local function scheduleKeyFor(kind)
    return kind == "daily" and DAILY_NEXT_KEY or DECK_NEXT_KEY
end

local function storeNextRefresh(kind, cfg, from)
    local nextAt = computeNextAt(cfg, from or nowMs())
    if nextAt then
        storage.set(scheduleKeyFor(kind), tostring(nextAt))
    else
        storage.remove(scheduleKeyFor(kind))
    end
    return nextAt
end

--- A stored deadline at or before `now`; the widget owes a refresh.
local function pendingDeadline(kind, now)
    local nextAt = tonumber(storage.get(scheduleKeyFor(kind)))
    if nextAt and nextAt <= (now or nowMs()) then return nextAt end
    return nil
end

--- Arm the single instance timer for the mode that is on screen.
local function armSchedule(kind)
    schedule.cancel(REFRESH_SCHEDULE)
    -- Note and to-do never fetch content, so they must not wake the host.
    if not ai.supportsMode(kind) then return end
    local cfg = config()
    if cfg.refreshMode == "manual" then return end
    local now = nowMs()
    local nextAt = tonumber(storage.get(scheduleKeyFor(kind)))
    if not nextAt then
        nextAt = storeNextRefresh(kind, cfg, now)
    end
    if not nextAt then return end
    -- An overdue deadline fires promptly instead of waiting another period.
    if nextAt <= now then nextAt = now + 1000 end
    schedule.at(REFRESH_SCHEDULE, nextAt, { whenHidden = "throttle" })
end

---------------------------------------------------------------------
-- AI generation
---------------------------------------------------------------------

local function errorKeyFor(value)
    if value.error == "httpStatus" then
        local status = tonumber(value.status) or 0
        if status == 401 or status == 403 then return "error_auth" end
        if status == 402 or status == 429 then return "error_quota" end
        if status == 404 then return "error_endpoint" end
        return "error_network"
    end
    if value.error == "responseTooLarge" then return "error_parse" end
    return "error_network"
end

local function startGeneration(model, kind)
    local cfg = config()
    if not aiReady(cfg) then
        model.notice = "error_no_key"
        widget.invalidate()
        return
    end
    if model.requestId then return end
    if not widget.hasPermission("network.internet") then
        model.notice = "error_network"
        widget.invalidate()
        return
    end
    local body = ai.buildBody(kind, {
        provider = cfg.providerId,
        model = cfg.modelName,
        topic = cfg.topic,
        count = cfg.count,
        language = generationLanguage(cfg),
    })
    local headers = { ["Content-Type"] = "application/json" }
    if cfg.apiKey then
        headers.Authorization = { secretRef = cfg.apiKey,
            prefix = "Bearer " }
    end
    local requestId, requestError = task.start("network.request", {
        url = cfg.endpoint,
        method = "POST",
        headers = headers,
        body = body,
        timeoutMs = 20000,
        maxBytes = 512 * 1024,
    })
    if requestId then
        model.requestId = requestId
        model.requestKind = kind
        model.notice = nil
    else
        if requestError == "secretUnavailable" then
            model.notice = "error_no_key"
        elseif requestError == "invalidArguments" then
            model.notice = "error_endpoint"
        else
            model.notice = "error_network"
        end
        widget.log("warn", "network.request rejected: " ..
            tostring(requestError))
    end
    widget.invalidate()
end

--- Advance the deadline, re-arm the timer, then request new content. The
--- deadline moves before the request so a failure waits for the next window
--- instead of retrying every tick.
local function beginRefresh(model, kind)
    local cfg = config()
    if cfg.refreshMode ~= "manual" then
        storeNextRefresh(kind, cfg, nowMs())
        armSchedule(mode())
    end
    startGeneration(model, kind)
end

local function applyDeck(model, cfg, cards, intro)
    local normalized = content.normalizeCards(cards, cfg.count)
    if #normalized == 0 then
        model.notice = "error_parse"
        return false
    end
    saveCards(normalized)
    local title = intro ~= "" and intro or cfg.topic
    local now = nowMs()
    storage.set("deck.title", title)
    storage.set("deck.createdAt", tostring(now))
    local history = loadHistory("deck.history")
    history[#history + 1] = {
        at = now,
        title = title,
        count = #normalized,
    }
    while #history > MAX_DECK_HISTORY do table.remove(history, 1) end
    storage.set("deck.history", content.encodeList(history))
    storeNextRefresh("memorize", cfg, now)
    model.revealed = false
    return true
end

local function applyDaily(model, cfg, cards, intro)
    local first = cards[1]
    if not first then
        model.notice = "error_parse"
        return false
    end
    local now = nowMs()
    local message = {
        front = content.text(first.front, 60),
        back = content.text(first.back, content.MAX_QUOTE_BYTES),
        at = now,
    }
    storage.set("daily.message", content.encodeList({ message }))
    storage.set("daily.title", intro)
    local history = loadDailyHistory()
    history[#history + 1] = message
    while #history > content.MAX_HISTORY do table.remove(history, 1) end
    storage.set("daily.history", content.encodeList(history))
    storeNextRefresh("daily", cfg, now)
    return true
end

local function handleComplete(model, value)
    if not model.requestId or value.taskId ~= model.requestId then
        return false
    end
    local kind = model.requestKind or "memorize"
    model.requestId = nil
    model.requestKind = nil
    if not value.ok then
        model.notice = errorKeyFor(value)
        widget.invalidate()
        return true
    end
    local payload = value.value or {}
    local body = payload.body or ""
    local reply, parseError = ai.extractContent(body)
    if not reply then
        model.notice = parseError and parseError ~= "invalidJson" and
            parseError ~= "noContent" and "error_network" or "error_parse"
        widget.invalidate()
        return true
    end
    local cfg = config()
    local cards = ai.parseCards(reply, cfg.count)
    local intro = ai.parseIntro(reply)
    local ok
    if kind == "daily" then
        ok = applyDaily(model, cfg, cards, intro)
    else
        ok = applyDeck(model, cfg, cards, intro)
    end
    if ok then
        model.notice = nil
        armSchedule(mode())
    end
    widget.invalidate()
    return true
end

---------------------------------------------------------------------
-- Drawing helpers
---------------------------------------------------------------------

local function metrics()
    local row = ui.metrics().layoutRowHeight
    local scale = row / 28
    return {
        row = row,
        scale = scale,
        xs = 4 * scale,
        sm = 8 * scale,
        md = 12 * scale,
        lg = 16 * scale,
        caption = 10 * scale,
        small = 11 * scale,
        body = 12 * scale,
        title = 14 * scale,
        stroke = math.max(1, scale),
        radius = 10 * scale,
    }
end

local function palette()
    local theme = widget.theme()
    local darkForeground = theme and theme.contentTheme == 1
    if darkForeground then
        return {
            primary = 0x111827,
            secondary = 0x374151,
            muted = 0x6B7280,
            faint = 0x9CA3AF,
            surface = 0x000000,
            onAccent = 0xFFFFFF,
            accent = 0x1D4ED8,
            danger = 0x9F1239,
            memorise = 0xB45309,
            daily = 0x9D174D,
            note = 0x1D4ED8,
            todo = 0x166534,
        }
    end
    return {
        primary = 0xF8FAFC,
        secondary = 0xD7DEE8,
        muted = 0x9AA6B5,
        faint = 0x76828F,
        surface = 0xFFFFFF,
        onAccent = 0x101820,
        accent = 0x9CC7FF,
        danger = 0xFFB4B4,
        memorise = 0xF2C86B,
        daily = 0xF7A3B3,
        note = 0x9CC7FF,
        todo = 0x8FE0B0,
    }
end

local function modeAccent(modeName, colors)
    if modeName == "daily" then return colors.daily end
    if modeName == "note" then return colors.note end
    if modeName == "todo" then return colors.todo end
    return colors.memorise
end

local MODE_LABELS = {
    memorize = l10n.tr("lua_widget.memory_deck.mode_memorize"),
    daily = l10n.tr("lua_widget.memory_deck.mode_daily"),
    note = l10n.tr("lua_widget.memory_deck.mode_note"),
    todo = l10n.tr("lua_widget.memory_deck.mode_todo"),
}

local MODE_SHORT_LABELS = {
    memorize = l10n.tr("lua_widget.memory_deck.mode_short_memorize"),
    daily = l10n.tr("lua_widget.memory_deck.mode_short_daily"),
    note = l10n.tr("lua_widget.memory_deck.mode_short_note"),
    todo = l10n.tr("lua_widget.memory_deck.mode_short_todo"),
}

local function modeTitle(modeName)
    return MODE_LABELS[modeName] or MODE_LABELS.memorize
end

--- Short tab label for narrow spans where the full name would truncate.
local function modeShortTitle(modeName)
    return MODE_SHORT_LABELS[modeName] or modeTitle(modeName)
end

--- Localized text for a stored notice code (nil when there is no notice).
local function noticeLabel(notice)
    if notice == "error_no_key" then
        return l10n.tr("lua_widget.memory_deck.error_no_key")
    elseif notice == "error_auth" then
        return l10n.tr("lua_widget.memory_deck.error_auth")
    elseif notice == "error_quota" then
        return l10n.tr("lua_widget.memory_deck.error_quota")
    elseif notice == "error_network" then
        return l10n.tr("lua_widget.memory_deck.error_network")
    elseif notice == "error_parse" then
        return l10n.tr("lua_widget.memory_deck.error_parse")
    elseif notice == "error_endpoint" then
        return l10n.tr("lua_widget.memory_deck.error_endpoint")
    end
    return nil
end

local function drawPlus(cx, cy, size, color, alpha, thickness)
    local half = size / 2
    draw.line(cx - half, cy, cx + half, cy, thickness, color, alpha)
    draw.line(cx, cy - half, cx, cy + half, thickness, color, alpha)
end

local function drawSparkle(cx, cy, size, color, alpha, thickness)
    local half = size / 2
    draw.line(cx - half, cy, cx + half, cy, thickness, color, alpha)
    draw.line(cx, cy - half, cx, cy + half, thickness, color, alpha)
    local diagonal = size * 0.22
    draw.line(cx - diagonal, cy - diagonal, cx + diagonal, cy + diagonal,
        thickness * 0.8, color, alpha * 0.75)
    draw.line(cx - diagonal, cy + diagonal, cx + diagonal, cy - diagonal,
        thickness * 0.8, color, alpha * 0.75)
end

--- History glyph. Built from circles and lines only so the package does not
--- need the draw.advanced feature for a single icon.
local function drawClock(cx, cy, size, color, alpha, thickness)
    local radius = size / 2
    draw.circle(cx, cy, radius, color, alpha * 0.16)
    draw.circle(cx, cy, radius - thickness / 2, color, 0.0)
    for step = 0, 11 do
        local angle = step / 12 * math.pi * 2
        local inner = radius - thickness * 0.5
        local outer = radius + thickness * 0.5
        draw.line(cx + math.cos(angle) * inner,
            cy + math.sin(angle) * inner,
            cx + math.cos(angle) * outer,
            cy + math.sin(angle) * outer, thickness * 0.9, color,
            alpha * 0.85)
    end
    draw.line(cx, cy, cx, cy - radius * 0.55, thickness, color, alpha)
    draw.line(cx, cy, cx + radius * 0.42, cy + radius * 0.18,
        thickness, color, alpha)
end

local function drawCheck(cx, cy, size, color, alpha, thickness)
    draw.line(cx - size * 0.30, cy, cx - size * 0.08, cy + size * 0.24,
        thickness, color, alpha)
    draw.line(cx - size * 0.08, cy + size * 0.24, cx + size * 0.32,
        cy - size * 0.26, thickness, color, alpha)
end

local function drawChevronLeft(cx, cy, size, color, alpha, thickness)
    draw.line(cx + size * 0.22, cy - size * 0.32, cx - size * 0.20, cy,
        thickness, color, alpha)
    draw.line(cx - size * 0.20, cy, cx + size * 0.22, cy + size * 0.32,
        thickness, color, alpha)
end

local function textAt(x, y, text, size, color, maxWidth, bold, singleLine,
    maxHeight, alpha)
    draw.text(x, y, text, size, color, maxWidth, bold, singleLine,
        maxHeight, alpha)
end

local function textWidthOf(text, size, maxWidth, bold)
    return draw.measureText(text, size, maxWidth, bold).width
end

local function textHeightOf(text, size, maxWidth, bold)
    return draw.measureText(text, size, maxWidth, bold).height
end

--- Draw one rounded pill button and register its hit region.
local function pillButton(spec)
    local hovered = interaction.isHovered(spec.key)
    local pressed = interaction.isPressed(spec.key)
    local alpha = spec.primary and 0.90 or 0.06
    if spec.disabled then alpha = 0.03 end
    if hovered and not spec.disabled then
        alpha = spec.primary and 1.0 or 0.12
    end
    if pressed and not spec.disabled then
        alpha = spec.primary and 0.82 or 0.16
    end
    if spec.primary then
        draw.rect(spec.x, spec.y, spec.width, spec.height, spec.accent,
            spec.height / 2, alpha)
    else
        draw.rect(spec.x, spec.y, spec.width, spec.height, spec.text,
            spec.height / 2, alpha)
    end
    local font = spec.fontSize
    local textColor = spec.primary and spec.onAccent or spec.text
    if spec.disabled then textColor = spec.text end
    local textAlpha = spec.disabled and 0.35 or (spec.primary and 1.0 or 0.86)
    local available = math.max(1, spec.width - spec.height * 0.9)
    local natural = textWidthOf(spec.label, font, 0, true)
    if natural > available and natural > 0 then
        font = math.max(8 * (font / spec.fontSize), font * available / natural)
    end
    local textWidth = textWidthOf(spec.label, font, 0, true)
    textAt(spec.x + math.max(0, (spec.width - textWidth) / 2),
        spec.y + (spec.height - font * 1.32) / 2 + font * 0.06,
        spec.label, font, textColor, spec.width - 6, true, true, nil,
        textAlpha)
    interaction.region({
        key = spec.key,
        shape = {
            type = "roundedRect",
            x = spec.x,
            y = spec.y,
            width = spec.width,
            height = spec.height,
            radius = spec.height / 2,
        },
        cursor = "hand",
        enabled = not spec.disabled,
        events = { click = { id = spec.action, value = spec.value } },
        accessibility = { role = "button", label = spec.label },
    })
end

local function iconButton(key, cx, cy, radius, action, value, label, drawIcon)
    local hovered = interaction.isHovered(key)
    local pressed = interaction.isPressed(key)
    local alpha = hovered and 0.16 or 0.08
    if pressed then alpha = 0.22 end
    draw.circle(cx, cy, radius, 0xFFFFFF, alpha * 0.5)
    drawIcon(cx, cy)
    interaction.region({
        key = key,
        shape = { type = "circle", x = cx, y = cy, radius = radius },
        cursor = "hand",
        events = { click = { id = action, value = value } },
        accessibility = { role = "button", label = label },
    })
end

local function emptyState(x, y, width, height, colors, m, accent,
    title, hint, action)
    local titleFont = m.title * 1.05
    local titleHeight = textHeightOf(title, titleFont, width, true)
    local hintHeight = textHeightOf(hint, m.caption, width, false)
    local iconSize = math.max(m.row * 0.8, math.min(width, height) * 0.18)
    local gap = m.sm
    local buttonH = action and math.min(m.row * 0.74, m.row) or 0
    local blockH = iconSize + gap * 1.3 + titleHeight + gap * 0.7 +
        hintHeight + (action and gap + buttonH or 0)
    -- Keep the whole block inside the content box on small spans.
    if blockH > height then
        local shrink = math.max(0.55, height / blockH)
        iconSize = iconSize * shrink
        titleFont = math.max(m.caption, titleFont * shrink)
        titleHeight = textHeightOf(title, titleFont, width, true)
        hintHeight = textHeightOf(hint, m.caption * shrink, width, false)
        gap = gap * shrink
        buttonH = action and math.min(m.row * 0.7, m.row * shrink) or 0
        blockH = iconSize + gap * 1.3 + titleHeight + gap * 0.7 +
            hintHeight + (action and gap + buttonH or 0)
    end
    local top = y + math.max(0, (height - blockH) / 2)
    local cx = x + width / 2
    draw.circle(cx, top + iconSize / 2, iconSize / 2, accent, 0.14)
    drawSparkle(cx, top + iconSize / 2, iconSize * 0.44, accent, 0.95,
        m.stroke * 1.4)
    local titleY = top + iconSize + gap * 1.3
    local titleWidth = textWidthOf(title, titleFont, width, true)
    textAt(x + math.max(0, (width - titleWidth) / 2), titleY, title,
        titleFont, colors.primary, width, true, true, titleHeight + 2, 0.96)
    local hintY = titleY + titleHeight + gap * 0.7
    local hintWidth = textWidthOf(hint, m.caption, width, false)
    textAt(x + math.max(0, (width - hintWidth) / 2), hintY, hint,
        m.caption, colors.muted, width, false, false, hintHeight + 2, 0.82)
    if action then
        local buttonW = math.min(width, math.max(m.row * 3.6,
            textWidthOf(action.label, m.small, 0, true) + m.md * 2))
        pillButton({
            key = action.key,
            x = cx - buttonW / 2,
            y = hintY + hintHeight + gap,
            width = buttonW,
            height = buttonH,
            label = action.label,
            action = action.action,
            value = action.value,
            primary = true,
            accent = accent,
            onAccent = colors.onAccent,
            text = colors.primary,
            fontSize = m.small,
        })
    end
end

local function drawTabs(x, y, width, height, colors, m, activeMode)
    local gap = m.xs
    local tabW = (width - gap * 3) / 4
    local inner = math.max(m.xs, tabW - m.sm * 1.4)
    local font = math.min(m.small, height * 0.42)
    -- Full names first. On narrow spans they would shrink below the readable
    -- floor, so fall back to the short label instead of truncating mid-word.
    local labels = {}
    local fits = true
    for index = 1, 4 do
        local name = content.MODES[index]
        labels[index] = modeTitle(name)
        if textWidthOf(labels[index], font, 0, true) > inner then
            fits = false
        end
    end
    if not fits then
        for index = 1, 4 do
            labels[index] = modeShortTitle(content.MODES[index])
        end
    end
    local widest = 0
    for index = 1, 4 do
        local labelWidth = textWidthOf(labels[index], font, 0, true)
        if labelWidth > widest then widest = labelWidth end
    end
    if widest > inner and widest > 0 then
        -- 6.5 logical px is the smallest legible caption the host font
        -- renders cleanly; below that the labels would be unreadable anyway.
        font = math.max(math.min(font, 6.5), font * inner / widest)
    end
    for index = 1, 4 do
        local name = content.MODES[index]
        local tabX = x + (index - 1) * (tabW + gap)
        local key = "tab." .. name
        local hovered = interaction.isHovered(key)
        local active = name == activeMode
        local tabAccent = modeAccent(name, colors)
        if active then
            draw.rect(tabX, y, tabW, height, tabAccent, height / 2, 0.20)
            draw.strokeRect(tabX + m.stroke * 0.5, y + m.stroke * 0.5,
                tabW - m.stroke, height - m.stroke, tabAccent,
                height / 2, m.stroke, 0.38)
        elseif hovered then
            draw.rect(tabX, y, tabW, height, colors.surface, height / 2,
                0.07)
        end
        local label = labels[index]
        local labelWidth = textWidthOf(label, font, 0, active)
        textAt(tabX + math.max(0, (tabW - labelWidth) / 2),
            y + (height - font * 1.32) / 2 + font * 0.06, label, font,
            active and tabAccent or colors.muted, inner,
            active, true, nil, active and 1.0 or 0.86)
        interaction.region({
            key = key,
            shape = { type = "roundedRect", x = tabX, y = y,
                width = tabW, height = height, radius = height / 2 },
            cursor = "hand",
            events = { click = { id = "mode.set", value = name } },
            accessibility = {
                role = "tab",
                label = label,
                value = active and "selected" or nil,
            },
        })
    end
    return tabW
end

---------------------------------------------------------------------
-- Mode: flash cards
---------------------------------------------------------------------

local function drawMemorize(x, y, width, height, colors, m, accent, model)
    local cards = loadCards()
    if #cards == 0 then
        emptyState(x, y, width, height, colors, m, accent,
            l10n.tr("lua_widget.memory_deck.card_empty_title"),
            l10n.tr("lua_widget.memory_deck.card_empty_hint"),
            {
                key = "deck.generate",
                label = l10n.tr("lua_widget.memory_deck.card_action_generate"),
                action = "deck.generate",
            })
        return
    end

    local index = content.firstOpenIndex(cards)
    local allKnown = index == nil
    if allKnown then index = 1 end

    local buttonH = math.min(m.row * 0.78, height * 0.26)
    local cardH = height - buttonH - m.sm
    local cardW = width

    draw.rect(x, y, cardW, cardH, colors.surface, m.radius, 0.055)
    draw.strokeRect(x + m.stroke * 0.5, y + m.stroke * 0.5,
        cardW - m.stroke, cardH - m.stroke, accent, m.radius, m.stroke, 0.22)

    local innerPad = math.min(m.md, cardW * 0.10)
    local labelFont = math.max(m.caption * 0.9, 9 * m.scale)
    local title = storage.get("deck.title") or ""
    local known, total = content.progress(cards)
    local counter = l10n.tr("lua_widget.memory_deck.card_counter",
        tostring(math.min(index, total)), tostring(total))

    if allKnown then
        local iconSize = math.min(cardW, cardH) * 0.20
        local cx = x + cardW / 2
        local cy = y + cardH * 0.38
        draw.circle(cx, cy, iconSize / 2, accent, 0.16)
        drawCheck(cx, cy, iconSize * 0.5, accent, 1.0, m.stroke * 2)
        local allLabel = l10n.tr("lua_widget.memory_deck.card_all_known")
        local allWidth = textWidthOf(allLabel, m.title, cardW - innerPad * 2, true)
        textAt(x + (cardW - allWidth) / 2, cy + iconSize * 0.62, allLabel,
            m.title, colors.primary, cardW - innerPad * 2, true, true, nil,
            0.96)
        local progressLabel = l10n.tr("lua_widget.memory_deck.card_progress",
            tostring(known), tostring(total))
        local progressWidth = textWidthOf(progressLabel, m.caption,
            cardW - innerPad * 2, false)
        textAt(x + (cardW - progressWidth) / 2,
            cy + iconSize * 0.62 + m.title * 1.5, progressLabel,
            m.caption, colors.muted, cardW - innerPad * 2, false, true, nil,
            0.8)
    else
        local card = cards[index]
        local counterWidth = textWidthOf(counter, labelFont, 0, false)
        local headWidth = cardW - innerPad * 2 - counterWidth - m.sm
        if title ~= "" and headWidth > labelFont * 3 then
            textAt(x + innerPad, y + innerPad, title, labelFont,
                colors.muted, headWidth, false, true, nil, 0.8)
        end
        textAt(x + cardW - innerPad - counterWidth, y + innerPad, counter,
            labelFont, colors.faint, counterWidth + m.xs, false, true, nil,
            0.8)

        local bodyTop = y + innerPad + labelFont * 1.8
        local bodyH = cardH - (bodyTop - y) - innerPad -
            (model.revealed and 0 or labelFont * 1.7)
        -- Fit the prompt to the card instead of one fixed ratio: a narrow
        -- column shrinks the glyphs, a tall card grows them.
        local bodyFont = math.min(cardW * 0.155, bodyH * 0.22)
        bodyFont = math.max(math.min(bodyFont, m.title * 1.8), 9 * m.scale)
        local promptWidth = cardW - innerPad * 2
        local promptHeight = textHeightOf(card.front, bodyFont,
            promptWidth, false)
        local longestWord = content.longestToken(card.front)
        local guard = 0
        while bodyFont > 9 * m.scale and guard < 14 and
            (promptHeight > bodyH or
                textWidthOf(longestWord, bodyFont, 0, true) > promptWidth) do
            bodyFont = bodyFont * 0.9
            promptHeight = textHeightOf(card.front, bodyFont,
                promptWidth, false)
            guard = guard + 1
        end

        if model.revealed then
            local answerFont = math.max(bodyFont * 0.78, 10 * m.scale)
            local frontHeight = textHeightOf(card.front,
                labelFont * 1.05, cardW - innerPad * 2, false)
            textAt(x + innerPad, bodyTop, card.front, labelFont * 1.05,
                colors.muted, cardW - innerPad * 2, false, true,
                frontHeight + 2, 0.78)
            local answerTop = bodyTop + frontHeight + m.sm
            local answerHeight = textHeightOf(card.back, answerFont,
                cardW - innerPad * 2, true)
            textAt(x + innerPad, answerTop, card.back, answerFont,
                colors.primary, cardW - innerPad * 2, true, false,
                answerHeight + 2, 0.98)
        else
            local frontHeight = textHeightOf(card.front, bodyFont,
                cardW - innerPad * 2, false)
            local frontTop = bodyTop +
                math.max(0, (bodyH - frontHeight) / 2)
            textAt(x + innerPad, frontTop, card.front, bodyFont,
                colors.primary, cardW - innerPad * 2, true, false,
                frontHeight + 2, 1.0)
            local hint = l10n.tr("lua_widget.memory_deck.card_flip_hint")
            local hintMax = cardW - innerPad * 2
            local hintFont = m.caption
            local hintWidth = textWidthOf(hint, hintFont, 0, false)
            local hintGuard = 0
            while hintWidth > hintMax and hintFont > 7 and
                hintGuard < 10 do
                hintFont = hintFont * 0.9
                hintWidth = textWidthOf(hint, hintFont, 0, false)
                hintGuard = hintGuard + 1
            end
            textAt(x + math.max(0, (cardW - hintWidth) / 2),
                y + cardH - innerPad - hintFont * 1.4, hint, hintFont,
                colors.faint, hintMax, false, true, hintFont * 1.5, 0.7)
        end
        interaction.region({
            key = "card.flip",
            shape = { type = "roundedRect", x = x, y = y, width = cardW,
                height = cardH, radius = m.radius },
            cursor = "hand",
            events = {
                click = { id = "card.flip" },
                contextMenu = { id = "deck.menu", scope = "component" },
            },
            accessibility = {
                role = "button",
                label = card.front,
                value = model.revealed and card.back or nil,
            },
        })
    end

    local actionsY = y + cardH + m.sm
    if allKnown then
        local resetW = math.min(width, m.row * 4.4)
        pillButton({
            key = "deck.reset",
            x = x + (width - resetW) / 2,
            y = actionsY,
            width = resetW,
            height = buttonH,
            label = l10n.tr("lua_widget.memory_deck.card_reset_progress"),
            action = "deck.reset",
            primary = false,
            accent = accent,
            text = colors.primary,
            onAccent = colors.onAccent,
            fontSize = m.small,
        })
        return
    end
    if model.revealed then
        local gap = m.sm
        local buttonW = (width - gap) / 2
        pillButton({
            key = "card.again",
            x = x,
            y = actionsY,
            width = buttonW,
            height = buttonH,
            label = l10n.tr("lua_widget.memory_deck.card_again"),
            action = "card.again",
            primary = false,
            accent = accent,
            text = colors.primary,
            onAccent = colors.onAccent,
            fontSize = m.small,
        })
        pillButton({
            key = "card.known",
            x = x + buttonW + gap,
            y = actionsY,
            width = buttonW,
            height = buttonH,
            label = l10n.tr("lua_widget.memory_deck.card_known"),
            action = "card.known",
            primary = true,
            accent = accent,
            text = colors.primary,
            onAccent = colors.onAccent,
            fontSize = m.small,
        })
    else
        pillButton({
            key = "card.reveal",
            x = x,
            y = actionsY,
            width = width,
            height = buttonH,
            label = l10n.tr("lua_widget.memory_deck.card_reveal"),
            action = "card.flip",
            primary = true,
            accent = accent,
            text = colors.primary,
            onAccent = colors.onAccent,
            fontSize = m.small,
        })
    end
end

---------------------------------------------------------------------
-- Mode: daily message
---------------------------------------------------------------------

local function drawDaily(x, y, width, height, colors, m, accent, model)
    local message = dailyMessage()
    if not message then
        emptyState(x, y, width, height, colors, m, accent,
            l10n.tr("lua_widget.memory_deck.daily_empty_title"),
            l10n.tr("lua_widget.memory_deck.daily_empty_hint"),
            {
                key = "daily.generate",
                label = l10n.tr("lua_widget.memory_deck.card_action_generate"),
                action = "daily.generate",
            })
        return
    end

    draw.rect(x, y, width, height, colors.surface, m.radius, 0.055)
    draw.strokeRect(x + m.stroke * 0.5, y + m.stroke * 0.5,
        width - m.stroke, height - m.stroke, accent, m.radius, m.stroke, 0.22)

    local innerPad = math.min(m.md, width * 0.10)
    local labelFont = math.max(m.caption * 0.95, 9 * m.scale)
    local label = message.front ~= "" and message.front or
        l10n.tr("lua_widget.memory_deck.daily_today")
    textAt(x + innerPad, y + innerPad, label, labelFont, accent,
        width - innerPad * 2, true, true, nil, 0.92)

    local maxWidth = width - innerPad * 2
    local stampHeight = message.at > 0 and m.caption * 1.7 or 0
    local bodyTop = y + innerPad + labelFont * 1.9
    local bodyBox = math.max(m.caption, y + height - innerPad -
        stampHeight - bodyTop)
    -- Start generous, then shrink until the message fits the card instead of
    -- spilling over the label or the timestamp.
    local bodyFont = math.min(width * 0.115, bodyBox * 0.55)
    bodyFont = math.max(math.min(bodyFont, m.title * 1.6), 9 * m.scale)
    local bodyHeight = textHeightOf(message.back, bodyFont, maxWidth, false)
    local guard = 0
    while bodyHeight > bodyBox and bodyFont > 9 * m.scale and guard < 12 do
        bodyFont = bodyFont * 0.9
        bodyHeight = textHeightOf(message.back, bodyFont, maxWidth, false)
        guard = guard + 1
    end
    local bodyY = bodyTop + math.max(0, (bodyBox - bodyHeight) / 2)
    textAt(x + innerPad, bodyY, message.back, bodyFont, colors.primary,
        maxWidth, false, false, bodyHeight + 2, 0.98)

    if message.at > 0 then
        local stamp = time.format(message.at,
            { dateStyle = "short", timeStyle = "none" })
        textAt(x + innerPad, y + height - innerPad - m.caption * 1.35,
            stamp, m.caption, colors.faint, maxWidth, false, true,
            m.caption * 1.5, 0.7)
    end
    interaction.region({
        key = "daily.surface",
        shape = { type = "roundedRect", x = x, y = y, width = width,
            height = height, radius = m.radius },
        cursor = "default",
        events = {
            contextMenu = { id = "deck.menu", scope = "component" },
        },
        accessibility = {
            role = "group",
            label = message.back,
        },
    })
end

---------------------------------------------------------------------
-- Shared history view
---------------------------------------------------------------------

--- Newest-first copy of a history list; the caller's array is untouched.
local function newestFirst(entries)
    local ordered = {}
    for index = #entries, 1, -1 do
        ordered[#ordered + 1] = entries[index]
    end
    return ordered
end

local function drawHistory(x, y, width, height, colors, m)
    local isDaily = mode() == "daily"
    local entries = newestFirst(isDaily and loadDailyHistory() or
        loadHistory("deck.history"))

    local headerH = m.row * 0.7
    local backX = x
    local hovered = interaction.isHovered("history.back")
    if hovered then
        draw.circle(backX + headerH / 2, y + headerH / 2, headerH * 0.62,
            colors.surface, 0.10)
    end
    drawChevronLeft(backX + headerH / 2, y + headerH / 2, headerH * 0.5,
        colors.secondary, 0.9, m.stroke * 1.3)
    interaction.region({
        key = "history.back",
        shape = { type = "circle", x = backX + headerH / 2,
            y = y + headerH / 2, radius = headerH * 0.62 },
        cursor = "hand",
        events = { click = { id = "history.back" } },
        accessibility = {
            role = "button",
            label = l10n.tr("lua_widget.memory_deck.daily_back"),
        },
    })
    local historyTitle = isDaily and
        l10n.tr("lua_widget.memory_deck.daily_history_title") or
        l10n.tr("lua_widget.memory_deck.card_history_title")
    textAt(backX + headerH * 1.1, y + (headerH - m.body * 1.35) / 2,
        historyTitle, m.body, colors.primary, width - headerH * 1.2,
        true, true, nil, 0.95)

    local listTop = y + headerH + m.xs
    local listHeight = math.max(m.row * 0.5, height - headerH - m.xs)
    if #entries == 0 then
        local empty = l10n.tr("lua_widget.memory_deck.daily_history_empty")
        local emptyWidth = textWidthOf(empty, m.caption, width, false)
        textAt(x + (width - emptyWidth) / 2,
            listTop + (listHeight - m.caption * 1.4) / 2, empty, m.caption,
            colors.muted, width, false, true, nil, 0.7)
        return
    end

    local rowH = math.max(m.row * 0.95, m.caption * 3.1)
    local rowGap = m.xs
    local stride = rowH + rowGap
    local viewport = {
        type = "rect", x = x, y = listTop, width = width, height = listHeight,
    }
    local scroll = interaction.scroll({
        key = isDaily and "daily.history.scroll" or "deck.history.scroll",
        shape = viewport,
        contentHeight = math.ceil(#entries * stride),
    })
    local first = math.max(1, math.floor(scroll.offset / stride) + 1)
    local last = math.min(#entries, math.ceil((scroll.offset + listHeight) / stride))
    draw.pushClip(x, listTop, width, listHeight)
    for index = first, last do
        local entry = entries[index]
        local rowY = listTop + (index - 1) * stride - scroll.offset
        draw.rect(x, rowY, width, rowH, colors.surface, m.radius * 0.6, 0.05)
        local stamp = entry.at and time.format(entry.at, {
            dateStyle = "short", timeStyle = "short",
        }) or ""
        local mainText, metaText
        if isDaily then
            mainText = tostring(entry.back or "")
            metaText = stamp
        else
            mainText = tostring(entry.title or "")
            if mainText == "" then
                mainText = l10n.tr("lua_widget.memory_deck.card_empty_title")
            end
            metaText = l10n.tr("lua_widget.memory_deck.history_entry",
                stamp, tostring(entry.count or 0))
        end
        textAt(x + m.sm, rowY + m.xs, mainText, m.caption * 1.05,
            colors.primary, width - m.sm * 2, false, true, m.caption * 1.5,
            0.92)
        textAt(x + m.sm, rowY + rowH - m.caption * 1.5, metaText,
            m.caption * 0.92, colors.faint, width - m.sm * 2, false, true,
            m.caption * 1.4, 0.72)
    end
    draw.popClip()
end

---------------------------------------------------------------------
-- Mode: sticky note
---------------------------------------------------------------------

local function drawNote(x, y, width, height, colors, m, model)
    control.textArea({
        key = "note-editor",
        storageKey = "note",
        shape = { type = "rect", x = x, y = y, width = width,
            height = height },
        placeholder = l10n.tr("lua_widget.memory_deck.note_placeholder"),
        placeholderWhenWhitespace = true,
        fontSize = math.max(9, math.min(96, m.body * 1.15 *
            config().fontScale)),
        textColor = colors.primary,
        placeholderColor = colors.muted,
        backgroundColor = colors.surface,
        borderColor = colors.surface,
        focusedBorderColor = colors.surface,
        backgroundAlpha = 0.055,
        focusedBackgroundAlpha = 0.075,
        borderAlpha = 0.0,
        focusedBorderAlpha = 0.35,
        radius = m.radius,
        padding = m.md,
        borderThickness = m.stroke,
        selectAll = false,
        liveUpdate = true,
        maxBytes = 65536,
    })
    interaction.region({
        key = "note.surface",
        shape = { type = "roundedRect", x = x, y = y, width = width,
            height = height, radius = m.radius },
        cursor = "text",
        events = {
            doubleClick = { id = "note.focus" },
            contextMenu = { id = "note.menu", scope = "component" },
        },
        accessibility = {
            role = "group",
            label = l10n.tr("lua_widget.memory_deck.mode_note"),
        },
    })
end

---------------------------------------------------------------------
-- Mode: to-do list
---------------------------------------------------------------------

local function drawTodo(x, y, width, height, colors, m, accent, model)
    local todos = loadTodos()
    local inputH = math.min(m.row, height * 0.22)
    local inputW = math.max(m.row, width - inputH - m.xs)
    control.textInput({
        key = "todo-input",
        storageKey = "todoDraft",
        shape = { type = "rect", x = x, y = y, width = inputW,
            height = inputH },
        placeholder = l10n.tr("lua_widget.memory_deck.todo_placeholder"),
        fontSize = math.max(9, math.min(96, m.body)),
        textColor = colors.primary,
        placeholderColor = colors.muted,
        backgroundColor = colors.surface,
        borderColor = colors.surface,
        focusedBorderColor = accent,
        backgroundAlpha = 0.06,
        focusedBackgroundAlpha = 0.10,
        borderAlpha = 0.10,
        focusedBorderAlpha = 0.65,
        radius = m.radius * 0.8,
        padding = m.sm,
        borderThickness = m.stroke,
        selectAll = false,
        liveUpdate = true,
        maxBytes = 512,
    })

    local addCx = x + inputW + m.xs + inputH / 2
    local addCy = y + inputH / 2
    local draft = trim(storage.get("todoDraft") or "")
    local addEnabled = draft ~= "" and #todos < content.MAX_TODOS
    local addHovered = interaction.isHovered("todo.add")
    if addHovered and addEnabled then
        draw.circle(addCx, addCy, inputH / 2, accent, 0.16)
    end
    draw.circle(addCx, addCy, inputH / 2 * 0.86, accent,
        addEnabled and 0.16 or 0.06)
    drawPlus(addCx, addCy, inputH * 0.34, accent,
        addEnabled and 1.0 or 0.32, m.stroke * 1.6)
    interaction.region({
        key = "todo.add",
        shape = { type = "circle", x = addCx, y = addCy,
            radius = inputH * 0.55 },
        cursor = "hand",
        enabled = addEnabled,
        events = { click = { id = "todo.add" } },
        accessibility = {
            role = "button",
            label = l10n.tr("lua_widget.memory_deck.todo_placeholder"),
        },
    })

    local listTop = y + inputH + m.xs
    local listHeight = math.max(m.row * 0.5, height - inputH - m.xs)
    if #todos == 0 then
        emptyState(x, listTop, width, listHeight, colors, m, accent,
            l10n.tr("lua_widget.memory_deck.todo_empty_title"),
            l10n.tr("lua_widget.memory_deck.todo_empty_hint"), nil)
        return
    end

    local rowH = math.max(m.row * 0.92, m.body * 2.0)
    local rowGap = m.xs
    local stride = rowH + rowGap
    local viewport = {
        type = "rect", x = x, y = listTop, width = width, height = listHeight,
    }
    interaction.region({
        key = "todo.surface",
        shape = viewport,
        cursor = "default",
        events = {
            contextMenu = { id = "todo.menu", scope = "component" },
        },
        accessibility = {
            role = "list",
            label = l10n.tr("lua_widget.memory_deck.mode_todo"),
        },
    })
    local scroll = interaction.scroll({
        key = "todo.scroll",
        shape = viewport,
        contentHeight = math.ceil(#todos * stride),
    })
    local first = math.max(1, math.floor(scroll.offset / stride) + 1)
    local last = math.min(#todos,
        math.ceil((scroll.offset + listHeight) / stride))
    draw.pushClip(x, listTop, width, listHeight)
    for index = first, last do
        local todo = todos[index]
        local rowY = listTop + (index - 1) * stride - scroll.offset
        local key = "todo.row." .. todo.id
        local hovered = interaction.isHovered(key)
        draw.rect(x, rowY, width, rowH, colors.surface, m.radius * 0.6,
            hovered and 0.10 or 0.055)
        local checkbox = math.min(rowH * 0.52, m.row * 0.5)
        local checkX = x + m.sm
        local checkY = rowY + (rowH - checkbox) / 2
        draw.strokeRect(checkX, checkY, checkbox, checkbox, accent,
            checkbox / 2, m.stroke * 1.4, todo.done and 0.95 or 0.55)
        if todo.done then
            drawCheck(checkX + checkbox / 2, checkY + checkbox / 2,
                checkbox * 0.56, accent, 1.0, m.stroke * 1.5)
        end
        local textX = checkX + checkbox + m.sm
        local textW = width - (textX - x) - m.sm
        local textHeight = textHeightOf(todo.text, m.body * 0.98, textW, false)
        local textY = rowY + (rowH - textHeight) / 2
        textAt(textX, textY, todo.text, m.body * 0.98,
            todo.done and colors.muted or colors.primary, textW, false,
            true, textHeight + 1, todo.done and 0.65 or 0.95)
        if todo.done then
            draw.line(textX, rowY + rowH / 2,
                textX + math.min(textW, textWidthOf(todo.text, m.body * 0.98,
                    0, false)), rowY + rowH / 2, m.stroke, colors.muted,
                0.55)
        end
        interaction.region({
            key = key,
            shape = { type = "roundedRect", x = x, y = rowY, width = width,
                height = rowH, radius = m.radius * 0.6 },
            cursor = "hand",
            events = {
                click = { id = "todo.toggle", value = todo.id },
                contextMenu = { id = "todo.menu", value = todo.id },
            },
            accessibility = {
                role = "checkbox",
                label = todo.text,
                value = todo.done and "checked" or "unchecked",
            },
        })
    end
    draw.popClip()
end

---------------------------------------------------------------------
-- Render
---------------------------------------------------------------------

local function render(context, model)
    local width = layout.contentWidth()
    local height = layout.contentHeight()
    if width <= 0 or height <= 0 then return end
    local m = metrics()
    local colors = palette()
    local activeMode = mode()
    local accent = modeAccent(activeMode, colors)

    widget.setTitle(modeTitle(activeMode))

    interaction.region({
        key = "deck.surface",
        shape = { type = "rect", x = 0, y = 0, width = width,
            height = height },
        events = {
            contextMenu = { id = "deck.menu", scope = "component" },
        },
        accessibility = {
            role = "group",
            label = l10n.tr("lua_widget.memory_deck.name"),
        },
    })

    local pad = m.md
    local headerH = math.min(math.max(m.row * 0.62, 16 * m.scale),
        height * 0.16)
    local footerH = math.min(m.caption * 2.0, height * 0.12)
    local contentWidth = width - pad * 2

    local showHistory = (activeMode == "memorize" or activeMode == "daily")
        and model.showHistory
    local cfg = config()
    local generatedMode = activeMode == "memorize" or activeMode == "daily"
    local showGenerate = not showHistory and generatedMode and aiReady(cfg)
    local showHistoryButton = not showHistory and generatedMode
    local actionCount = (showGenerate and 1 or 0) +
        (showHistoryButton and 1 or 0)

    -- The header only pays for actions when the tabs still read comfortably;
    -- narrow spans keep the tab strip full width and move the actions into
    -- the footer strip, which otherwise only holds the status line.
    local actionSize = headerH
    local actionsW = actionCount * actionSize +
        math.max(0, actionCount - 1) * m.xs
    local minTabW = m.row * 1.55
    local headerActionsFit = actionCount == 0 or
        contentWidth - actionsW - m.sm >= minTabW * 4
    local tabsW = contentWidth
    if headerActionsFit and actionCount > 0 then
        tabsW = contentWidth - actionsW - m.sm
    end

    drawTabs(pad, pad, tabsW, headerH, colors, m, activeMode)

    local function drawActionButtons(y, size, showGenerateHere,
        showHistoryHere)
        local right = pad + contentWidth
        local cx
        if showHistoryHere then
            cx = right - size / 2
            iconButton("action.history", cx, y, size * 0.46,
                "history.open", activeMode,
                l10n.tr("lua_widget.memory_deck.daily_history"),
                function(iconCx, iconCy)
                    drawClock(iconCx, iconCy, size * 0.34,
                        colors.secondary, 0.85, m.stroke * 1.3)
                end)
            right = right - size - m.xs
        end
        if showGenerateHere then
            cx = right - size / 2
            iconButton("action.generate", cx, y, size * 0.46,
                "generate.now", activeMode,
                l10n.tr("lua_widget.memory_deck.card_action_generate"),
                function(iconCx, iconCy)
                    drawSparkle(iconCx, iconCy, size * 0.34, accent,
                        0.95, m.stroke * 1.4)
                end)
        end
    end

    if headerActionsFit and actionCount > 0 then
        drawActionButtons(pad + headerH / 2, actionSize, showGenerate,
            showHistoryButton)
    end

    local footerStatusW = contentWidth
    if not headerActionsFit and actionCount > 0 then
        local footerActionSize = math.min(footerH * 1.9, headerH)
        drawActionButtons(height - pad - footerH + (footerH -
            footerActionSize) / 2, footerActionSize, showGenerate,
            showHistoryButton)
        footerStatusW = math.max(m.row,
            contentWidth - actionCount * footerActionSize - m.sm * 2)
    end

    local contentTop = pad + headerH + m.sm
    local contentBottom = height - pad - footerH - m.xs
    local contentH = math.max(m.row * 0.6, contentBottom - contentTop)

    if showHistory then
        drawHistory(pad, contentTop, contentWidth, contentH, colors, m)
    elseif activeMode == "memorize" then
        drawMemorize(pad, contentTop, contentWidth, contentH, colors, m,
            accent, model)
    elseif activeMode == "daily" then
        drawDaily(pad, contentTop, contentWidth, contentH, colors, m,
            accent, model)
    elseif activeMode == "note" then
        drawNote(pad, contentTop, contentWidth, contentH, colors, m, model)
    else
        drawTodo(pad, contentTop, contentWidth, contentH, colors, m, accent,
            model)
    end

    local status
    if model.requestId then
        status = l10n.tr("lua_widget.memory_deck.status_generating")
    elseif model.notice then
        status = noticeLabel(model.notice) or ""
    elseif activeMode == "memorize" then
        local cards = loadCards()
        local known, total = content.progress(cards)
        status = total > 0 and l10n.tr(
            "lua_widget.memory_deck.card_progress", tostring(known),
            tostring(total)) or ""
    elseif activeMode == "todo" then
        local todos = loadTodos()
        local done, total = content.todoCounts(todos)
        status = total > 0 and l10n.tr(
            "lua_widget.memory_deck.todo_progress", tostring(done),
            tostring(total)) or ""
    elseif activeMode == "daily" then
        local message = dailyMessage()
        status = message and message.at > 0 and l10n.tr(
            "lua_widget.memory_deck.status_generated",
            time.format(message.at,
                { dateStyle = "short", timeStyle = "none" })) or ""
    else
        status = l10n.tr("lua_widget.memory_deck.note_hint")
    end

    if not model.requestId and cfg.refreshMode ~= "manual" and
        (activeMode == "memorize" or activeMode == "daily") then
        local key = activeMode == "daily" and DAILY_NEXT_KEY or DECK_NEXT_KEY
        local nextAt = tonumber(storage.get(key))
        if nextAt then
            local suffix = l10n.tr("lua_widget.memory_deck.card_next_refresh",
                time.format(nextAt,
                    { dateStyle = "none", timeStyle = "short" }))
            if status ~= "" then status = status .. "  ·  " .. suffix
            else status = suffix end
        end
    end

    local footerY = height - pad - footerH
    local statusFont = m.caption
    local statusWidth = textWidthOf(status, statusFont, 0, false)
    local statusGuard = 0
    while statusWidth > footerStatusW and statusFont > 7 and
        statusGuard < 10 do
        statusFont = statusFont * 0.9
        statusWidth = textWidthOf(status, statusFont, 0, false)
        statusGuard = statusGuard + 1
    end
    textAt(pad, footerY + (footerH - statusFont * 1.35) / 2, status,
        statusFont, model.notice and colors.danger or colors.muted,
        footerStatusW, false, true, statusFont * 1.45, 0.8)
end

---------------------------------------------------------------------
-- Actions
---------------------------------------------------------------------

local function handleAction(model, value)
    local id = value.id
    local payload = value.value and tostring(value.value) or nil
    if id == "mode.set" and content.isMode(payload) then
        storage.set("mode", payload)
        model.showHistory = false
        model.notice = nil
        model.revealed = false
        local kind = payload == "daily" and "daily" or "memorize"
        if ai.supportsMode(payload) and aiReady(config()) and
            pendingDeadline(kind) and not model.requestId then
            beginRefresh(model, kind)
        else
            armSchedule(payload)
        end
        widget.invalidate()
        return true
    elseif id == "card.flip" then
        model.revealed = not model.revealed
        widget.invalidate()
        return true
    elseif id == "card.known" or id == "card.again" then
        local cards = loadCards()
        if #cards == 0 then return true end
        local index = content.firstOpenIndex(cards) or 1
        local updated = content.review(cards, index, id == "card.known")
        saveCards(updated)
        model.revealed = false
        model.notice = nil
        widget.invalidate()
        return true
    elseif id == "deck.reset" then
        local cards = loadCards()
        for position = 1, #cards do
            cards[position].state = "new"
            cards[position].reviews = 0
        end
        saveCards(cards)
        model.revealed = false
        widget.invalidate()
        return true
    elseif id == "deck.generate" then
        startGeneration(model, "memorize")
        return true
    elseif id == "daily.generate" then
        startGeneration(model, "daily")
        return true
    elseif id == "generate.now" then
        -- Region payload names the tab that requested it; the component menu
        -- carries no value and must follow the mode that is open right now.
        local target = payload
        if target ~= "memorize" and target ~= "daily" then
            target = mode() == "daily" and "daily" or "memorize"
        end
        startGeneration(model, target)
        return true
    elseif id == "history.open" then
        model.showHistory = true
        widget.invalidate()
        return true
    elseif id == "history.back" then
        model.showHistory = false
        widget.invalidate()
        return true
    elseif id == "note.focus" then
        control.focus("note-editor")
        return true
    elseif id == "todo.add" then
        local todos = loadTodos()
        local nextId = content.clampInt(storage.get("todo.nextId"),
            1, 999999, 1)
        local updated, newNext = content.addTodo(todos,
            storage.get("todoDraft") or "", nextId)
        if #updated > #todos then
            storage.transaction(function(tx)
                tx:set("todos", content.encodeList(updated))
                tx:set("todo.nextId", tostring(newNext))
                tx:remove("todoDraft")
            end)
        end
        widget.invalidate()
        return true
    elseif id == "todo.toggle" and payload then
        saveTodos(content.toggleTodo(loadTodos(), payload))
        widget.invalidate()
        return true
    elseif id == "todo.delete" and payload then
        saveTodos(content.removeTodo(loadTodos(), payload))
        widget.invalidate()
        return true
    elseif id == "todo.clearCompleted" then
        saveTodos(content.clearCompletedTodos(loadTodos()))
        widget.invalidate()
        return true
    elseif id == "todo.focus" then
        control.focus("todo-input")
        return true
    end
    return false
end

---------------------------------------------------------------------
-- Lifecycle
---------------------------------------------------------------------

local function setup(context)
    local model = {
        revealed = false,
        showHistory = false,
        requestId = nil,
        requestKind = nil,
        notice = nil,
    }
    widget.setTitle(modeTitle(mode()))
    if context.preview then
        return model
    end
    local cfg = config()
    if aiReady(cfg) then
        -- Catch up on anything the host missed while the app was closed. The
        -- active mode wins so its content is fresh first, then the other one.
        local activeKind = mode() == "daily" and "daily" or "memorize"
        local others = activeKind == "daily" and "memorize" or "daily"
        for _, kind in ipairs({ activeKind, others }) do
            if pendingDeadline(kind) then
                storeNextRefresh(kind, cfg, nowMs())
                if not model.requestId then
                    startGeneration(model, kind)
                end
            end
        end
    end
    armSchedule(mode())
    return model
end

local function event(_context, model, value)
    if value.kind == "environment" then
        widget.setTitle(modeTitle(mode()))
        return
    elseif value.kind == "schedule" and value.id == REFRESH_SCHEDULE then
        beginRefresh(model, mode() == "daily" and "daily" or "memorize")
        return
    elseif value.kind == "settings.changed" then
        if value.preview then return end
        local keys = value.keys or {}
        local refreshChanged = false
        local providerChanged = false
        for _, key in ipairs(keys) do
            if key == "refreshMode" or key == "refreshTime" or
                key == "refreshHours" then
                refreshChanged = true
            elseif key == "provider" or key == "endpoint" or
                key == "modelName" or key == "apiKey" then
                providerChanged = true
            end
        end
        if providerChanged then model.notice = nil end
        if (refreshChanged or providerChanged) and ai.supportsMode(mode()) then
            -- A changed cadence invalidates the stored deadline; the next
            -- armSchedule() call recomputes it from the new settings.
            if refreshChanged then
                storage.remove(scheduleKeyFor(mode()))
            end
            armSchedule(mode())
        end
        widget.invalidate()
        return
    elseif value.kind == "task.complete" then
        handleComplete(model, value)
        return
    elseif value.kind ~= "action" then
        return
    end
    handleAction(model, value)
end

local function menu(_context, _model, request)
    local activeMode = mode()
    if request.id == "note.menu" then
        return ui.menu({
            {
                id = "note.focus",
                label = l10n.tr("lua_widget.memory_deck.mode_note"),
            },
        })
    end
    if request.id == "todo.menu" then
        local todos = loadTodos()
        local done, total = content.todoCounts(todos)
        local items = {}
        local target = request.value and tostring(request.value) or nil
        if target then
            items[#items + 1] = {
                id = "todo.toggle",
                value = target,
                label = l10n.tr("lua_widget.memory_deck.todo_toggle"),
            }
            items[#items + 1] = {
                id = "todo.delete",
                value = target,
                label = l10n.tr("lua_widget.memory_deck.todo_delete"),
            }
            items[#items + 1] = { type = "separator" }
        end
        items[#items + 1] = {
            id = "todo.focus",
            label = l10n.tr("lua_widget.memory_deck.todo_placeholder"),
        }
        items[#items + 1] = {
            id = "todo.clearCompleted",
            label = l10n.tr("lua_widget.memory_deck.todo_clear_completed"),
            enabled = done > 0,
        }
        return ui.menu(items)
    end
    if request.id ~= "deck.menu" then return nil end
    local items = {
        {
            id = "generate.now",
            label = l10n.tr("lua_widget.memory_deck.menu_generate"),
            enabled = aiReady(config()),
        },
        {
            id = "history.open",
            label = l10n.tr("lua_widget.memory_deck.menu_history"),
        },
        { type = "separator" },
    }
    if activeMode == "memorize" then
        items[#items + 1] = {
            id = "deck.reset",
            label = l10n.tr("lua_widget.memory_deck.menu_reset"),
        }
    elseif activeMode == "todo" then
        items[#items + 1] = {
            id = "todo.clearCompleted",
            label = l10n.tr("lua_widget.memory_deck.menu_clear_completed"),
        }
    end
    return ui.menu(items)
end

local function dispose(_context, model)
    if model.requestId then task.cancel(model.requestId) end
    schedule.cancel(REFRESH_SCHEDULE)
end

descriptor = {
    name = l10n.tr("lua_widget.memory_deck.name"),
    useCustomStyle = true,
    followPersonalizationDefault = true,
    showTitle = false,
    bottomBarHover = false,
    bg = 0x121820,
    border = 0xFFFFFF,
    alpha = 0.40,
    borderAlpha = 0.16,
    gradientEndA = 0.28,
    settings = settings,
    setup = setup,
    render = render,
    event = event,
    menu = menu,
    dispose = dispose,
}

return widget.define(descriptor)
