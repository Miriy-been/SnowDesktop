#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

/**
 * @file zone_rules.h
 * @brief 页内分区（Zone）的纯几何与取值规则。
 *
 * 分区是贴在桌面图标之下的页面级版面对象：它不参与图标槽位、不接收
 * 拖放载荷，只提供面板与标题胶囊，并随页面网格一起重算。本文件只包含
 * 不依赖 D2D/HWND 的整数规则，便于单元测试覆盖。
 */

namespace snowdesktop::zone_rules
{
/**
 * 分区材质编号：1 浅色磨砂，2 深色磨砂，3 纯色，4 亚克力。
 *
 * 分区是整页大小的面板，不是带底栏的小卡片，套用组件外观会把表面压成
 * 一片灰雾，因此分区不再提供「跟随全局样式」。历史上写入的 0 在读取时
 * 归一到 1（浅色磨砂），旧布局因此自动获得一个正常观感，不需要迁移文件。
 */
inline constexpr int kMaterialFirst = 1;
inline constexpr int kMaterialLast = 4;
/** 可选材质数量。 */
inline constexpr int kMaterialCount = kMaterialLast - kMaterialFirst + 1;
/** 标题样式：0 胶囊，1 纯文字，2 无标题。 */
inline constexpr int kTitleStyleCount = 3;
/** 新建分区时的默认跨度（列、行）。 */
inline constexpr int kDefaultSpanColumns = 4;
inline constexpr int kDefaultSpanRows = 4;

/**
 * 分区配色（accent）编号：0 为默认调色板，1..N 对应 zone-style.json 的
 * accents[]。配色只决定颜色身份，与材质（表面处理）相互独立。
 */
inline constexpr int kAccentDefault = 0;
inline constexpr int kAccentFirst = 1;
/** 与 zone_style_tokens::kAccentCount 保持一致。 */
inline constexpr int kAccentLast = 6;
inline constexpr int kAccentCount = kAccentLast - kAccentFirst + 1;

/** @brief 把任意取值收敛到合法材质编号（已移除的 0 归一为 1）。 */
constexpr int NormalizeMaterial(int value) noexcept
{
    return std::clamp(value, kMaterialFirst, kMaterialLast);
}

/** @brief 把任意取值收敛到合法配色编号；0 表示默认调色板。 */
constexpr int NormalizeAccent(int value) noexcept
{
    return std::clamp(value, kAccentDefault, kAccentLast);
}

/** @brief 判断该配色是否指向调色板中的具体一项（而非默认）。 */
constexpr bool HasAccent(int value) noexcept
{
    return value >= kAccentFirst && value <= kAccentLast;
}

/**
 * @brief 未指定配色时，按分区在页面内的次序自动分配一套配色。
 *
 * 这样同一页上的分区天然颜色互不相同，不需要用户逐个手动指定；超过
 * 调色板长度后循环使用。用户显式指定过的配色不会被这个规则覆盖。
 */
constexpr int AutoAccentForOrdinal(int ordinal) noexcept
{
    const int safe = ordinal > 0 ? ordinal : 0;
    return kAccentFirst + (safe % kAccentCount);
}

/**
 * 分区面板不透明度的按分区覆盖值。
 *
 * 0 表示「跟随配色」：使用 accents[] 中该配色的 panelAlpha，再乘以
 * zone-style.json 的 panel.opacity 全局系数。1..100 表示显式的百分比
 * 不透明度，直接生效，不再受配色与全局系数影响——这样两处设置不会互相
 * 覆盖：显式值优先，未显式指定时才是配色基准 × 全局系数。
 */
inline constexpr int kPanelOpacityFollow = 0;
inline constexpr int kPanelOpacityMax = 100;

/** @brief 把任意取值收敛到合法的按分区不透明度。 */
constexpr int NormalizePanelOpacity(int value) noexcept
{
    return std::clamp(value, kPanelOpacityFollow, kPanelOpacityMax);
}

/**
 * @brief 计算最终生效的面板不透明度。
 *
 * @param zonePercent    按分区覆盖值；0 表示跟随配色。
 * @param accentAlpha    该配色自带的 panelAlpha。
 * @param globalOpacity  zone-style.json 的 panel.opacity 全局系数。
 */
constexpr float ResolvePanelAlpha(int zonePercent, float accentAlpha,
    float globalOpacity) noexcept
{
    if (zonePercent > kPanelOpacityFollow)
    {
        const float percent = static_cast<float>(
            NormalizePanelOpacity(zonePercent));
        return std::clamp(percent / 100.0f, 0.0f, 1.0f);
    }
    const float scaled = accentAlpha * (globalOpacity >= 0.0f
        ? globalOpacity : 1.0f);
    return std::clamp(scaled, 0.0f, 1.0f);
}

/**
 * @brief 标题图标的预设清单。
 *
 * 这些是标准 emoji 字符，由 Segoe UI Emoji 以彩色位图绘制，因此不需要
 * 额外的图标资源文件。索引 0 表示「不显示图标」。
 */
inline constexpr int kGlyphPresetCount = 8;

/** @brief 返回第 index 个预设图标；越界返回空字符串（即不显示）。 */
inline const wchar_t* GlyphPreset(int index) noexcept
{
    // 顺序与右键菜单一致：常用软件、工作文件、正在进行、归档、参考、
    // 娱乐、工具、重要。
    static constexpr const wchar_t* kPresets[kGlyphPresetCount] = {
        L"\U0001F3A8", // 🎨 常用软件
        L"\U0001F4C1", // 📁 工作文件
        L"\U0001F525", // 🔥 正在进行
        L"\U0001F4E6", // 📦 归档
        L"\U0001F4CC", // 📌 参考
        L"\U0001F3AE", // 🎮 娱乐
        L"\U0001F6E0", // 🛠 工具
        L"\u2B50",     // ⭐ 重要
    };
    if (index < 0 || index >= kGlyphPresetCount) return L"";
    return kPresets[index];
}

/** @brief 返回图标在预设清单中的下标；未匹配返回 -1。 */
inline int GlyphPresetIndex(const std::wstring& glyph) noexcept
{
    for (int index = 0; index < kGlyphPresetCount; ++index)
        if (glyph == GlyphPreset(index)) return index;
    return -1;
}

/** @brief 把任意取值收敛到合法标题样式。 */
constexpr int NormalizeTitleStyle(int value) noexcept
{
    return std::clamp(value, 0, kTitleStyleCount - 1);
}

/**
 * @brief 把一个自由摆放的像素矩形钳制在页面工作区内。
 *
 * 与组件自由摆放同一套规则：优先保证整个矩形可见；矩形比工作区还大时
 * 退化为「左上角留在工作区内」，避免用户完全够不到分区。
 *
 * 纯整数接口刻意不用 RECT：本头文件不依赖 Win32，测试可独立链接。
 *
 * @param left/top/right/bottom 待钳制的矩形，就地修改。
 */
inline void ClampRectToWorkArea(int& left, int& top, int& right, int& bottom,
    int workLeft, int workTop, int workRight, int workBottom) noexcept
{
    const int width = right - left;
    const int height = bottom - top;
    if (width <= 0 || height <= 0) return;
    const int areaWidth = workRight - workLeft;
    const int areaHeight = workBottom - workTop;

    if (width <= areaWidth)
        left = std::clamp(left, workLeft, workRight - width);
    else
        left = workLeft;
    if (height <= areaHeight)
        top = std::clamp(top, workTop, workBottom - height);
    else
        top = workTop;

    right = left + width;
    bottom = top + height;
}

/** @brief 自由摆放时的最小尺寸（物理像素），避免被拖成不可见的一条线。 */
inline constexpr int kMinFreeZoneWidth = 60;
inline constexpr int kMinFreeZoneHeight = 40;

/** 标题胶囊的纵向范围（top / bottom，物理像素）。 */
struct PillVerticalSpan
{
    int top = 0;
    int bottom = 0;
};

/**
 * @brief 计算标题胶囊的纵向矩形。
 *
 * 以**面板可见上边缘**为锚点，三档贴靠方式：
 *   2 跨骑（默认）：胶囊纵向中心落在面板上边缘，与参考图一致；
 *   1 完全在面板上方；
 *   0 面板内部（旧行为）。
 *
 * @param panelTop   面板可见上边缘（已含 kPanelInsetCu 内缩）。
 * @param pillHeight 胶囊高度。
 * @param offsetY    额外纵向偏移；正值把胶囊上移。
 * @param placement  贴靠方式，见上。
 * @param pageTop    页面可用上边缘，避免第一行分区把胶囊顶出屏幕。
 */
constexpr PillVerticalSpan PlaceZonePillVertically(int panelTop,
    int pillHeight, int offsetY, int placement, int pageTop) noexcept
{
    const int height = pillHeight > 0 ? pillHeight : 1;
    int top = 0;
    if (placement >= 2)
        top = panelTop - height / 2 - offsetY;
    else if (placement == 1)
        top = panelTop - height - offsetY;
    else
        top = panelTop + offsetY;
    if (top < pageTop) top = pageTop;
    return PillVerticalSpan{ top, top + height };
}

/**
 * @brief 胶囊跨骑面板时，压进面板的那部分高度。
 *
 * 用于绘制与命中测试：跨骑模式下胶囊有一半落在面板内侧。
 */
constexpr int PillOverlapIntoPanel(const PillVerticalSpan& pill,
    int panelTop) noexcept
{
    if (pill.bottom <= panelTop) return 0;
    const int overlap = pill.bottom - panelTop;
    const int height = pill.bottom - pill.top;
    return overlap < height ? overlap : height;
}

/**
 * @brief 把跨度和起点一起收进页面范围。
 *
 * 跨度先夹到页面行列数以内，再把起点夹到剩余空间以内，保证
 * column + spanColumns <= pageColumns 恒成立。页面尺寸非法时退化为 1×1。
 */
inline void ClampToPage(int& column, int& row, int& spanColumns,
    int& spanRows, int pageColumns, int pageRows) noexcept
{
    const int columns = std::max(1, pageColumns);
    const int rows = std::max(1, pageRows);
    spanColumns = std::clamp(spanColumns, 1, columns);
    spanRows = std::clamp(spanRows, 1, rows);
    column = std::clamp(column, 0, columns - spanColumns);
    row = std::clamp(row, 0, rows - spanRows);
}

/**
 * @brief 按网格位移移动分区，保持跨度不变并限制在页面内。
 */
inline void MoveBy(int& column, int& row, int deltaColumns, int deltaRows,
    int spanColumns, int spanRows, int pageColumns, int pageRows) noexcept
{
    column += deltaColumns;
    row += deltaRows;
    ClampToPage(column, row, spanColumns, spanRows, pageColumns, pageRows);
}

/**
 * @brief 拖动右下角手柄时计算新的跨度与起点。
 *
 * 起点固定，只调整跨度；跨度最小为 1×1，最大到页面边界。负向收缩到
 * 1 后继续拖动不会把起点反向移动，避免手柄与指针脱节。
 */
inline void ResizeFromBottomRight(int& column, int& row,
    int& spanColumns, int& spanRows, int deltaColumns, int deltaRows,
    int pageColumns, int pageRows) noexcept
{
    const int columns = std::max(1, pageColumns);
    const int rows = std::max(1, pageRows);
    column = std::clamp(column, 0, columns - 1);
    row = std::clamp(row, 0, rows - 1);
    spanColumns = std::clamp(
        spanColumns + deltaColumns, 1, columns - column);
    spanRows = std::clamp(
        spanRows + deltaRows, 1, rows - row);
}

/**
 * @brief 新建分区的默认跨度：不超过页面剩余空间，页面很小时取 1。
 */
inline void DefaultSpanForPage(int& spanColumns, int& spanRows,
    int pageColumns, int pageRows) noexcept
{
    spanColumns = std::clamp(kDefaultSpanColumns, 1, std::max(1, pageColumns));
    spanRows = std::clamp(kDefaultSpanRows, 1, std::max(1, pageRows));
}

/**
 * @brief 判断给定整格是否落在分区跨度内（用于指针所在的格）。
 */
constexpr bool ContainsCell(int zoneColumn, int zoneRow, int zoneSpanColumns,
    int zoneSpanRows, int column, int row) noexcept
{
    return column >= zoneColumn && column < zoneColumn + zoneSpanColumns &&
        row >= zoneRow && row < zoneRow + zoneSpanRows;
}

/**
 * @brief 判断一个像素矩形是否完全落在分区面板矩形之内（归属判定）。
 *
 * 归属按肉眼可见的结果判定：图标整体被面板覆盖才算归属，跨在面板边缘
 * 上的不算。使用像素矩形而非网格格，是因为分区可以自由摆放，面板未必
 * 与它所在的网格格重合；只有和用户看到的框一致，「拖进分区」才算真正
 * 加入。跨在边缘上时不算归属，拖出去也就自然脱离，不需要解绑动作。
 */
constexpr bool RectFitsWithin(int itemLeft, int itemTop, int itemRight,
    int itemBottom, int zoneLeft, int zoneTop, int zoneRight,
    int zoneBottom) noexcept
{
    if (itemRight <= itemLeft || itemBottom <= itemTop) return false;
    if (zoneRight <= zoneLeft || zoneBottom <= zoneTop) return false;
    return itemLeft >= zoneLeft && itemTop >= zoneTop &&
        itemRight <= zoneRight && itemBottom <= zoneBottom;
}

/**
 * @brief 把一组图标整体平移后仍留在页面内所需的最大像素位移。
 *
 * 分区拖动时成员图标跟着像素平移。面板本身由 ClampRectToWorkArea 夹在
 * 工作区内，图标则必须留在页面网格范围内；两者取更严格的边界，才不会
 * 出现「框停住了、图标还在走」或者「图标被推出屏幕」。
 *
 * @param offset 期望位移（正为右下）。
 * @param minLeft 成员矩形左边缘的最小值（即当前允许的最左位置）。
 * @param maxRight 成员矩形右边缘的最大值。
 * @param minTop / maxBottom 纵向的对应边界。
 * @param zoneLeft/... 成员矩形的当前包围盒。
 */
constexpr int ClampShiftToRange(int offset, int currentMin, int currentMax,
    int allowedMin, int allowedMax) noexcept
{
    const int lower = allowedMin - currentMin;
    const int upper = allowedMax - currentMax;
    if (lower > upper) return 0;
    if (offset < lower) return lower;
    if (offset > upper) return upper;
    return offset;
}

/**
 * @brief 把分区内格子的线性索引换算为相对行列。
 *
 * 索引顺序与桌面槽位一致：列优先（先铺满一列再进下一列），
 * 因此分区内的排列顺序与图标在页面上的读取顺序一致。
 */
constexpr void ZoneLocalCell(int index, int zoneSpanRows, int& localColumn,
    int& localRow) noexcept
{
    const int rows = zoneSpanRows > 0 ? zoneSpanRows : 1;
    const int clamped = index > 0 ? index : 0;
    localColumn = clamped / rows;
    localRow = clamped % rows;
}

/**
 * @brief 把一个相对行列换算为分区内的线性索引（列优先）。
 */
constexpr int ZoneLocalIndex(int localColumn, int localRow,
    int zoneSpanRows) noexcept
{
    const int rows = zoneSpanRows > 0 ? zoneSpanRows : 1;
    return localColumn * rows + localRow;
}

/**
 * @brief 把物品按顺序紧凑地压进分区左上角。
 *
 * 用于「整理分区内图标」：物品保持原有读取顺序，逐个寻找分区内第一个
 * 不与已放置物品或阻塞格冲突的位置；遇到放不下的物品即停止，后续物品
 * 保持原位不动（不把放不下的物品悄悄挤到分区外）。
 *
 * @param zoneSpanColumns  分区列数。
 * @param zoneSpanRows     分区行数。
 * @param blocked          可选的阻塞表，长度 zoneSpanColumns*zoneSpanRows，
 *                         列优先索引，非 0 表示该格已被组件等占用。可为空。
 * @param itemSpanColumns  各物品的列跨度。
 * @param itemSpanRows     各物品的行跨度。
 * @param itemCount        物品数量。
 * @param outColumns       输出的分区内相对列。
 * @param outRows          输出的分区内相对行。
 * @return 成功放置的物品数量；这些结果写入 outColumns/outRows 的前 N 项。
 */
inline std::size_t CompactIntoZone(int zoneSpanColumns, int zoneSpanRows,
    const std::uint8_t* blocked, const int* itemSpanColumns,
    const int* itemSpanRows, std::size_t itemCount, int* outColumns,
    int* outRows) noexcept
{
    const int columns = std::max(1, zoneSpanColumns);
    const int rows = std::max(1, zoneSpanRows);
    if (itemCount == 0 || itemSpanColumns == nullptr ||
        itemSpanRows == nullptr || outColumns == nullptr || outRows == nullptr)
        return 0;

    std::size_t placed = 0;
    for (std::size_t i = 0; i < itemCount; ++i)
    {
        const int width = std::clamp(itemSpanColumns[i], 1, columns);
        const int height = std::clamp(itemSpanRows[i], 1, rows);
        bool found = false;
        for (int column = 0; column + width <= columns && !found; ++column)
        {
            for (int row = 0; row + height <= rows && !found; ++row)
            {
                bool usable = true;
                for (int c = column; c < column + width && usable; ++c)
                {
                    for (int r = row; r < row + height && usable; ++r)
                    {
                        if (blocked != nullptr &&
                            blocked[ZoneLocalIndex(c, r, rows)] != 0)
                            usable = false;
                    }
                }
                for (std::size_t j = 0; j < placed && usable; ++j)
                {
                    const int otherWidth =
                        std::clamp(itemSpanColumns[j], 1, columns);
                    const int otherHeight =
                        std::clamp(itemSpanRows[j], 1, rows);
                    const bool overlap =
                        column < outColumns[j] + otherWidth &&
                        outColumns[j] < column + width &&
                        row < outRows[j] + otherHeight &&
                        outRows[j] < row + height;
                    if (overlap) usable = false;
                }
                if (usable)
                {
                    outColumns[placed] = column;
                    outRows[placed] = row;
                    ++placed;
                    found = true;
                }
            }
        }
        // 放不下的物品到此为止，保持原位，避免把剩余物品排到分区外。
        if (!found) break;
    }
    return placed;
}

/** @brief 判断某页的分区是否应按当前页显示：页面 ID 必须一致且非空。 */
inline bool BelongsToPage(const wchar_t* zonePageId,
    const wchar_t* pageId) noexcept
{
    if (zonePageId == nullptr || pageId == nullptr ||
        zonePageId[0] == L'\0' || pageId[0] == L'\0')
        return false;
    while (*zonePageId != L'\0' && *pageId != L'\0')
    {
        if (*zonePageId != *pageId) return false;
        ++zonePageId;
        ++pageId;
    }
    return *zonePageId == L'\0' && *pageId == L'\0';
}

} // namespace snowdesktop::zone_rules
