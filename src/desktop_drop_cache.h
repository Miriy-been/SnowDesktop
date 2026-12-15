#pragma once

#include "types.h"

#include <algorithm>
#include <cstdint>
#include <optional>

namespace snowdesktop::desktop_drop_cache
{

struct SearchDirection
{
    int column = 1;
    int row = 0;

    bool operator==(const SearchDirection&) const = default;
};

inline SearchDirection ResolveSearchDirection(
    long long dx, long long dy) noexcept
{
    const long long absDx = dx < 0 ? -dx : dx;
    const long long absDy = dy < 0 ? -dy : dy;
    if (absDx >= absDy)
        return { dx >= 0 ? 1 : -1, 0 };
    return { 0, dy >= 0 ? 1 : -1 };
}

inline bool SameCell(
    const GridCell& left,
    const GridCell& right) noexcept
{
    return left.pageId == right.pageId &&
        left.column == right.column &&
        left.row == right.row;
}

// 桌面内部拖拽已真正开始（超过 3px 起拖阈值）时，若吸附结果仍是起拖格，
// 至少按主拖拽方向前进一格。中心吸附要跨过半格才换格，小幅向下拖动因此
// 会落回原格并显示为回弹；上下左右统一按位移方向前进一格。
inline GridCell ResolveDesktopDragCell(
    const GridCell& target,
    const GridCell& origin,
    int dx, int dy,
    int columns, int rows,
    int dragThreshold = 3) noexcept
{
    if (origin.pageId.empty() || columns <= 0 || rows <= 0 ||
        !SameCell(target, origin))
        return target;
    if (dx <= dragThreshold && dx >= -dragThreshold &&
        dy <= dragThreshold && dy >= -dragThreshold)
        return target;

    const SearchDirection direction =
        ResolveSearchDirection(dx, dy);
    GridCell moved = origin;
    moved.column = std::min(
        std::max(origin.column + direction.column, 0), columns - 1);
    moved.row = std::min(
        std::max(origin.row + direction.row, 0), rows - 1);
    return moved;
}

struct BestCellKey
{
    GridCell requested;
    SearchDirection direction;
    std::uint64_t staticSceneRevision = 0;
};

inline bool SameKey(
    const BestCellKey& left,
    const BestCellKey& right) noexcept
{
    return SameCell(left.requested, right.requested) &&
        left.direction == right.direction &&
        left.staticSceneRevision == right.staticSceneRevision;
}

class BestCellEntry
{
public:
    bool TryGet(
        bool dragActive,
        const BestCellKey& key,
        GridCell& value) const
    {
        if (!dragActive || !key_ ||
            !SameKey(*key_, key))
            return false;
        value = value_;
        return true;
    }

    void Store(
        bool dragActive,
        const BestCellKey& key,
        const GridCell& value)
    {
        if (!dragActive)
            return;
        key_ = key;
        value_ = value;
    }

    void Clear()
    {
        key_.reset();
        value_ = {};
    }

private:
    std::optional<BestCellKey> key_;
    GridCell value_;
};

} // namespace snowdesktop::desktop_drop_cache
