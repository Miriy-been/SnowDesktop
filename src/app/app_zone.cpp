#include "app.h"
#include "grid_geometry.h"
#include "../utils.h"
#include "../zone_style_tokens.h"
#include "../data_paths.h"

#include <functional>

// Page zones: translucent panels that sit below desktop icons and above the
// wallpaper. Zones never own icon slots and never accept drops; they only
// carry a panel, a title pill and a resize handle.
//
// All visual numbers come from zone_style_tokens so the look can be tuned by
// editing data/zone-style.json without recompiling.

namespace
{
constexpr float kZoneInsetCu = snowdesktop::zone_style::kPanelInsetCu;
constexpr float kZoneHandleCu = snowdesktop::zone_style::kResizeHandleCu;
/** 缩放小圆点直径（CU），与组件 chrome 的缩放点视觉重量一致。 */
constexpr float kZoneResizeDotCu = 10.0f;
/** 无标题分区的顶部移动抓取带高度（CU）。 */
constexpr float kZoneMoveBandCu = 10.0f;
}

std::wstring DesktopApp::GenerateZoneId() const
{
    // Zone ids survive page renumbering, so derive them from a monotonic
    // counter that skips every id already present instead of page ids.
    std::uint64_t serial = zones_.size() + 1;
    for (;;)
    {
        const std::wstring candidate = L"zone:" + std::to_wstring(serial);
        if (std::none_of(zones_.begin(), zones_.end(),
                [&](const DesktopZone& zone) { return zone.id == candidate; }))
            return candidate;
        ++serial;
    }
}

/**
 * @brief 测量标题图标实际需要的宽度（物理像素）。
 *
 * emoji 的实际推进宽度通常大于 glyphSize 指定的字号，固定按字号分配绘制
 * 矩形会把图标右侧裁掉。这里用真实的文字布局测量，并至少保留字号宽度。
 */
int DesktopApp::MeasureZoneGlyphWidth(const std::wstring& glyph,
    float scale) const
{
    const auto& title = snowdesktop::zone_style::Current().title;
    if (glyph.empty() || title.glyphSize <= 0.0f) return 0;
    const int nominal = std::max(1, static_cast<int>(
        std::lround(title.glyphSize * scale)));
    IDWriteTextFormat* format = GetZoneGlyphTextFormat();
    if (!format || !dwriteFactory_) return nominal;
    ComPtr<IDWriteTextLayout> measure;
    if (FAILED(dwriteFactory_->CreateTextLayout(
            glyph.c_str(), static_cast<UINT32>(glyph.size()), format,
            400.0f, 400.0f, &measure)) || !measure)
        return nominal;
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(measure->GetMetrics(&metrics))) return nominal;
    const int measured = static_cast<int>(std::ceil(
        metrics.widthIncludingTrailingWhitespace > 0.0f
            ? metrics.widthIncludingTrailingWhitespace
            : metrics.width));
    return std::max(nominal, measured);
}

/**
 * @brief 测量一组文字的单个行盒高度（物理像素）。
 *
 * 胶囊里图标与文字使用两种不同字体（Segoe UI Emoji 与 Segoe UI），它们的
 * 行高并不相同。若两者都直接把整条胶囊当作绘制矩形并居中，各自的行盒会
 * 按自己的行高在矩形内居中，导致视觉重心错位、看起来没有对齐。测出真实
 * 行高后，才能让两者共用同一条中心线。
 *
 * @return 行盒高度；测量失败时返回 0，由调用方退回整条胶囊高度。
 */
int DesktopApp::MeasureZoneTextLineHeight(const std::wstring& sample,
    IDWriteTextFormat* format) const
{
    if (!format || !dwriteFactory_) return 0;
    const std::wstring probe = sample.empty() ? std::wstring(L"Ag") : sample;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwriteFactory_->CreateTextLayout(
            probe.c_str(), static_cast<UINT32>(probe.size()), format,
            400.0f, 400.0f, &layout)) || !layout)
        return 0;
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics))) return 0;
    const float height = metrics.height;
    if (!(height > 0.0f)) return 0;
    return static_cast<int>(std::ceil(height));
}

RECT DesktopApp::GetZoneTitleRect(const DesktopZone& zone) const
{
    if (IsRectEmptyRect(zone.bounds)) return {};
    const GridPage* page = FindGridPage(gridPages_, zone.pageId);
    const float scale = page ? GetGridPageCuScale(*page) : 1.0f;
    const auto& title = snowdesktop::zone_style::Current().title;
    const int padX = std::max(1, static_cast<int>(
        std::lround(title.paddingX * scale)));
    const int height = std::max(1, static_cast<int>(
        std::lround(title.height * scale)));
    const int inset = std::max(0, static_cast<int>(
        std::lround(kZoneInsetCu * scale)));
    // offsetY may be negative so the pill can be nudged toward the panel edge.
    const int offsetY = static_cast<int>(
        std::lround(title.offsetY * scale));
    const int offsetX = static_cast<int>(
        std::lround(title.offsetX * scale));

    IDWriteTextFormat* format = GetZoneTitleTextFormat();
    float textWidth = 0.0f;
    if (format && dwriteFactory_ && !zone.title.empty())
    {
        ComPtr<IDWriteTextLayout> measure;
        if (SUCCEEDED(dwriteFactory_->CreateTextLayout(
                zone.title.c_str(),
                static_cast<UINT32>(zone.title.size()), format,
                1000.0f, 200.0f, &measure)) && measure)
        {
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(measure->GetMetrics(&metrics)))
                textWidth = metrics.width;
        }
    }

    // The pill must be wide enough for glyph + gap + text, otherwise the glyph
    // would be clipped away on short titles.
    int glyphWidth = 0;
    if (!zone.glyph.empty() && title.glyphSize > 0.0f)
    {
        glyphWidth = MeasureZoneGlyphWidth(zone.glyph, scale);
        if (!zone.title.empty())
            glyphWidth += std::max(0, static_cast<int>(
                std::lround(title.glyphGap * scale)));
    }

    const int width = std::max(
        height,
        padX * 2 + glyphWidth + static_cast<int>(std::lround(textWidth)));
    const int left = zone.bounds.left + inset + offsetX;
    // Anchor on the panel's visible top edge (bounds.top + inset) and straddle
    // it by default, matching the reference design. The pill is drawn above the
    // icon layer (DrawZones runs before icons), so a straddling pill sits on the
    // panel edge rather than covering an icon.
    const int panelTop = static_cast<int>(zone.bounds.top) + inset;
    const int pageTop = page ? static_cast<int>(page->bounds.top) : 0;
    const auto pill = snowdesktop::zone_rules::PlaceZonePillVertically(
        panelTop, height, offsetY, title.placement, pageTop);
    return MakeRect(left, pill.top, left + width, pill.bottom);
}

