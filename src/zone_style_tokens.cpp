#include "zone_style_tokens.h"

#include "atomic_file.h"
#include "json_value.h"

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <vector>

namespace snowdesktop::zone_style
{
namespace
{
std::mutex g_mutex;
Tokens g_tokens;
bool g_loaded = false;
std::wstring g_path;

float ReadFloat(const JsonValue& object, const char* name, float fallback,
    float minimum, float maximum)
{
    const JsonValue* value = object.Find(name);
    if (!value || !value->IsNumber())
        return fallback;
    const auto number = static_cast<float>(value->number);
    if (number != number) // NaN
        return fallback;
    return std::clamp(number, minimum, maximum);
}

int ReadInt(const JsonValue& object, const char* name, int fallback,
    int minimum, int maximum)
{
    const JsonValue* value = object.Find(name);
    if (!value || !value->IsNumber())
        return fallback;
    return std::clamp(static_cast<int>(value->number), minimum, maximum);
}

bool ReadBool(const JsonValue& object, const char* name, bool fallback)
{
    const JsonValue* value = object.Find(name);
    if (!value || !value->IsBoolean())
        return fallback;
    return value->boolean;
}

void DecodeAccent(const JsonValue& object, AccentToken& token)
{
    token.panelR = ReadFloat(object, "panelR", token.panelR, 0.0f, 1.0f);
    token.panelG = ReadFloat(object, "panelG", token.panelG, 0.0f, 1.0f);
    token.panelB = ReadFloat(object, "panelB", token.panelB, 0.0f, 1.0f);
    token.panelAlpha =
        ReadFloat(object, "panelAlpha", token.panelAlpha, 0.0f, 1.0f);
    token.pillR = ReadFloat(object, "pillR", token.pillR, 0.0f, 1.0f);
    token.pillG = ReadFloat(object, "pillG", token.pillG, 0.0f, 1.0f);
    token.pillB = ReadFloat(object, "pillB", token.pillB, 0.0f, 1.0f);
    token.pillAlpha =
        ReadFloat(object, "pillAlpha", token.pillAlpha, 0.0f, 1.0f);
    token.textR = ReadFloat(object, "textR", token.textR, 0.0f, 1.0f);
    token.textG = ReadFloat(object, "textG", token.textG, 0.0f, 1.0f);
    token.textB = ReadFloat(object, "textB", token.textB, 0.0f, 1.0f);
    token.borderR = ReadFloat(object, "borderR", token.borderR, 0.0f, 1.0f);
    token.borderG = ReadFloat(object, "borderG", token.borderG, 0.0f, 1.0f);
    token.borderB = ReadFloat(object, "borderB", token.borderB, 0.0f, 1.0f);
    token.borderAlpha = ReadFloat(object, "borderAlpha", token.borderAlpha,
        0.0f, 1.0f);
}

void DecodeMaterial(const JsonValue& object, MaterialToken& token)
{
    token.tintR = ReadFloat(object, "tintR", token.tintR, 0.0f, 1.0f);
    token.tintG = ReadFloat(object, "tintG", token.tintG, 0.0f, 1.0f);
    token.tintB = ReadFloat(object, "tintB", token.tintB, 0.0f, 1.0f);
    token.tintAlpha =
        ReadFloat(object, "tintAlpha", token.tintAlpha, 0.0f, 1.0f);
    token.gradientEndAlpha = ReadFloat(object, "gradientEndAlpha",
        token.gradientEndAlpha, 0.0f, 1.0f);
    token.blurRadius =
        ReadFloat(object, "blurRadius", token.blurRadius, 0.0f, 96.0f);
    token.cornerRadius =
        ReadFloat(object, "cornerRadius", token.cornerRadius, 0.0f, 64.0f);
    token.borderAlpha =
        ReadFloat(object, "borderAlpha", token.borderAlpha, 0.0f, 1.0f);
    token.innerHighlight = ReadFloat(object, "innerHighlight",
        token.innerHighlight, 0.0f, 1.0f);
    token.shadowAlpha =
        ReadFloat(object, "shadowAlpha", token.shadowAlpha, 0.0f, 1.0f);
    token.shadowBlur =
        ReadFloat(object, "shadowBlur", token.shadowBlur, 0.0f, 96.0f);
    token.shadowOffsetY =
        ReadFloat(object, "shadowOffsetY", token.shadowOffsetY, -32.0f, 32.0f);
    token.acrylicNoise = ReadBool(object, "acrylicNoise", token.acrylicNoise);
    token.contentTheme =
        ReadInt(object, "contentTheme", token.contentTheme, 0, 1);
}
}

Tokens::Tokens()
{
    // 内置默认值：低不透明度、强模糊、大圆角、内高光与外阴影。
    // 索引 0 只是数组占位，材质编号从 1 开始。
    {
        MaterialToken& m = materials[1];
        m.tintR = 0.96f; m.tintG = 0.97f; m.tintB = 0.985f;
        m.tintAlpha = 0.075f;
        m.gradientEndAlpha = 0.02f;
        m.blurRadius = 44.0f;
        m.cornerRadius = 26.0f;
        m.borderAlpha = 0.30f;
        m.innerHighlight = 0.0f;
        m.shadowAlpha = 0.0f;
        m.shadowBlur = 26.0f;
        m.shadowOffsetY = 6.0f;
        m.contentTheme = 0;
    }
    {
        MaterialToken& m = materials[2];
        m.tintR = 0.09f; m.tintG = 0.105f; m.tintB = 0.14f;
        m.tintAlpha = 0.15f;
        m.gradientEndAlpha = 0.03f;
        m.blurRadius = 44.0f;
        m.cornerRadius = 26.0f;
        m.borderAlpha = 0.20f;
        m.innerHighlight = 0.0f;
        m.shadowAlpha = 0.0f;
        m.shadowBlur = 26.0f;
        m.shadowOffsetY = 6.0f;
        m.contentTheme = 1;
    }
    {
        MaterialToken& m = materials[3];
        m.tintR = 0.11f; m.tintG = 0.12f; m.tintB = 0.14f;
        m.tintAlpha = 0.56f;
        m.blurRadius = 0.0f; // 纯色不采样背景
        m.cornerRadius = 26.0f;
        m.borderAlpha = 0.12f;
        m.innerHighlight = 0.0f;
        m.shadowAlpha = 0.0f;
        m.shadowBlur = 24.0f;
        m.shadowOffsetY = 6.0f;
        m.contentTheme = 1;
    }
    {
        MaterialToken& m = materials[4];
        m.tintR = 0.15f; m.tintG = 0.18f; m.tintB = 0.24f;
        m.tintAlpha = 0.22f;
        m.gradientEndAlpha = 0.04f;
        m.blurRadius = 52.0f;
        m.cornerRadius = 28.0f;
        m.borderAlpha = 0.16f;
        m.innerHighlight = 0.0f;
        m.shadowAlpha = 0.0f;
        m.shadowBlur = 26.0f;
        m.shadowOffsetY = 6.0f;
        m.acrylicNoise = true;
        m.contentTheme = 1;
    }
    title.height = 36.0f;
    title.paddingX = 15.0f;
    title.fontSize = 18.0f;
    title.backgroundAlpha = 1.0f;
    title.cornerRatio = 0.5f;
    // 0 表示胶囊下缘紧贴面板上边缘；负值可继续向面板方向微调。
    title.offsetY = 0.0f;
    // 与参考图对齐：胶囊左缘从面板左边缘再往内缩一点。
    title.offsetX = 12.0f;
    title.glyphSize = 20.0f;
    title.glyphGap = 7.0f;
    title.textAlpha = 0.95f;
    title.contentGap = 8.0f;
    // 默认跌骑面板上边缘，与参考图一致。
    title.placement = 2;
    // 1.0 表示完全采用 accents[] 每套配色自带的 panelAlpha。
    panel.opacity = 1.0f;

    // 默认调色板。六套色相彼此拉开，同时都压低饱和度：面板底色几乎透明，
    // 颜色身份主要由标题胶囊承担，因此即使并排也不会互相打架。
    // 0 号为默认（中性偏暖），新建分区未指定配色时使用。
    {
        AccentToken& a = accents[0];
        a.panelR = 0.96f; a.panelG = 0.97f; a.panelB = 0.99f;
        a.panelAlpha = 0.10f;
        a.pillR = 0.99f; a.pillG = 0.93f; a.pillB = 0.88f;
        a.pillAlpha = 1.0f;
        a.textR = 0.24f; a.textG = 0.18f; a.textB = 0.14f;
        a.borderR = 1.0f; a.borderG = 1.0f; a.borderB = 1.0f;
        a.borderAlpha = 0.30f;
    }
    // 1 暖桃（参考图「常用软件」）：奶油桃色胶囊 + 中性面板。
    {
        AccentToken& a = accents[1];
        a.panelR = 0.98f; a.panelG = 0.95f; a.panelB = 0.92f;
        a.panelAlpha = 0.10f;
        a.pillR = 0.99f; a.pillG = 0.91f; a.pillB = 0.85f;
        a.pillAlpha = 1.0f;
        a.textR = 0.28f; a.textG = 0.18f; a.textB = 0.12f;
        a.borderR = 1.0f; a.borderG = 0.93f; a.borderB = 0.88f;
        a.borderAlpha = 0.34f;
    }
    // 2 天蓝（参考图「工作文件」）：淡蓝胶囊 + 冷调面板。
    {
        AccentToken& a = accents[2];
        a.panelR = 0.93f; a.panelG = 0.96f; a.panelB = 0.99f;
        a.panelAlpha = 0.11f;
        a.pillR = 0.90f; a.pillG = 0.95f; a.pillB = 0.99f;
        a.pillAlpha = 1.0f;
        a.textR = 0.10f; a.textG = 0.22f; a.textB = 0.34f;
        a.borderR = 0.86f; a.borderG = 0.93f; a.borderB = 1.0f;
        a.borderAlpha = 0.34f;
    }
    // 3 暖橙（参考图「正在进行」）：橙红胶囊 + 暖调面板。
    {
        AccentToken& a = accents[3];
        a.panelR = 0.99f; a.panelG = 0.94f; a.panelB = 0.90f;
        a.panelAlpha = 0.11f;
        a.pillR = 0.99f; a.pillG = 0.88f; a.pillB = 0.80f;
        a.pillAlpha = 1.0f;
        a.textR = 0.34f; a.textG = 0.14f; a.textB = 0.06f;
        a.borderR = 1.0f; a.borderG = 0.90f; a.borderB = 0.82f;
        a.borderAlpha = 0.34f;
    }
    // 4 薄荷：低饱和绿，用于「归档 / 已完成」这类分区。
    {
        AccentToken& a = accents[4];
        a.panelR = 0.93f; a.panelG = 0.98f; a.panelB = 0.95f;
        a.panelAlpha = 0.10f;
        a.pillR = 0.89f; a.pillG = 0.97f; a.pillB = 0.92f;
        a.pillAlpha = 1.0f;
        a.textR = 0.10f; a.textG = 0.28f; a.textB = 0.20f;
        a.borderR = 0.86f; a.borderG = 0.97f; a.borderB = 0.91f;
        a.borderAlpha = 0.32f;
    }
    // 5 薰衣草：低饱和紫，用于「参考 / 收藏」。
    {
        AccentToken& a = accents[5];
        a.panelR = 0.95f; a.panelG = 0.94f; a.panelB = 0.99f;
        a.panelAlpha = 0.10f;
        a.pillR = 0.93f; a.pillG = 0.91f; a.pillB = 0.99f;
        a.pillAlpha = 1.0f;
        a.textR = 0.22f; a.textG = 0.16f; a.textB = 0.36f;
        a.borderR = 0.92f; a.borderG = 0.90f; a.borderB = 1.0f;
        a.borderAlpha = 0.32f;
    }
    // 6 石墨：中性灰，用于不想要色彩的分区。
    {
        AccentToken& a = accents[6];
        a.panelR = 0.90f; a.panelG = 0.92f; a.panelB = 0.95f;
        a.panelAlpha = 0.12f;
        a.pillR = 0.88f; a.pillG = 0.90f; a.pillB = 0.93f;
        a.pillAlpha = 1.0f;
        a.textR = 0.16f; a.textG = 0.18f; a.textB = 0.22f;
        a.borderR = 0.88f; a.borderG = 0.91f; a.borderB = 0.95f;
        a.borderAlpha = 0.30f;
    }
}

std::wstring GetTokensPath()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_path;
}

