#include "zone_rules.h"

#include <cmath>
#include <iostream>
#include <string>

namespace
{
int failures = 0;

void Expect(bool condition, const char* message)
{
    if (condition)
        return;
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
}
}

int main()
{
    using namespace snowdesktop::zone_rules;

    // 材质与标题样式收敛到合法范围。材质从 1 开始：0（已移除的「跟随全局」）
    // 归一到 1，避免旧布局里的分区落进未定义的数组下标。
    Expect(NormalizeMaterial(-5) == kMaterialFirst,
        "material below range clamps to the first material");
    Expect(NormalizeMaterial(0) == kMaterialFirst,
        "retired follow-global material maps to the first material");
    Expect(NormalizeMaterial(99) == kMaterialLast,
        "material above range clamps to the last material");
    Expect(kMaterialCount == 4, "four materials remain selectable");
    Expect(NormalizeTitleStyle(-1) == 0, "title style below range clamps to 0");
    Expect(NormalizeTitleStyle(9) == kTitleStyleCount - 1,
        "title style above range clamps to last");

    // 跨度超过页面时收缩到整页，起点贴齐左上。
    {
        int column = 3;
        int row = 2;
        int spanColumns = 40;
        int spanRows = 30;
        ClampToPage(column, row, spanColumns, spanRows, 20, 8);
        Expect(spanColumns == 20 && spanRows == 8,
            "span clamps to page dimensions");
        Expect(column == 0 && row == 0,
            "start clamps to zero when span fills page");
    }

    // 起点越界时收缩到剩余空间。
    {
        int column = 19;
        int row = 7;
        int spanColumns = 4;
        int spanRows = 4;
        ClampToPage(column, row, spanColumns, spanRows, 20, 8);
        Expect(column == 16 && row == 4,
            "start clamps so span stays inside the page");
    }

    // 页面尺寸非法时退化为 1×1。
    {
        int column = 5;
        int row = 5;
        int spanColumns = 0;
        int spanRows = -3;
        ClampToPage(column, row, spanColumns, spanRows, 0, 0);
        Expect(spanColumns == 1 && spanRows == 1,
            "non-positive spans degrade to 1x1");
        Expect(column == 0 && row == 0, "degraded zone anchors at origin");
    }

    // 整体位移不改变跨度，并在边界停住。
    {
        int column = 18;
        int row = 1;
        int spanColumns = 4;
        int spanRows = 2;
        MoveBy(column, row, 10, 1, spanColumns, spanRows, 20, 8);
        Expect(column == 16, "move clamps column at page edge");
        Expect(row == 2, "move keeps row inside page");
        Expect(spanColumns == 4 && spanRows == 2, "move keeps span");
    }

    // 右下手柄缩放：最小 1×1，最大到页面边界。
    {
        int column = 10;
        int row = 2;
        int spanColumns = 2;
        int spanRows = 2;
        ResizeFromBottomRight(column, row, spanColumns, spanRows, -99, -99, 20, 8);
        Expect(spanColumns == 1 && spanRows == 1,
            "resize never goes below 1x1");
        Expect(column == 10 && row == 2, "resize keeps start on shrink");
        ResizeFromBottomRight(column, row, spanColumns, spanRows, 99, 99, 20, 8);
        Expect(column + spanColumns == 20 && row + spanRows == 8,
            "resize stops at page edge");
    }

    // 默认跨度不超过页面。
    {
        int spanColumns = 0;
        int spanRows = 0;
        DefaultSpanForPage(spanColumns, spanRows, 2, 1);
        Expect(spanColumns == 2 && spanRows == 1,
            "default span fits a tiny page");
        DefaultSpanForPage(spanColumns, spanRows, 20, 8);
        Expect(spanColumns == kDefaultSpanColumns &&
                spanRows == kDefaultSpanRows,
            "default span on a normal page");
    }

    // 格子包含判定使用左闭右开区间。
    Expect(ContainsCell(2, 3, 4, 2, 2, 3), "contains includes top-left cell");
    Expect(ContainsCell(2, 3, 4, 2, 5, 4), "contains includes bottom-right cell");
    Expect(!ContainsCell(2, 3, 4, 2, 6, 4), "contains excludes cell right of span");
    Expect(!ContainsCell(2, 3, 4, 2, 5, 5), "contains excludes cell below span");

    // 页面归属只接受非空且相等的页面 ID。
    Expect(BelongsToPage(L"page-1", L"page-1"), "same page id belongs");
    Expect(!BelongsToPage(L"page-1", L"page-2"), "different page id does not belong");
    Expect(!BelongsToPage(L"", L""), "empty page id never belongs");

    // 归属判定按像素矩形：整体被面板覆盖才算，跨边缘不算。
    Expect(RectFitsWithin(100, 100, 160, 180, 80, 80, 400, 400),
        "item fully inside the panel belongs");
    Expect(RectFitsWithin(80, 80, 400, 400, 80, 80, 400, 400),
        "item flush with the panel edge belongs");
    Expect(!RectFitsWithin(70, 100, 160, 180, 80, 80, 400, 400),
        "item crossing the left edge does not belong");
    Expect(!RectFitsWithin(100, 100, 410, 180, 80, 80, 400, 400),
        "item crossing the right edge does not belong");
    Expect(!RectFitsWithin(100, 100, 160, 180, 400, 400, 80, 80),
        "invalid panel rect never contains");
    Expect(!RectFitsWithin(100, 100, 160, 180, 200, 200, 300, 300),
        "disjoint rect does not belong");

    // 分区带图标移动时，像素拖动折算成整格步数（四舍五入，双向对称）。
    Expect(PixelsToSnappedSteps(0, 92) == 0, "no movement stays on cell");
    Expect(PixelsToSnappedSteps(45, 92) == 0, "below half pitch snaps back");
    Expect(PixelsToSnappedSteps(46, 92) == 1, "above half pitch snaps forward");
    Expect(PixelsToSnappedSteps(92, 92) == 1, "one pitch is one step");
    Expect(PixelsToSnappedSteps(-46, 92) == -1, "negative snaps symmetrically");
    Expect(PixelsToSnappedSteps(-45, 92) == 0, "negative below half snaps back");
    Expect(PixelsToSnappedSteps(500, 0) == 0, "zero pitch never divides");

    // 分区内局部索引是列优先，与槽位读取顺序一致。
    {
        int column = -1;
        int row = -1;
        ZoneLocalCell(0, 4, column, row);
        Expect(column == 0 && row == 0, "local index 0 maps to origin");
        ZoneLocalCell(4, 4, column, row);
        Expect(column == 1 && row == 0,
            "local index wraps to the next column");
        ZoneLocalCell(7, 4, column, row);
        Expect(column == 1 && row == 3, "local index fills a column first");
        Expect(ZoneLocalIndex(1, 3, 4) == 7, "local index round-trips");
        ZoneLocalCell(0, 0, column, row);
        Expect(column == 0 && row == 0, "degenerate rows degrade to one");
    }

    // 紧凑排列把物品压进分区左上角。
    {
        const int widths[3] = { 1, 1, 1 };
        const int heights[3] = { 1, 1, 1 };
        int outColumns[3] = { -1, -1, -1 };
        int outRows[3] = { -1, -1, -1 };
        const std::size_t placed = CompactIntoZone(
            3, 2, nullptr, widths, heights, 3, outColumns, outRows);
        Expect(placed == 3, "compact places every item that fits");
        Expect(outColumns[0] == 0 && outRows[0] == 0,
            "compact starts at zone origin");
        Expect(outColumns[1] == 0 && outRows[1] == 1,
            "compact fills a column before the next one");
        Expect(outColumns[2] == 1 && outRows[2] == 0,
            "compact wraps to the next column");
    }

    // 放不下的物品停止排列，不把后续物品挤出分区。
    {
        const int widths[4] = { 1, 1, 1, 1 };
        const int heights[4] = { 2, 2, 2, 2 };
        int outColumns[4] = { -1, -1, -1, -1 };
        int outRows[4] = { -1, -1, -1, -1 };
        const std::size_t placed = CompactIntoZone(
            2, 2, nullptr, widths, heights, 4, outColumns, outRows);
        Expect(placed == 2, "compact stops when the zone is full");
        Expect(outColumns[1] == 1 && outRows[1] == 0,
            "compact places the second item beside the first");
    }

    // 阻塞格（例如组件占用的格子）必须被跳过。
    {
        const int widths[2] = { 1, 1 };
        const int heights[2] = { 1, 1 };
        // 列优先索引：column 0 的 row 0/1/2，column 1 的 row 0/1/2。
        const std::uint8_t blocked[6] = { 1, 1, 0, 0, 0, 0 };
        int outColumns[2] = { -1, -1 };
        int outRows[2] = { -1, -1 };
        const std::size_t placed = CompactIntoZone(
            2, 3, blocked, widths, heights, 2, outColumns, outRows);
        Expect(placed == 2, "compact places around blocked cells");
        Expect(outColumns[0] == 0 && outRows[0] == 2,
            "compact skips the blocked top cells");
        Expect(outColumns[1] == 1 && outRows[1] == 0,
            "compact takes the next free column");
    }

    // 空输入不崩溃且返回 0。
    {
        int outColumns[1] = { -1 };
        int outRows[1] = { -1 };
        const int width = 1;
        const int height = 1;
        Expect(CompactIntoZone(2, 2, nullptr, &width, &height, 0,
                   outColumns, outRows) == 0,
            "compact with no items places nothing");
        Expect(CompactIntoZone(2, 2, nullptr, nullptr, &height, 1,
                   outColumns, outRows) == 0,
            "compact tolerates missing span arrays");
    }

    // 排列结果两两不重叠，这是「整理」不能破坏的不变量。
    {
        const int widths[5] = { 1, 2, 1, 1, 2 };
        const int heights[5] = { 1, 1, 2, 1, 1 };
        int outColumns[5] = { 0 };
        int outRows[5] = { 0 };
        const std::uint8_t blocked[16] = {
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        const std::size_t placed = CompactIntoZone(
            4, 4, blocked, widths, heights, 5, outColumns, outRows);
        bool overlap = false;
        for (std::size_t i = 0; i < placed && !overlap; ++i)
            for (std::size_t j = i + 1; j < placed && !overlap; ++j)
            {
                const bool hit =
                    outColumns[i] < outColumns[j] + widths[j] &&
                    outColumns[j] < outColumns[i] + widths[i] &&
                    outRows[i] < outRows[j] + heights[j] &&
                    outRows[j] < outRows[i] + heights[i];
                if (hit) overlap = true;
            }
        Expect(!overlap, "compact never overlaps placed items");
        Expect(placed >= 1, "compact places at least one item");
    }

    // 已放置的格子不得与阻塞格重叠。
    {
        const int widths[3] = { 1, 1, 1 };
        const int heights[3] = { 1, 1, 1 };
        const std::uint8_t blocked[8] = { 1, 0, 0, 1, 0, 0, 0, 0 };
        int outColumns[3] = { -1, -1, -1 };
        int outRows[3] = { -1, -1, -1 };
        const std::size_t placed = CompactIntoZone(
            2, 4, blocked, widths, heights, 3, outColumns, outRows);
        bool hitBlocked = false;
        for (std::size_t i = 0; i < placed; ++i)
            if (blocked[ZoneLocalIndex(outColumns[i], outRows[i], 4)] != 0)
                hitBlocked = true;
        Expect(!hitBlocked, "compact never places onto a blocked cell");
        Expect(placed == 3, "compact fills the free cells");
    }

    // 配色编号收敛：0 是默认调色板，1..6 是具体配色。
    Expect(NormalizeAccent(-3) == kAccentDefault,
        "accent below range clamps to default");
    Expect(NormalizeAccent(99) == kAccentLast,
        "accent above range clamps to the last palette entry");
    Expect(!HasAccent(kAccentDefault), "default accent is not a palette entry");
    Expect(HasAccent(kAccentFirst) && HasAccent(kAccentLast),
        "palette bounds report as palette entries");

    // 自动配色：相邻次序必须落在不同配色上，且始终在调色板范围内。
    {
        Expect(AutoAccentForOrdinal(0) != AutoAccentForOrdinal(1),
            "consecutive zones get different automatic accents");
        Expect(AutoAccentForOrdinal(0) != AutoAccentForOrdinal(2),
            "zones two apart get different automatic accents");
        bool inRange = true;
        for (int ordinal = 0; ordinal < 50; ++ordinal)
            if (!HasAccent(AutoAccentForOrdinal(ordinal))) inRange = false;
        Expect(inRange, "automatic accents always land inside the palette");
        Expect(AutoAccentForOrdinal(-5) == AutoAccentForOrdinal(0),
            "negative ordinal behaves like the first zone");
    }

    // 预设图标：索引有效时返回非空，越界返回空串。
    {
        Expect(GlyphPresetIndex(GlyphPreset(0)) == 0,
            "first glyph round-trips through its index");
        Expect(GlyphPresetIndex(GlyphPreset(kGlyphPresetCount - 1)) ==
                kGlyphPresetCount - 1,
            "last glyph round-trips through its index");
        Expect(GlyphPresetIndex(std::wstring()) == -1,
            "empty glyph matches no preset");
        Expect(GlyphPresetIndex(L"not-an-emoji") == -1,
            "unknown glyph matches no preset");
        Expect(GlyphPreset(-1)[0] == L'\0' && GlyphPreset(999)[0] == L'\0',
            "out-of-range glyph preset returns empty");
        // 预设必须两两不同，否则菜单里会出现重复项。
        bool duplicate = false;
        for (int a = 0; a < kGlyphPresetCount && !duplicate; ++a)
            for (int b = a + 1; b < kGlyphPresetCount && !duplicate; ++b)
                if (std::wstring(GlyphPreset(a)) == GlyphPreset(b))
                    duplicate = true;
        Expect(!duplicate, "glyph presets are distinct");
    }

    // 面板不透明度：显式值优先，否则按配色 × 全局系数。
    {
        Expect(NormalizePanelOpacity(-5) == kPanelOpacityFollow,
            "negative panel opacity clamps to follow");
        Expect(NormalizePanelOpacity(500) == kPanelOpacityMax,
            "panel opacity clamps to 100");
        // 跟随配色：0.10 × 1.0 = 0.10
        Expect(std::abs(ResolvePanelAlpha(kPanelOpacityFollow, 0.10f, 1.0f)
                - 0.10f) < 1e-4f,
            "follow mode uses the accent alpha at unit scale");
        // 全局系数 2.0 时翻倍，但不超过 1。
        Expect(std::abs(ResolvePanelAlpha(kPanelOpacityFollow, 0.10f, 2.0f)
                - 0.20f) < 1e-4f,
            "global factor scales the accent alpha");
        Expect(ResolvePanelAlpha(kPanelOpacityFollow, 0.80f, 2.0f) <= 1.0f,
            "resolved alpha never exceeds one");
        // 显式 40% 不受配色与全局系数影响。
        Expect(std::abs(ResolvePanelAlpha(40, 0.10f, 2.0f) - 0.40f) < 1e-4f,
            "explicit percent ignores accent and global factor");
        Expect(std::abs(ResolvePanelAlpha(100, 0.10f, 1.0f) - 1.0f) < 1e-4f,
            "explicit 100 percent is fully opaque");
    }

    // 胶囊纵向定位：三档贴靠方式。
    {
        const int panelTop = 103;  // bounds.top + inset
        // 跨骑（默认）：胶囊纵向中心落在面板上边缘。
        const auto straddle = PlaceZonePillVertically(panelTop, 26, 0, 2, 0);
        Expect(straddle.top == panelTop - 13,
            "straddle placement centres the pill on the panel edge");
        Expect(straddle.bottom == panelTop + 13,
            "straddle placement crosses the panel edge");
        Expect(PillOverlapIntoPanel(straddle, panelTop) == 13,
            "straddle reports half the pill inside the panel");

        // 完全在上方。
        const auto above = PlaceZonePillVertically(panelTop, 26, 0, 1, 0);
        Expect(above.bottom == panelTop,
            "above placement puts the pill bottom on the panel edge");
        Expect(PillOverlapIntoPanel(above, panelTop) == 0,
            "above placement does not enter the panel");

        // 面板内部（旧行为）。
        const auto inside = PlaceZonePillVertically(panelTop, 26, 8, 0, 0);
        Expect(inside.top == panelTop + 8,
            "legacy placement keeps the pill inside the panel");

        // 正 offsetY 把胶囊上移。
        const auto lifted = PlaceZonePillVertically(panelTop, 26, 6, 2, 0);
        Expect(lifted.bottom == panelTop + 13 - 6,
            "positive offsetY lifts the straddling pill");

        // 页面顶部钳制：第一行分区不得把胶囊顶出屏幕。
        const auto clamped = PlaceZonePillVertically(panelTop, 26, 0, 2, 90);
        Expect(clamped.top == 90, "pill clamps to the page top edge");
        Expect(clamped.bottom == 90 + 26, "clamped pill keeps its height");
    }

    // 自由摆放矩形钳制：整个矩形留在工作区内。
    {
        int left = -100, top = -50, right = 300, bottom = 200;
        ClampRectToWorkArea(left, top, right, bottom, 0, 0, 1919, 1079);
        Expect(left == 0 && top == 0,
            "off-screen rect clamps to the work area origin");
        Expect(right - left == 400 && bottom - top == 250,
            "clamping preserves the rect size");

        int fLeft = 1900, fTop = 1000, fRight = 2200, fBottom = 1200;
        ClampRectToWorkArea(fLeft, fTop, fRight, fBottom, 0, 0, 1919, 1079);
        Expect(fRight == 1919 && fBottom == 1079,
            "rect clamps to the work area far corner");
        Expect(fLeft == 1919 - 300 && fTop == 1079 - 200,
            "clamped rect keeps its size against the far corner");

        // 比工作区还大：退化为左上角贴住工作区，仍可被抓到。
        int hLeft = -500, hTop = -500, hRight = 3000, hBottom = 2000;
        ClampRectToWorkArea(hLeft, hTop, hRight, hBottom, 0, 0, 1919, 1079);
        Expect(hLeft == 0 && hTop == 0,
            "oversized rect anchors at the work area origin");

        // 已经在内部时不动。
        int iLeft = 100, iTop = 100, iRight = 400, iBottom = 300;
        ClampRectToWorkArea(iLeft, iTop, iRight, iBottom, 0, 0, 1919, 1079);
        Expect(iLeft == 100 && iTop == 100,
            "in-bounds rect is left untouched");
    }

    // 自由摆放最小尺寸必须为正，避免分区被拖成不可见。
    Expect(kMinFreeZoneWidth > 0 && kMinFreeZoneHeight > 0,
        "free placement enforces a positive minimum size");

    if (failures != 0)
    {
        std::cerr << failures << " zone rule check(s) failed\n";
        return 1;
    }
    std::cout << "zone_rules: all checks passed\n";
    return 0;
}