IDWriteTextFormat* DesktopApp::GetZoneTitleTextFormat() const
{
    const auto& title = snowdesktop::zone_style::Current().title;
    const float size = std::max(8.0f, title.fontSize);
    const int key = static_cast<int>(std::lround(size * 10.0f));
    if (auto found = zoneTitleTextFormats_.find(key);
        found != zoneTitleTextFormats_.end() && found->second)
    {
        return found->second.Get();
    }
    if (!dwriteFactory_)
        return componentListTextFormat_.Get();

    ComPtr<IDWriteTextFormat> format;
    if (FAILED(dwriteFactory_->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            size, L"", &format)) || !format)
    {
        return componentListTextFormat_.Get();
    }
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    auto [position, inserted] =
        zoneTitleTextFormats_.emplace(key, std::move(format));
    return position->second.Get();
}

IDWriteTextFormat* DesktopApp::GetZoneGlyphTextFormat() const
{
    const auto& title = snowdesktop::zone_style::Current().title;
    const float size = std::max(8.0f, title.glyphSize);
    const int key = static_cast<int>(std::lround(size * 10.0f));
    if (auto found = zoneGlyphTextFormats_.find(key);
        found != zoneGlyphTextFormats_.end() && found->second)
    {
        return found->second.Get();
    }
    if (!dwriteFactory_)
        return nullptr;

    // The colour-emoji face is a separate family; asking Segoe UI for an emoji
    // yields a monochrome outline fallback instead of the colour bitmap glyph.
    ComPtr<IDWriteTextFormat> format;
    if (FAILED(dwriteFactory_->CreateTextFormat(
            L"Segoe UI Emoji", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            size, L"", &format)) || !format)
    {
        // Older systems may not expose the emoji face; fall back to the normal
        // title face so the title still renders (just without colour).
        if (FAILED(dwriteFactory_->CreateTextFormat(
                L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                size, L"", &format)) || !format)
        {
            return nullptr;
        }
    }
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    auto [position, inserted] =
        zoneGlyphTextFormats_.emplace(key, std::move(format));
    return position->second.Get();
}

/**
 * @brief 解析分区实际使用的配色下标。
 *
 * accent 为 0 表示「未指定」，此时按分区在本页内的次序自动取一套配色，
 * 因此同一页的分区天然互不相同；用户显式选过的配色优先。
 */
std::size_t DesktopApp::ResolveZoneAccentIndex(const DesktopZone& zone) const
{
    const auto& accents = snowdesktop::zone_style::Current().accents;
    const std::size_t maxIndex = accents.size() - 1;
    const int accent = snowdesktop::zone_rules::NormalizeAccent(zone.accent);
    if (snowdesktop::zone_rules::HasAccent(accent))
        return std::min(static_cast<std::size_t>(accent), maxIndex);
    // Auto: count how many zones precede this one on the same page.
    int ordinal = 0;
    for (const auto& other : zones_)
    {
        if (&other == &zone) break;
        if (other.pageId == zone.pageId) ++ordinal;
    }
    return std::min(static_cast<std::size_t>(
        snowdesktop::zone_rules::AutoAccentForOrdinal(ordinal)), maxIndex);
}

void DesktopApp::LayoutZones()
{
    for (auto& zone : zones_)
    {
        zone.bounds = {};
        zone.titleBounds = {};
        const GridPage* page = FindGridPage(gridPages_, zone.pageId);
        if (!page) continue;
        snowdesktop::zone_rules::ClampToPage(
            zone.gridCell.column, zone.gridCell.row,
            zone.gridSpan.columns, zone.gridSpan.rows,
            page->columns, page->rows);
        zone.bounds = GetGridRect(gridPages_, zone.gridCell, zone.gridSpan);
        ApplyZoneFreePlacementTransform(zone, page);
        zone.titleBounds = GetZoneTitleRect(zone);
    }
    RefreshZoneMembership();
}

/**
 * @brief 把自由摆放的像素偏移与尺寸叠加到分区矩形上。
 *
 * 与组件自由摆放同一套语义：`bounds = 网格位 + freeOffset`，`freeWidth` /
 * `freeHeight` 大于 0 时覆盖网格跨度派生的尺寸。分区始终按自由摆放处理，
 * 不再有开关；旧数据 offsets 为 0，叠加后仍等于网格矩形，可直接拖动。
 * 页面未显示时空矩形直接返回，避免把分区渲染到别的页面上。
 */
void DesktopApp::ApplyZoneFreePlacementTransform(DesktopZone& zone,
    const GridPage* page) const
{
    if (IsRectEmptyRect(zone.bounds)) return;
    zone.bounds.left += zone.freeOffsetX;
    zone.bounds.right += zone.freeOffsetX;
    zone.bounds.top += zone.freeOffsetY;
    zone.bounds.bottom += zone.freeOffsetY;
    if (zone.freeWidth > 0)
        zone.bounds.right = zone.bounds.left + zone.freeWidth;
    if (zone.freeHeight > 0)
        zone.bounds.bottom = zone.bounds.top + zone.freeHeight;
    if (page)
    {
        int left = static_cast<int>(zone.bounds.left);
        int top = static_cast<int>(zone.bounds.top);
        int right = static_cast<int>(zone.bounds.right);
        int bottom = static_cast<int>(zone.bounds.bottom);
        snowdesktop::zone_rules::ClampRectToWorkArea(left, top, right, bottom,
            static_cast<int>(page->workArea.left),
            static_cast<int>(page->workArea.top),
            static_cast<int>(page->workArea.right),
            static_cast<int>(page->workArea.bottom));
        zone.bounds = MakeRect(left, top, right, bottom);
    }
}