void ConfigurePath(const std::wstring& path)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_path = path;
    g_loaded = false;
}

const Tokens& Current()
{
    EnsureLoaded();
    return g_tokens;
}

bool Load(const std::wstring& path, Tokens& out, std::string* error)
{
    std::string contents;
    if (!atomic_file::ReadAll(std::filesystem::path(path), contents, error))
        return false;

    JsonValue root;
    std::string parseError;
    if (!ParseJson(contents, root, &parseError))
    {
        if (error) *error = parseError.empty() ? "invalid JSON" : parseError;
        return false;
    }
    if (!root.IsObject())
    {
        if (error) *error = "zone style root must be an object";
        return false;
    }

    Tokens decoded; // 以默认值为基线，缺字段沿用默认
    if (const JsonValue* materials = root.Find("materials");
        materials && materials->IsArray())
    {
        for (std::size_t index = 0;
             index < materials->array.size() &&
                 index + 1 < decoded.materials.size();
             ++index)
        {
            const JsonValue& entry = materials->array[index];
            if (!entry.IsObject()) continue;
            DecodeMaterial(entry, decoded.materials[index + 1]);
        }
    }
    if (const JsonValue* accents = root.Find("accents");
        accents && accents->IsArray())
    {
        // accents 的下标直接对应配色编号（0 为默认），因此不需要偏移。
        for (std::size_t index = 0;
             index < accents->array.size() &&
                 index < decoded.accents.size();
             ++index)
        {
            const JsonValue& entry = accents->array[index];
            if (!entry.IsObject()) continue;
            DecodeAccent(entry, decoded.accents[index]);
        }
    }
    if (const JsonValue* title = root.Find("title"); title && title->IsObject())
    {
        decoded.title.height =
            ReadFloat(*title, "height", decoded.title.height, 12.0f, 64.0f);
        decoded.title.paddingX = ReadFloat(*title, "paddingX",
            decoded.title.paddingX, 0.0f, 48.0f);
        decoded.title.fontSize = ReadFloat(*title, "fontSize",
            decoded.title.fontSize, 8.0f, 48.0f);
        decoded.title.backgroundAlpha = ReadFloat(*title, "backgroundAlpha",
            decoded.title.backgroundAlpha, 0.0f, 1.0f);
        decoded.title.cornerRatio = ReadFloat(*title, "cornerRatio",
            decoded.title.cornerRatio, 0.0f, 0.5f);
        decoded.title.offsetY = ReadFloat(*title, "offsetY",
            decoded.title.offsetY, -64.0f, 64.0f);
        decoded.title.offsetX = ReadFloat(*title, "offsetX",
            decoded.title.offsetX, -64.0f, 64.0f);
        decoded.title.glyphSize = ReadFloat(*title, "glyphSize",
            decoded.title.glyphSize, 0.0f, 48.0f);
        decoded.title.glyphGap = ReadFloat(*title, "glyphGap",
            decoded.title.glyphGap, 0.0f, 32.0f);
        decoded.title.contentGap = ReadFloat(*title, "contentGap",
            decoded.title.contentGap, 0.0f, 64.0f);
        decoded.title.textAlpha = ReadFloat(*title, "textAlpha",
            decoded.title.textAlpha, 0.0f, 1.0f);
        decoded.title.placement = ReadInt(*title, "placement",
            decoded.title.placement, 0, 2);
    }
    if (const JsonValue* panel = root.Find("panel"); panel && panel->IsObject())
    {
        decoded.panel.opacity = ReadFloat(*panel, "opacity",
            decoded.panel.opacity, 0.0f, 2.0f);
    }
    // 索引 0 只是数组占位；材质编号从 1 开始，因此不再镜像。
    out = decoded;
    return true;
}

