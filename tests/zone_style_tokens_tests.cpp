#include "zone_style_tokens.h"
#include "json_value.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <string>

namespace
{
int failures = 0;

void Check(bool condition, const char* message)
{
    if (condition) return;
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
}

std::string DefaultJsonText()
{
    return snowdesktop::zone_style::DefaultJson();
}

void WriteFile(const std::filesystem::path& path, const std::string& text)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
}
}

int main()
{
    namespace zs = snowdesktop::zone_style;
    const auto tempDir = std::filesystem::temp_directory_path() /
        "snowdesktop_zone_style_test";
    std::error_code ignored;
    std::filesystem::remove_all(tempDir, ignored);
    std::filesystem::create_directories(tempDir, ignored);
    const auto path = tempDir / "zone-style.json";

    // 1. 默认令牌是合法的。
    zs::Tokens defaults;
    Check(defaults.materials.size() == zs::kMaterialCount,
        "tokens expose the expected material count");
    Check(defaults.title.height > 0.0f, "default title height is positive");
    Check(defaults.title.contentGap > 0.0f,
        "default title content gap leaves room for the first icon row");
    Check(defaults.materials[1].tintAlpha > 0.0f,
        "material 1 is a usable default");
    Check(defaults.materials[2].contentTheme == 1 &&
            defaults.materials[1].contentTheme == 0,
        "materials carry their own content theme");
    Check(defaults.accents.size() == zs::kAccentCount,
        "tokens expose the expected accent count");
    // 调色板必须彼此可区分：面板与胶囊的色相都要拉开。
    {
        bool allDistinct = true;
        for (std::size_t a = 0; a < defaults.accents.size() && allDistinct; ++a)
            for (std::size_t b = a + 1; b < defaults.accents.size(); ++b)
            {
                const auto& x = defaults.accents[a];
                const auto& y = defaults.accents[b];
                const float pillDelta =
                    std::abs(x.pillR - y.pillR) +
                    std::abs(x.pillG - y.pillG) +
                    std::abs(x.pillB - y.pillB);
                if (pillDelta < 0.02f) allDistinct = false;
            }
        Check(allDistinct, "every accent has a distinguishable pill colour");
    }
    Check(defaults.title.glyphSize > 0.0f,
        "default glyph size is positive");

    // 2. 默认 JSON 可被自己解析回来，且数值一致。
    const std::string json = DefaultJsonText();
    WriteFile(path, json);
    zs::Tokens loaded;
    std::string error;
    Check(zs::Load(path.native(), loaded, &error),
        "default JSON must parse");
    Check(std::abs(loaded.title.height - defaults.title.height) < 0.01f,
        "title height round-trips");
    Check(std::abs(loaded.materials[1].tintAlpha -
            defaults.materials[1].tintAlpha) < 0.01f,
        "material tint alpha round-trips");
    Check(std::abs(loaded.materials[4].blurRadius -
            defaults.materials[4].blurRadius) < 0.01f,
        "material blur radius round-trips");
    Check(std::abs(loaded.accents[1].pillR -
            defaults.accents[1].pillR) < 0.01f,
        "accent pill colour round-trips");
    Check(std::abs(loaded.accents[6].panelAlpha -
            defaults.accents[6].panelAlpha) < 0.01f,
        "last accent panel alpha round-trips");
    Check(std::abs(loaded.title.glyphSize -
            defaults.title.glyphSize) < 0.01f,
        "glyph size round-trips");

    // 3. 缺字段时沿用默认值而不是归零。
    WriteFile(path, R"({ "title": { "fontSize": 20.0 } })");
    zs::Tokens partial;
    Check(zs::Load(path.native(), partial, &error),
        "partial JSON must parse");
    Check(std::abs(partial.title.fontSize - 20.0f) < 0.01f,
        "explicit field is applied");
    Check(std::abs(partial.title.height - defaults.title.height) < 0.01f,
        "missing field keeps the default");

    // 4. 越界数值被夹取。
    WriteFile(path, R"({
      "materials": [ { "tintAlpha": 5.0, "blurRadius": -100.0,
                       "cornerRadius": 999.0, "contentTheme": 7 } ]
    })");
    zs::Tokens clamped;
    Check(zs::Load(path.native(), clamped, &error),
        "out-of-range JSON must still parse");
    Check(clamped.materials[1].tintAlpha <= 1.0f &&
            clamped.materials[1].tintAlpha >= 0.0f,
        "tint alpha is clamped into 0..1");
    Check(clamped.materials[1].blurRadius >= 0.0f,
        "negative blur radius is clamped to zero");
    Check(clamped.materials[1].cornerRadius <= 64.0f,
        "corner radius is clamped to the documented maximum");
    Check(clamped.materials[1].contentTheme <= 1,
        "content theme is clamped to 0..1");

    // 5. 非法 JSON 被拒绝，且不改变传入的 out 值。
    WriteFile(path, "{ not json");
    zs::Tokens preserved = defaults;
    Check(!zs::Load(path.native(), preserved, &error),
        "invalid JSON must be rejected");
    Check(std::abs(preserved.title.height - defaults.title.height) < 0.01f,
        "a rejected load leaves the previous tokens untouched");

    // 6. 失败的重载保留上一份可用令牌。
    WriteFile(path, DefaultJsonText());
    Check(zs::Reload(path.native(), &error), "valid reload succeeds");
    const float before = zs::Current().title.height;
    WriteFile(path, "{ broken");
    Check(!zs::Reload(path.native(), &error), "broken reload is rejected");
    Check(std::abs(zs::Current().title.height - before) < 0.01f,
        "a failed reload keeps the last good tokens active");

    // 7. 空文件与缺失文件都不崩溃。
    WriteFile(path, "");
    zs::Tokens empty;
    Check(!zs::Load(path.native(), empty, &error),
        "empty file is rejected rather than treated as defaults");
    Check(!zs::Load((tempDir / "missing.json").native(), empty, &error),
        "missing file is reported as a load failure");

    std::filesystem::remove_all(tempDir, ignored);
    if (failures != 0)
    {
        std::cerr << failures << " zone style token check(s) failed\n";
        return 1;
    }
    std::printf("zone style tokens: all checks passed\n");
    return 0;
}