/**
 * @brief 重新推导每个桌面图标的分区归属。
 *
 * 归属是几何关系的派生结果，不作为独立状态保存：图标整体落在某分区
 * 矩形内即归属该分区，否则清空。因此拖动、缩放分区、删除分区都会在
 * 下一次布局时自动得到正确归属，不需要额外的解绑动作。
 *
 * 分区可以互相重叠。重叠时取面积最小的那个，让「小分区套在大分区里」
 * 的用法表现符合直觉。
 */
RECT DesktopApp::GetItemBaseRect(const DesktopItem& item) const
{
    RECT rect = GetGridRect(gridPages_, item.gridCell, item.gridSpan);
    if (IsRectEmptyRect(rect)) return rect;
    rect.left += item.freeOffsetX;
    rect.right += item.freeOffsetX;
    rect.top += item.freeOffsetY;
    rect.bottom += item.freeOffsetY;
    return rect;
}

void DesktopApp::ResetItemPixelOffset(DesktopItem& item) const
{
    if (item.freeOffsetX == 0 && item.freeOffsetY == 0) return;
    item.freeOffsetX = 0;
    item.freeOffsetY = 0;
    item.bounds = GetGridRect(gridPages_, item.gridCell, item.gridSpan);
    ApplyItemFreePlacementTransform(item);
}

void DesktopApp::ApplyItemFreePlacementTransform(DesktopItem& item) const
{
    if (IsRectEmptyRect(item.bounds)) return;
    item.bounds.left += item.freeOffsetX;
    item.bounds.right += item.freeOffsetX;
    item.bounds.top += item.freeOffsetY + item.zoneInsetY;
    item.bounds.bottom += item.freeOffsetY + item.zoneInsetY;
}

void DesktopApp::ApplyZoneContentInset()
{
    // The pill straddles the panel's top edge by default, so its lower half
    // sits inside the panel. Without this pass the first row of icons would be
    // pushed against (or under) the pill and the title would look glued to the
    // content. Members are pushed down to "pill bottom + contentGap"; the offset
    // is derived fresh on every layout, so an icon that leaves the zone falls
    // straight back onto its own grid cell.
    for (auto& item : items_)
    {
        int inset = 0;
        if (!item.name.empty() && !item.zoneId.empty())
            inset = ComputeZoneContentInset(item);
        item.zoneInsetY = inset;
        // Always rebuild the visible rect from the offset-only base. That
        // makes this pass idempotent no matter how many times a layout runs
        // and keeps the inset from feeding back into membership.
        RECT base = GetItemBaseRect(item);
        if (IsRectEmptyRect(base)) continue;
        item.bounds = base;
        item.bounds.top += inset;
        item.bounds.bottom += inset;
    }
}

int DesktopApp::ComputeZoneContentInset(const DesktopItem& item) const
{
    const auto& titleToken = snowdesktop::zone_style::Current().title;
    const auto zone = std::find_if(zones_.begin(), zones_.end(),
        [&](const DesktopZone& candidate) {
            return candidate.id == item.zoneId;
        });
    if (zone == zones_.end() || zone->titleStyle == 2 ||
        IsRectEmptyRect(zone->titleBounds))
        return 0;
    const GridPage* page = FindGridPage(gridPages_, zone->pageId);
    const float scale = page ? GetGridPageCuScale(*page) : 1.0f;
    const int gap = std::max(0, static_cast<int>(
        std::lround(titleToken.contentGap * scale)));
    const RECT base = GetItemBaseRect(item);
    const int contentTop = static_cast<int>(zone->titleBounds.bottom) + gap;
    int inset = contentTop - static_cast<int>(base.top);
    if (inset <= 0) return 0;
    // Never push a member out through the bottom edge: a short zone keeps its
    // icons inside even if that means less breathing room under the pill.
    const int room = static_cast<int>(zone->bounds.bottom) -
        static_cast<int>(base.bottom);
    if (room < inset) inset = std::max(0, room);
    return inset;
}

void DesktopApp::RefreshZoneMembership()
{
    for (auto& item : items_)
    {
        item.zoneId.clear();
        if (item.name.empty()) continue;
        if (item.gridCell.pageId.empty()) continue;
        if (IsItemInAnyWidget(item)) continue;
        const RECT base = GetItemBaseRect(item);
        if (IsRectEmptyRect(base)) continue;

        const DesktopZone* owner = nullptr;
        long long ownerArea = 0;
        for (const auto& zone : zones_)
        {
            if (zone.gridCell.pageId != item.gridCell.pageId) continue;
            if (IsRectEmptyRect(zone.bounds)) continue;
            // 按像素矩形判定，和用户看到的框一致：分区可以自由摆放，面板
            // 未必与它所在的网格格重合，按格判定会出现「看着在里面、其实
            // 没有归属」的错位。判定用不含标题让位的基础矩形，否则图标被
            // 下压后可能掉出面板底部，在归属与让位之间来回振荡。
            if (!snowdesktop::zone_rules::RectFitsWithin(
                    static_cast<int>(base.left),
                    static_cast<int>(base.top),
                    static_cast<int>(base.right),
                    static_cast<int>(base.bottom),
                    static_cast<int>(zone.bounds.left),
                    static_cast<int>(zone.bounds.top),
                    static_cast<int>(zone.bounds.right),
                    static_cast<int>(zone.bounds.bottom)))
                continue;
            const long long area =
                static_cast<long long>(zone.bounds.right - zone.bounds.left) *
                static_cast<long long>(zone.bounds.bottom - zone.bounds.top);
            if (owner == nullptr || area < ownerArea)
            {
                owner = &zone;
                ownerArea = area;
            }
        }
        if (owner != nullptr)
            item.zoneId = owner->id;
        else if (item.freeOffsetX != 0 || item.freeOffsetY != 0)
        {
            // Leaving a zone drops the carry offset: the icon returns to its
            // own grid cell instead of hovering between cells.
            item.freeOffsetX = 0;
            item.freeOffsetY = 0;
        }
    }
    ApplyZoneContentInset();
}

