#pragma once

#include <algorithm>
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
/** 分区材质：0 跟随全局个性化，1 浅色磨砂，2 深色磨砂，3 纯色。 */
inline constexpr int kMaterialCount = 4;
/** 标题样式：0 胶囊，1 纯文字，2 无标题。 */
inline constexpr int kTitleStyleCount = 3;
/** 新建分区时的默认跨度（列、行）。 */
inline constexpr int kDefaultSpanColumns = 4;
inline constexpr int kDefaultSpanRows = 4;

/** @brief 把任意取值收敛到合法材质编号。 */
constexpr int NormalizeMaterial(int value) noexcept
{
    return std::clamp(value, 0, kMaterialCount - 1);
}

/** @brief 把任意取值收敛到合法标题样式。 */
constexpr int NormalizeTitleStyle(int value) noexcept
{
    return std::clamp(value, 0, kTitleStyleCount - 1);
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