bool Reload(const std::wstring& path, std::string* error)
{
    Tokens decoded;
    if (!Load(path, decoded, error))
        return false;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_tokens = decoded;
    g_loaded = true;
    return true;
}

void EnsureLoaded()
{
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_loaded) return;
        g_loaded = true; // 只尝试一次，失败保持内置默认
    }
    const std::wstring path = GetTokensPath();
    std::string error;
    if (!Reload(path, &error))
    {
        // 首次运行时写出一份模板，用户可以直接改数值后看到效果。
        if (error.find("cannot open") != std::string::npos ||
            error.find("No such file") != std::string::npos ||
            error.find("not exist") != std::string::npos ||
            error.find("cannot read") != std::string::npos)
        {
            (void)atomic_file::WriteAll(
                std::filesystem::path(path), DefaultJson());
        }
    }
}

void ReplaceForTest(const Tokens& tokens)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_tokens = tokens;
    g_loaded = true;
}

std::string DefaultJson()
{
    const Tokens defaults;
    auto appendMaterial = [](std::string& text, const MaterialToken& m,
                             bool first) {
        char buffer[1024]{};
        std::snprintf(buffer, sizeof(buffer),
            "%s    {\n"
            "      \"tintR\": %.3f, \"tintG\": %.3f, \"tintB\": %.3f,\n"
            "      \"tintAlpha\": %.3f, \"gradientEndAlpha\": %.3f,\n"
            "      \"blurRadius\": %.1f, \"cornerRadius\": %.1f,\n"
            "      \"borderAlpha\": %.3f, \"innerHighlight\": %.3f,\n"
            "      \"shadowAlpha\": %.3f, \"shadowBlur\": %.1f,\n"
            "      \"shadowOffsetY\": %.1f,\n"
            "      \"acrylicNoise\": %s, \"contentTheme\": %d\n"
            "    }",
            first ? "" : ",\n",
            m.tintR, m.tintG, m.tintB, m.tintAlpha, m.gradientEndAlpha,
            m.blurRadius, m.cornerRadius, m.borderAlpha, m.innerHighlight,
            m.shadowAlpha, m.shadowBlur, m.shadowOffsetY,
            m.acrylicNoise ? "true" : "false", m.contentTheme);
        text += buffer;
    };

    std::string text =
        "{\n"
        "  \"_comment\": "
        "\"SnowDesktop zone style tokens. Edit and save; the desktop "
        "reloads this file without a rebuild.\",\n"
        "  \"materials\": [\n";
    bool first = true;
    for (std::size_t index = 1; index < defaults.materials.size(); ++index)
    {
        appendMaterial(text, defaults.materials[index], first);
        first = false;
    }
    text += "\n  ],\n  \"accents\": [\n";
    bool firstAccent = true;
    for (std::size_t index = 0; index < defaults.accents.size(); ++index)
    {
        const AccentToken& a = defaults.accents[index];
        char buffer[1024]{};
        std::snprintf(buffer, sizeof(buffer),
            "%s    {\n"
            "      \"panelR\": %.3f, \"panelG\": %.3f, \"panelB\": %.3f,"
            " \"panelAlpha\": %.3f,\n"
            "      \"pillR\": %.3f, \"pillG\": %.3f, \"pillB\": %.3f,"
            " \"pillAlpha\": %.3f,\n"
            "      \"textR\": %.3f, \"textG\": %.3f, \"textB\": %.3f,\n"
            "      \"borderR\": %.3f, \"borderG\": %.3f, \"borderB\": %.3f,"
            " \"borderAlpha\": %.3f\n"
            "    }",
            firstAccent ? "" : ",\n",
            a.panelR, a.panelG, a.panelB, a.panelAlpha,
            a.pillR, a.pillG, a.pillB, a.pillAlpha,
            a.textR, a.textG, a.textB,
            a.borderR, a.borderG, a.borderB, a.borderAlpha);
        text += buffer;
        firstAccent = false;
    }
    char tail[768]{};
    std::snprintf(tail, sizeof(tail),
        "\n  ],\n"
        "  \"title\": {\n"
        "    \"height\": %.1f, \"paddingX\": %.1f, \"fontSize\": %.1f,\n"
        "    \"backgroundAlpha\": %.3f, \"cornerRatio\": %.3f,"
        " \"offsetY\": %.1f, \"offsetX\": %.1f,\n"
        "    \"glyphSize\": %.1f, \"glyphGap\": %.1f,"
        " \"contentGap\": %.1f,"
        " \"textAlpha\": %.3f, \"placement\": %d\n"
        "  },\n"
        "  \"panel\": {\n"
        "    \"opacity\": %.2f\n"
        "  }\n"
        "}\n",
        defaults.title.height, defaults.title.paddingX,
        defaults.title.fontSize, defaults.title.backgroundAlpha,
        defaults.title.cornerRatio, defaults.title.offsetY,
        defaults.title.offsetX,
        defaults.title.glyphSize, defaults.title.glyphGap,
        defaults.title.contentGap,
        defaults.title.textAlpha, defaults.title.placement,
        defaults.panel.opacity);
    text += tail;
    return text;
}

} // namespace snowdesktop::zone_style