void DesktopApp::CaptureZoneDragMembers(std::size_t zoneIndex)
{
    zoneDragMemberIndexes_.clear();
    zoneDragMemberStartCells_.clear();
    zoneDragMemberStartOffsets_.clear();
    if (zoneIndex >= zones_.size()) return;
    const DesktopZone& zone = zones_[zoneIndex];
    for (std::size_t index = 0; index < items_.size(); ++index)
    {
        const auto& item = items_[index];
        if (item.name.empty() || item.zoneId != zone.id) continue;
        zoneDragMemberIndexes_.push_back(index);
        zoneDragMemberStartCells_.push_back(item.gridCell);
        zoneDragMemberStartOffsets_.push_back(
            POINT{ item.freeOffsetX, item.freeOffsetY });
    }
}

POINT DesktopApp::ShiftZoneMembersBy(std::size_t zoneIndex, int dx, int dy)
{
    if (zoneIndex >= zones_.size()) return POINT{0, 0};
    if (zoneDragMemberIndexes_.empty()) return POINT{0, 0};
    if (zoneDragMemberIndexes_.size() != zoneDragMemberStartCells_.size() ||
        zoneDragMemberIndexes_.size() != zoneDragMemberStartOffsets_.size())
        return POINT{0, 0};
    const GridPage* page = FindGridPage(gridPages_, zones_[zoneIndex].pageId);
    if (!page) return POINT{0, 0};

    // Icons must stay inside the page work area. Clamp the requested shift by
    // the union of the members' start rects so no icon is pushed off screen;
    // the panel is clamped by the same delta, so frame and icons stop together.
    RECT area{};
    bool first = true;
    for (std::size_t i = 0; i < zoneDragMemberIndexes_.size(); ++i)
    {
        const std::size_t itemIndex = zoneDragMemberIndexes_[i];
        if (itemIndex >= items_.size()) return POINT{0, 0};
        RECT rect = GetGridRect(gridPages_, zoneDragMemberStartCells_[i],
            items_[itemIndex].gridSpan);
        rect.left += zoneDragMemberStartOffsets_[i].x;
        rect.right += zoneDragMemberStartOffsets_[i].x;
        const int inset = items_[itemIndex].zoneInsetY;
        rect.top += zoneDragMemberStartOffsets_[i].y + inset;
        rect.bottom += zoneDragMemberStartOffsets_[i].y + inset;
        if (first)
        {
            area = rect;
            first = false;
            continue;
        }
        area.left = std::min(area.left, rect.left);
        area.top = std::min(area.top, rect.top);
        area.right = std::max(area.right, rect.right);
        area.bottom = std::max(area.bottom, rect.bottom);
    }
    if (first) return POINT{0, 0};

    const int shiftX = snowdesktop::zone_rules::ClampShiftToRange(dx,
        static_cast<int>(area.left), static_cast<int>(area.right),
        static_cast<int>(page->workArea.left),
        static_cast<int>(page->workArea.right));
    const int shiftY = snowdesktop::zone_rules::ClampShiftToRange(dy,
        static_cast<int>(area.top), static_cast<int>(area.bottom),
        static_cast<int>(page->workArea.top),
        static_cast<int>(page->workArea.bottom));

    for (std::size_t i = 0; i < zoneDragMemberIndexes_.size(); ++i)
    {
        const std::size_t itemIndex = zoneDragMemberIndexes_[i];
        DesktopItem& item = items_[itemIndex];
        // 网格位保持不动，只改像素偏移：图标仍占原格，收纳、拖放、整理
        // 的既有逻辑不受影响，但画面可以跟着分区一起像素级平移。
        item.gridCell = zoneDragMemberStartCells_[i];
        item.freeOffsetX = zoneDragMemberStartOffsets_[i].x + shiftX;
        item.freeOffsetY = zoneDragMemberStartOffsets_[i].y + shiftY;
        item.bounds = GetGridRect(gridPages_, item.gridCell, item.gridSpan);
        ApplyItemFreePlacementTransform(item);
    }
    return POINT{ shiftX, shiftY };
}

std::size_t DesktopApp::HitTestZone(POINT point, int& part) const
{
    part = 0;
    // Later zones are drawn later, so hit-test from front to back.
    for (std::size_t index = zones_.size(); index > 0; --index)
    {
        const DesktopZone& zone = zones_[index - 1];
        if (IsRectEmptyRect(zone.bounds)) continue;
        const GridPage* page = FindGridPage(gridPages_, zone.pageId);
        const float scale = page ? GetGridPageCuScale(*page) : 1.0f;
        // The resize handle is checked first: it lives in the corner and must
        // win over the panel interior.
        const int handle = std::max(8, static_cast<int>(
            std::lround(kZoneHandleCu * scale)));
        RECT corner = zone.bounds;
        corner.left = std::max(corner.left, corner.right - handle);
        corner.top = std::max(corner.top, corner.bottom - handle);
        if (!zone.locked && PtInRect(&corner, point))
        {
            part = 2;
            return index - 1;
        }
        if (zone.titleStyle != 2 && !IsRectEmptyRect(zone.titleBounds) &&
            PtInRect(&zone.titleBounds, point))
        {
            part = 1;
            return index - 1;
        }
        // A titleless zone has no pill to grab, so keep a thin band along its
        // top edge as the move handle instead of falling through to the menu.
        if (zone.titleStyle == 2)
        {
            const int band = std::max(4, static_cast<int>(
                std::lround(kZoneMoveBandCu * scale)));
            RECT topEdge = zone.bounds;
            topEdge.bottom = std::min(topEdge.bottom, topEdge.top + band);
            if (PtInRect(&topEdge, point))
            {
                part = 1;
                return index - 1;
            }
        }
        // Anywhere else inside the panel: a third part that only the right-click
        // path consumes. Left-button presses still fall through to icons, so the
        // panel stays a visual frame rather than a click blocker.
        if (PtInRect(&zone.bounds, point))
        {
            part = kZoneHitInterior;
            return index - 1;
        }
    }
    return static_cast<std::size_t>(-1);
}

