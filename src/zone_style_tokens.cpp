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
        m.innerHighlight = 0.70f;
        m.shadowAlpha = 0.14f;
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
        m.innerHighlight = 0.40f;
        m.shadowAlpha = 0.26f;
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
        m.innerHighlight = 0.22f;
        m.shadowAlpha = 0.24f;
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
        m.innerHighlight = 0.34f;
        m.shadowAlpha = 0.26f;
        m.shadowBlur = 26.0f;
        m.shadowOffsetY = 6.0f;
        m.acrylicNoise = true;
        m.contentTheme = 1;
    }
    title.height = 26.0f;
    title.paddingX = 11.0f;
    title.fontSize = 13.0f;
    title.backgroundAlpha = 0.86f;
    title.cornerRatio = 0.5f;
    title.offsetY = 8.0f;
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
            decoded.title.offsetY, 0.0f, 64.0f);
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
    char tail[512]{};
    std::snprintf(tail, sizeof(tail),
        "\n  ],\n"
        "  \"title\": {\n"
        "    \"height\": %.1f, \"paddingX\": %.1f, \"fontSize\": %.1f,\n"
        "    \"backgroundAlpha\": %.3f, \"cornerRatio\": %.3f,"
        " \"offsetY\": %.1f\n"
        "  }\n"
        "}\n",
        defaults.title.height, defaults.title.paddingX,
        defaults.title.fontSize, defaults.title.backgroundAlpha,
        defaults.title.cornerRatio, defaults.title.offsetY);
    text += tail;
    return text;
}

} // namespace snowdesktop::zone_style