bool DesktopApp::AddZoneAt(GridCell cell, GridSpan span)
{
    const GridPage* page = FindGridPage(gridPages_, cell.pageId);
    if (!page) return false;
    if (span.columns <= 0 || span.rows <= 0)
        snowdesktop::zone_rules::DefaultSpanForPage(
            span.columns, span.rows, page->columns, page->rows);
    DesktopZone zone;
    zone.id = GenerateZoneId();
    zone.pageId = cell.pageId;
    zone.gridCell = cell;
    zone.gridSpan = span;
    // The initial pixel geometry equals the grid rect (zero offsets), so
    // nothing moves until the user drags it.
    zone.title = _LW("zone.default_title");
    snowdesktop::zone_rules::ClampToPage(
        zone.gridCell.column, zone.gridCell.row,
        zone.gridSpan.columns, zone.gridSpan.rows,
        page->columns, page->rows);
    zones_.push_back(std::move(zone));
    LayoutZones();
    SaveLayoutSlots();
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

bool DesktopApp::AddZonePreset(GridCell cell, GridSpan span,
    int accent, int glyphPreset)
{
    if (!AddZoneAt(cell, span)) return false;
    // The preset fills in both the colour identity and the title glyph so the
    // three default layouts match the reference design out of the box.
    const std::size_t index = zones_.size() - 1;
    zones_[index].accent = snowdesktop::zone_rules::NormalizeAccent(accent);
    zones_[index].glyph = snowdesktop::zone_rules::GlyphPreset(glyphPreset);
    zones_[index].titleBounds = GetZoneTitleRect(zones_[index]);
    SaveLayoutSlots();
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
    return true;
}

bool DesktopApp::RemoveZone(std::size_t zoneIndex)
{
    if (zoneIndex >= zones_.size()) return false;
    zones_.erase(zones_.begin() + static_cast<std::ptrdiff_t>(zoneIndex));
    // Icons that were owned by this zone are now unowned; recompute before
    // saving so no stale membership survives in the runtime model.
    RefreshZoneMembership();
    SaveLayoutSlots();
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
    return true;
}

bool DesktopApp::SetZoneTitle(std::size_t zoneIndex,
    const std::wstring& title)
{
    if (zoneIndex >= zones_.size()) return false;
    zones_[zoneIndex].title = title;
    zones_[zoneIndex].titleBounds = GetZoneTitleRect(zones_[zoneIndex]);
    SaveLayoutSlots();
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

bool DesktopApp::SetZoneMaterial(std::size_t zoneIndex, int material)
{
    if (zoneIndex >= zones_.size()) return false;
    zones_[zoneIndex].material =
        snowdesktop::zone_rules::NormalizeMaterial(material);
    SaveLayoutSlots();
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
    return true;
}

bool DesktopApp::SetZoneTitleStyle(std::size_t zoneIndex, int titleStyle)
{
    if (zoneIndex >= zones_.size()) return false;
    zones_[zoneIndex].titleStyle =
        snowdesktop::zone_rules::NormalizeTitleStyle(titleStyle);
    zones_[zoneIndex].titleBounds = GetZoneTitleRect(zones_[zoneIndex]);
    // Title styles place the pill differently, so the content inset must be
    // recomputed before the next paint.
    RefreshZoneMembership();
    SaveLayoutSlots();
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

bool DesktopApp::SetZoneAccent(std::size_t zoneIndex, int accent)
{
    if (zoneIndex >= zones_.size()) return false;
    zones_[zoneIndex].accent = snowdesktop::zone_rules::NormalizeAccent(accent);
    SaveLayoutSlots();
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
    return true;
}

bool DesktopApp::SetZoneGlyph(std::size_t zoneIndex, const std::wstring& glyph)
{
    if (zoneIndex >= zones_.size()) return false;
    zones_[zoneIndex].glyph = glyph;
    // The pill width depends on the glyph, so recompute its cached rectangle.
    zones_[zoneIndex].titleBounds = GetZoneTitleRect(zones_[zoneIndex]);
    SaveLayoutSlots();
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
    return true;
}

bool DesktopApp::SetZonePanelOpacity(std::size_t zoneIndex, int percent)
{
    if (zoneIndex >= zones_.size()) return false;
    zones_[zoneIndex].panelOpacity =
        snowdesktop::zone_rules::NormalizePanelOpacity(percent);
    SaveLayoutSlots();
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
    return true;
}

bool DesktopApp::ToggleZoneLock(std::size_t zoneIndex)
{
    if (zoneIndex >= zones_.size()) return false;
    zones_[zoneIndex].locked = !zones_[zoneIndex].locked;
    SaveLayoutSlots();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

/**
 * @brief 把归属该分区的图标紧凑排列到分区左上角。
 *
 * 顺序沿用图标在原页面上的读取顺序（slot），因此整理结果是可预期的。
 * 分区内被组件占用的格子会被跳过；放不下的图标保持原位，不会被挤到
 * 分区外，也不会覆盖其它图标。
 */
bool DesktopApp::CompactZoneItems(std::size_t zoneIndex)
{
    if (zoneIndex >= zones_.size()) return false;
    const DesktopZone& zone = zones_[zoneIndex];
    const GridPage* page = FindGridPage(gridPages_, zone.pageId);
    if (!page) return false;

    const int zoneColumns = std::max(1, zone.gridSpan.columns);
    const int zoneRows = std::max(1, zone.gridSpan.rows);
    const int rows = zoneRows;

    // Blocked cells: widgets overlapping this zone are immovable, so icons must
    // flow around them instead of being placed on top. A widget may stick out
    // past the zone edge; only its overlapping part blocks, and the clamping
    // below keeps those cells inside the blocked table.
    std::vector<std::uint8_t> blocked(
        static_cast<std::size_t>(zoneColumns) * static_cast<std::size_t>(rows),
        0);
    for (const auto& widget : widgets_)
    {
        if (!WidgetOccupiesGridSlots(widget)) continue;
        if (widget.gridCell.pageId != zone.pageId) continue;
        const int firstColumn = std::max(widget.gridCell.column,
            zone.gridCell.column);
        const int lastColumn = std::min(
            widget.gridCell.column + widget.gridSpan.columns,
            zone.gridCell.column + zoneColumns);
        const int firstRow = std::max(widget.gridCell.row, zone.gridCell.row);
        const int lastRow = std::min(
            widget.gridCell.row + widget.gridSpan.rows,
            zone.gridCell.row + rows);
        for (int column = firstColumn; column < lastColumn; ++column)
            for (int row = firstRow; row < lastRow; ++row)
            {
                blocked[static_cast<std::size_t>(
                    snowdesktop::zone_rules::ZoneLocalIndex(
                        column - zone.gridCell.column,
                        row - zone.gridCell.row, rows))] = 1;
            }
    }

    std::vector<std::size_t> members;
    for (std::size_t i = 0; i < items_.size(); ++i)
    {
        const auto& item = items_[i];
        if (item.name.empty() || item.zoneId != zone.id) continue;
        members.push_back(i);
    }
    if (members.empty()) return false;
    std::sort(members.begin(), members.end(),
        [this](std::size_t a, std::size_t b) {
            return items_[a].slot < items_[b].slot;
        });

    // Icons that merely overlap the zone edge are not members and stay put, so
    // their cells must block the packing too; otherwise a moved icon could land
    // on top of them.
    for (const auto& item : items_)
    {
        if (item.name.empty()) continue;
        if (item.gridCell.pageId != zone.pageId) continue;
        if (item.zoneId == zone.id) continue;
        if (IsItemInAnyWidget(item)) continue;
        const int firstColumn = std::max(item.gridCell.column,
            zone.gridCell.column);
        const int lastColumn = std::min(
            item.gridCell.column + std::max(1, item.gridSpan.columns),
            zone.gridCell.column + zoneColumns);
        const int firstRow = std::max(item.gridCell.row, zone.gridCell.row);
        const int lastRow = std::min(
            item.gridCell.row + std::max(1, item.gridSpan.rows),
            zone.gridCell.row + rows);
        for (int column = firstColumn; column < lastColumn; ++column)
            for (int row = firstRow; row < lastRow; ++row)
                blocked[static_cast<std::size_t>(
                    snowdesktop::zone_rules::ZoneLocalIndex(
                        column - zone.gridCell.column,
                        row - zone.gridCell.row, rows))] = 1;
    }

    std::vector<int> spanColumns(members.size());
    std::vector<int> spanRows(members.size());
    std::vector<int> outColumns(members.size(), 0);
    std::vector<int> outRows(members.size(), 0);
    for (std::size_t i = 0; i < members.size(); ++i)
    {
        spanColumns[i] = std::max(1, items_[members[i]].gridSpan.columns);
        spanRows[i] = std::max(1, items_[members[i]].gridSpan.rows);
    }

    // Members that do not fit keep their original cell. Those cells must then
    // block the packing, otherwise a packed icon could be moved onto a cell
    // still held by an icon that never moved, producing an overlap. Pin the
    // overflow and repack until the result is provably conflict-free.
    std::vector<std::uint8_t> packingBlocked = blocked;
    std::size_t placed = 0;
    bool converged = false;
    for (std::size_t guard = 0; guard <= members.size() + 1; ++guard)
    {
        placed = snowdesktop::zone_rules::CompactIntoZone(
            zoneColumns, zoneRows,
            packingBlocked.empty() ? nullptr : packingBlocked.data(),
            spanColumns.data(), spanRows.data(), members.size(),
            outColumns.data(), outRows.data());
        if (placed == members.size())
        {
            converged = true;
            break;
        }
        // Pin the current cell of every member that could not be placed.
        bool pinnedSomething = false;
        for (std::size_t i = placed; i < members.size(); ++i)
        {
            const auto& item = items_[members[i]];
            for (int column = 0; column < std::max(1, spanColumns[i]); ++column)
                for (int row = 0; row < std::max(1, spanRows[i]); ++row)
                {
                    const int zoneColumn =
                        item.gridCell.column - zone.gridCell.column + column;
                    const int zoneRow =
                        item.gridCell.row - zone.gridCell.row + row;
                    if (zoneColumn < 0 || zoneColumn >= zoneColumns ||
                        zoneRow < 0 || zoneRow >= rows)
                        continue;
                    auto& slot = packingBlocked[static_cast<std::size_t>(
                        snowdesktop::zone_rules::ZoneLocalIndex(
                            zoneColumn, zoneRow, rows))];
                    if (slot == 0)
                    {
                        slot = 1;
                        pinnedSomething = true;
                    }
                }
        }
        // Nothing new to pin means every cell of every unplaced member is
        // already blocked, so no placed member can collide with them.
        if (!pinnedSomething)
        {
            converged = true;
            break;
        }
    }
    // Refuse to apply anything we could not prove overlap-free.
    if (!converged || placed == 0) return false;

    bool changed = false;
    for (std::size_t i = 0; i < placed; ++i)
    {
        auto& item = items_[members[i]];
        const int column = zone.gridCell.column + outColumns[i];
        const int row = zone.gridCell.row + outRows[i];
        if (item.gridCell.column == column && item.gridCell.row == row)
            continue;
        item.gridCell.column = column;
        item.gridCell.row = row;
        item.slot = SlotFromCell(gridPages_, item.gridCell);
        changed = true;
    }
    if (!changed) return false;

    LayoutItems();
    SaveLayoutSlots();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
    return true;
}

void DesktopApp::ReloadZoneStyleTokens()
{
    std::string error;
    if (!snowdesktop::zone_style::Reload(
            snowdesktop::zone_style::GetTokensPath(), &error))
    {
        return;
    }
    zoneTitleTextFormats_.clear();
    zoneGlyphTextFormats_.clear();
    LayoutZones();
    InvalidateDragStaticScene();
    if (hwnd_)
        InvalidateRect(hwnd_, nullptr, TRUE);
}

void DesktopApp::InitializeZoneStyleTokens()
{
    // The token module stays free of data-path knowledge so it can be unit
    // tested in isolation; the host injects the resolved data path here.
    snowdesktop::zone_style::ConfigurePath(
        GetDataFilePath(L"zone-style.json"));
    snowdesktop::zone_style::EnsureLoaded();
    zoneStyleWatchInitialized_ = false;
}

void DesktopApp::PollZoneStyleTokens()
{
    const std::wstring path = snowdesktop::zone_style::GetTokensPath();
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
        return;
    const bool changed = !zoneStyleWatchInitialized_ ||
        CompareFileTime(&data.ftLastWriteTime, &zoneStyleLastWrite_) != 0;
    zoneStyleLastWrite_ = data.ftLastWriteTime;
    zoneStyleWatchInitialized_ = true;
    if (!changed) return;
    // First observation only records the stamp; later writes reload.
    static bool hasBaseline = false;
    if (!hasBaseline)
    {
        hasBaseline = true;
        return;
    }
    ReloadZoneStyleTokens();
}

void DesktopApp::DrawZones(ID2D1DeviceContext* ctx, const RECT* updateRect)
{
    if (!ctx || zones_.empty() || desktopIconsHidden_) return;

    const auto& tokens = snowdesktop::zone_style::Current();
    const auto& titleToken = tokens.title;

    auto intersectsUpdate = [&](const RECT& bounds) {
        if (!updateRect) return true;
        RECT intersection{};
        return IntersectRect(&intersection, &bounds, updateRect) != FALSE;
    };

    for (const auto& zone : zones_)
    {
        if (IsRectEmptyRect(zone.bounds)) continue;
        if (!intersectsUpdate(zone.bounds)) continue;

        const GridPage* page = FindGridPage(gridPages_, zone.pageId);
        const float scale = page ? GetGridPageCuScale(*page) : 1.0f;
        const int inset = std::max(0, static_cast<int>(
            std::lround(kZoneInsetCu * scale)));
        RECT frame = zone.bounds;
        InflateRect(&frame, -inset, -inset);
        if (frame.right <= frame.left || frame.bottom <= frame.top) continue;

        const std::size_t materialIndex =
            static_cast<std::size_t>(snowdesktop::zone_rules::NormalizeMaterial(
                zone.material));
        const auto& material = tokens.materials[
            std::min(materialIndex, tokens.materials.size() - 1)];
        // Accent owns colour identity; material owns surface treatment. They
        // are independent so two zones with the same material still read as
        // different areas at a glance. accent 0 means "auto", resolved per page
        // so an untouched layout already shows distinguishable zones.
        const auto& accent = tokens.accents[
            ResolveZoneAccentIndex(zone)];

        // Zones are page-sized panels and never reuse the widget appearance:
        // the component gradient is tuned to darken a small card's bottom bar
        // and turns a full-page surface into a hazy wash. Every number comes
        // from the hot-reloadable token file instead.
        const D2D1_COLOR_F tint = D2D1::ColorF(
            accent.panelR, accent.panelG, accent.panelB, 1.0f);
        // The material's own tint still contributes a little so frost/solid
        // stay distinguishable, but the accent sets the hue and the alpha.
        // Alpha resolution order: explicit per-zone percent, else the accent's
        // own panelAlpha scaled by the global panel.opacity factor. Keeping the
        // two inputs separate means neither silently overwrites the other.
        const float tintAlpha = snowdesktop::zone_rules::ResolvePanelAlpha(
            zone.panelOpacity, accent.panelAlpha, tokens.panel.opacity);
        const float gradientEnd = material.gradientEndAlpha;
        const float blurRadius = material.blurRadius;
        const float cornerRadius = material.cornerRadius;
        const float borderAlpha = std::max(accent.borderAlpha,
            material.borderAlpha * 0.5f);
        // Panel top highlight and drop shadow are intentionally not drawn: the
        // expected design is one even frosted surface with no rim light and no
        // shadow. The token fields stay readable for compatibility but zone
        // rendering never uses them.
        const bool acrylicNoise = material.acrylicNoise;
        // contentTheme is a per-material switch, so it wins over the global
        // light/dark content theme.
        const bool darkText = material.contentTheme == 1;

        const float radius = std::max(0.0f,
            static_cast<float>(std::lround(cornerRadius * scale)));
        const D2D1_ROUNDED_RECT rounded =
            D2D1::RoundedRect(ToD2DRect(frame), radius, radius);

        // 2. Native backdrop blur panel (real wallpaper sampling).
        const std::uintptr_t ownerKey =
            static_cast<std::uintptr_t>(std::hash<std::wstring>{}(zone.id)) | 1u;
        if (blurRadius > 0.0f)
        {
            (void)desktopBackdropCompositor_.AddPanel(
                frame, radius, blurRadius, ownerKey);
        }

        // 3. Tint + vertical gradient overlay.
        if (auto* brush = GetCachedBrush(ctx,
                D2D1::ColorF(tint.r, tint.g, tint.b, tintAlpha)))
        {
            ctx->FillRoundedRectangle(rounded, brush);
        }
        if (gradientEnd > 0.0f)
        {
            const D2D1_GRADIENT_STOP stops[2] = {
                { 0.0f, D2D1::ColorF(tint.r, tint.g, tint.b, 0.0f) },
                { 1.0f, D2D1::ColorF(tint.r, tint.g, tint.b, gradientEnd) },
            };
            ComPtr<ID2D1GradientStopCollection> collection;
            ComPtr<ID2D1LinearGradientBrush> gradient;
            if (SUCCEEDED(ctx->CreateGradientStopCollection(
                    stops, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP,
                    &collection)) &&
                SUCCEEDED(ctx->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(
                        D2D1::Point2F(static_cast<float>(frame.left),
                            static_cast<float>(frame.top)),
                        D2D1::Point2F(static_cast<float>(frame.left),
                            static_cast<float>(frame.bottom))),
                    collection.Get(), &gradient)))
            {
                ctx->FillRoundedRectangle(rounded, gradient.Get());
            }
        }

        // 4. Acrylic grain when the material asks for it.
        if (acrylicNoise)
        {
            POINT screenOrigin{};
            if (hwnd_)
            {
                screenOrigin = { 0, 0 };
                ClientToScreen(hwnd_, &screenOrigin);
            }
            DrawAcrylicNoise(ctx, frame, radius, darkText, screenOrigin);
        }

        // 5. Hairline border, tinted by the accent so adjacent zones separate.
        if (borderAlpha > 0.0f)
        {
            const D2D1_COLOR_F border = D2D1::ColorF(
                accent.borderR, accent.borderG, accent.borderB, borderAlpha);
            if (auto* brush = GetCachedBrush(ctx, border))
                ctx->DrawRoundedRectangle(rounded, brush, 1.0f);
        }

        // 7. Title pill: accent-tinted fill, optional colour glyph, then text.
        if (zone.titleStyle != 2 && (!zone.title.empty() || !zone.glyph.empty()))
        {
            const RECT pill = zone.titleBounds;
            if (zone.titleStyle == 0)
            {
                // The pill straddles the panel edge (placement 2), so its fill
                // composites over two different backdrops: wallpaper above the
                // seam and panel below it. Any translucency therefore reads as a
                // bright top band and a dark bottom band — a fake highlight and a
                // fake drop shadow. Both opacity knobs default to 1.0 so the pill
                // is one flat colour; no decoration is drawn on top of it.
                const D2D1_COLOR_F pillFill = D2D1::ColorF(
                    accent.pillR, accent.pillG, accent.pillB,
                    accent.pillAlpha * titleToken.backgroundAlpha);
                const D2D1_COLOR_F pillBorder = D2D1::ColorF(
                    accent.textR, accent.textG, accent.textB, 0.12f);
                const float pillRadius = static_cast<float>(
                    std::max(2.0, static_cast<double>(pill.bottom - pill.top) *
                        titleToken.cornerRatio));
                DrawD2DRoundedRectangle(ctx, pill, pillRadius,
                    pillFill, pillBorder, 1.0f);
            }
            const D2D1_COLOR_F titleColor = D2D1::ColorF(
                accent.textR, accent.textG, accent.textB,
                titleToken.textAlpha);

            // Lay out glyph + text inside the pill. The glyph is drawn with the
            // colour-emoji font so 🎨📁🔥 keep their own colours instead of
            // turning into monochrome outline glyphs.
            const int padX = std::max(1, static_cast<int>(
                std::lround(titleToken.paddingX * scale)));
            RECT content = pill;
            content.left += padX;
            content.right -= padX;
            if (content.right <= content.left) content.right = content.left + 1;

            // The emoji face and the UI face have different line heights. Giving
            // both the full pill rect makes each centre its own line box, so the
            // glyph and the text sit on different visual centres and look
            // misaligned. Anchor both to the pill's vertical centre instead, each
            // using its own measured line height.
            const int pillCentreY = (content.top + content.bottom) / 2;
            auto centredRow = [&](int rowHeight) {
                const int h = rowHeight > 0
                    ? rowHeight : (content.bottom - content.top);
                const int top = pillCentreY - h / 2;
                return MakeRect(content.left, top, content.right, top + h);
            };

            RECT glyphRect = content;
            if (!zone.glyph.empty() && titleToken.glyphSize > 0.0f)
            {
                // Use the measured advance, not the nominal size: colour emoji
                // are wider than their font size and would otherwise be
                // clipped on the right.
                const int glyphWidth = std::max(1,
                    MeasureZoneGlyphWidth(zone.glyph, scale));
                IDWriteTextFormat* glyphFormat = GetZoneGlyphTextFormat();
                const int glyphLineHeight = MeasureZoneTextLineHeight(
                    zone.glyph, glyphFormat);
                RECT glyphColumn = centredRow(glyphLineHeight);
                glyphColumn.right = std::min(
                    glyphColumn.left + glyphWidth, content.right);
                const int gap = std::max(0, static_cast<int>(
                    std::lround(titleToken.glyphGap * scale)));
                content.left = std::min(
                    glyphColumn.right + gap, content.right);
                glyphRect = glyphColumn;
                if (glyphFormat)
                {
                    DrawD2DTextEllipsis(ctx, zone.glyph, glyphRect,
                        glyphFormat, titleColor,
                        DWRITE_TEXT_ALIGNMENT_CENTER,
                        DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                        /*ellipsis=*/false, /*colorFont=*/true);
                }
            }
            if (!zone.title.empty() && content.right > content.left)
            {
                // Same rule as the glyph: centre the text's own line box on the
                // pill's vertical centre so the two share one centre line.
                IDWriteTextFormat* titleFormat = GetZoneTitleTextFormat();
                RECT textRow = centredRow(MeasureZoneTextLineHeight(
                    zone.title, titleFormat));
                if (zone.titleStyle == 1)
                {
                    RECT shadowRect = textRow;
                    OffsetRect(&shadowRect, 1, 1);
                    DrawD2DTextEllipsis(ctx, zone.title, shadowRect,
                        titleFormat,
                        D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.55f),
                        DWRITE_TEXT_ALIGNMENT_LEADING,
                        DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                }
                DrawD2DTextEllipsis(ctx, zone.title, textRow,
                    titleFormat, titleColor,
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }

        // 8. Resize affordance: same visual language as the widget chrome — a
        // single small rounded dot with a hairline stroke centred inside the
        // corner hit area, instead of a large filled square. Shown on hover so
        // the panel stays clean at rest.
        if (!zone.locked && PtInRect(&zone.bounds, lastMousePoint_))
        {
            const int handle = std::max(8, static_cast<int>(
                std::lround(kZoneHandleCu * scale)));
            RECT corner = zone.bounds;
            corner.left = std::max(corner.left, corner.right - handle);
            corner.top = std::max(corner.top, corner.bottom - handle);
            const int dot = std::max(6, static_cast<int>(
                std::lround(kZoneResizeDotCu * scale)));
            const int centerX = corner.left + (corner.right - corner.left) / 2;
            const int centerY = corner.top + (corner.bottom - corner.top) / 2;
            const RECT dotRect = MakeRect(
                centerX - dot / 2, centerY - dot / 2,
                centerX - dot / 2 + dot, centerY - dot / 2 + dot);
            const D2D1_COLOR_F dotFill = darkText
                ? D2D1::ColorF(0.06f, 0.08f, 0.12f, 0.34f)
                : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.34f);
            const D2D1_COLOR_F dotStroke = darkText
                ? D2D1::ColorF(0.06f, 0.08f, 0.12f, 0.50f)
                : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.50f);
            DrawD2DRoundedRectangle(ctx, dotRect,
                static_cast<float>(dot) / 2.0f, dotFill, dotStroke, 1.0f);
        }
    }
}

ID2D1SolidColorBrush* DesktopApp::GetCachedBrush(
    ID2D1DeviceContext* ctx, const D2D1_COLOR_F& color)
{
    if (!ctx) return nullptr;
    if (ctx != brushCacheContext_ || brushCache_.size() >= 512)
    {
        brushCache_.clear();
        brushCacheContext_ = ctx;
    }
    const std::uint64_t key = D2DColorBrushKey(color);
    auto found = brushCache_.find(key);
    if (found != brushCache_.end() && found->second)
        return found->second.Get();
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(ctx->CreateSolidColorBrush(color, &brush)) || !brush)
        return nullptr;
    auto [position, inserted] =
        brushCache_.emplace(key, std::move(brush));
    return position->second.Get();
}
