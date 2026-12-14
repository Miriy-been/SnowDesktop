#include "app.h"
#include "grid_geometry.h"
#include "../utils.h"
#include "../menu_fluent_glyphs.h"

#include <cstdlib>

// Zone pointer gestures, context menu and rename entry points.

namespace
{
/** @brief 拖动开始前的最小位移（物理像素），避免抖动触发位移。 */
constexpr int kZoneDragThreshold = 4;
}

bool DesktopApp::UpdateZoneGesture(POINT point)
{
    if (!zoneDragActive_) return false;
    const int dx = point.x - zoneDragStartPoint_.x;
    const int dy = point.y - zoneDragStartPoint_.y;
    if (!zoneDragMoved_ &&
        std::abs(dx) < kZoneDragThreshold &&
        std::abs(dy) < kZoneDragThreshold)
    {
        return true;
    }
    zoneDragMoved_ = true;

    const GridPage* page = FindGridPage(gridPages_, zoneDragStartCell_.pageId);
    if (!page) return true;
    if (zoneDragIndex_ >= zones_.size()) return true;

    DesktopZone& zone = zones_[zoneDragIndex_];
    // Zones always move and resize in pixels. The grid cell is kept as the
    // anchor the offsets are expressed against.
    if (zoneDragPart_ == 2)
    {
        const int minWidth = snowdesktop::zone_rules::kMinFreeZoneWidth;
        const int minHeight = snowdesktop::zone_rules::kMinFreeZoneHeight;
        const int width = std::max(minWidth, zoneDragStartFreeWidth_ + dx);
        const int height = std::max(minHeight, zoneDragStartFreeHeight_ + dy);
        zone.freeWidth = width;
        zone.freeHeight = height;
        zone.freeOffsetX = zoneDragStartFreeOffsetX_;
        zone.freeOffsetY = zoneDragStartFreeOffsetY_;
        zone.bounds = GetGridRect(gridPages_, zone.gridCell, zone.gridSpan);
        ApplyZoneFreePlacementTransform(zone, page);
        zone.titleBounds = GetZoneTitleRect(zone);
        InvalidateDragStaticScene();
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }

    // Move: the zone keeps its free pixel placement, and the icons it owns
    // travel with it by the same pixel delta. Icons stay anchored to their grid
    // cells and only gain a pixel offset, so nothing about slot occupancy,
    // dropping or packing changes — the frame and its contents simply move
    // together.
    auto clampToWorkArea = [&](int freeOffsetX, int freeOffsetY, RECT& bounds) {
        bounds = GetGridRect(gridPages_, zone.gridCell, zone.gridSpan);
        bounds.left += freeOffsetX;
        bounds.right += freeOffsetX;
        bounds.top += freeOffsetY;
        bounds.bottom += freeOffsetY;
        if (zoneDragStartFreeWidth_ > 0)
            bounds.right = bounds.left + zoneDragStartFreeWidth_;
        if (zoneDragStartFreeHeight_ > 0)
            bounds.bottom = bounds.top + zoneDragStartFreeHeight_;
        int left = static_cast<int>(bounds.left);
        int top = static_cast<int>(bounds.top);
        int right = static_cast<int>(bounds.right);
        int bottom = static_cast<int>(bounds.bottom);
        snowdesktop::zone_rules::ClampRectToWorkArea(left, top, right, bottom,
            static_cast<int>(page->workArea.left),
            static_cast<int>(page->workArea.top),
            static_cast<int>(page->workArea.right),
            static_cast<int>(page->workArea.bottom));
        bounds = MakeRect(left, top, right, bottom);
    };

    int shiftX = dx;
    int shiftY = dy;
    if (!zoneDragMemberIndexes_.empty())
    {
        const POINT shift = ShiftZoneMembersBy(zoneDragIndex_, dx, dy);
        shiftX = shift.x;
        shiftY = shift.y;
    }
    zone.freeWidth = zoneDragStartFreeWidth_;
    zone.freeHeight = zoneDragStartFreeHeight_;
    zone.freeOffsetX = zoneDragStartFreeOffsetX_ + shiftX;
    zone.freeOffsetY = zoneDragStartFreeOffsetY_ + shiftY;
    zone.bounds = GetGridRect(gridPages_, zone.gridCell, zone.gridSpan);
    ApplyZoneFreePlacementTransform(zone, page);
    zone.titleBounds = GetZoneTitleRect(zone);

    // The panel is clamped to the work area separately from the icons. If the
    // panel stopped first, re-align the icons to the distance the panel actually
    // travelled so frame and contents still stop together and keep their
    // relative positions.
    if (!zoneDragMemberIndexes_.empty())
    {
        RECT startBounds{};
        clampToWorkArea(zoneDragStartFreeOffsetX_, zoneDragStartFreeOffsetY_,
            startBounds);
        const int actualX = static_cast<int>(zone.bounds.left - startBounds.left);
        const int actualY = static_cast<int>(zone.bounds.top - startBounds.top);
        if (actualX != shiftX || actualY != shiftY)
        {
            ShiftZoneMembersBy(zoneDragIndex_, actualX, actualY);
            zone.titleBounds = GetZoneTitleRect(zone);
        }
    }
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

bool DesktopApp::EndZoneGesture(bool commit)
{
    if (!zoneDragActive_) return false;
    const std::size_t zoneIndex = zoneDragIndex_;
    const bool moved = zoneDragMoved_;
    zoneDragActive_ = false;
    zoneDragMoved_ = false;
    zoneDragIndex_ = static_cast<std::size_t>(-1);
    zoneDragPart_ = 0;
    zoneDragMemberIndexes_.clear();
    zoneDragMemberStartCells_.clear();
    zoneDragMemberStartOffsets_.clear();
    // The press set mouseDown_ before this gesture took ownership; the normal
    // release path never runs because this call consumes the message.
    mouseDown_ = false;
    mouseDownHit_ = nullptr;
    mouseDownWidgetIndex_ = static_cast<std::size_t>(-1);
    if (GetCapture() == hwnd_) ReleaseCapture();
    if (moved && commit)
    {
        // Persist the live pixel geometry so a free-placed zone reopens at the
        // exact size it was dragged to. The grid cell stays as the anchor the
        // offsets were computed against.
        if (zoneIndex < zones_.size())
        {
            DesktopZone& zone = zones_[zoneIndex];
            if (!IsRectEmptyRect(zone.bounds))
            {
                zone.freeWidth = std::max(
                    snowdesktop::zone_rules::kMinFreeZoneWidth,
                    static_cast<int>(zone.bounds.right - zone.bounds.left));
                zone.freeHeight = std::max(
                    snowdesktop::zone_rules::kMinFreeZoneHeight,
                    static_cast<int>(zone.bounds.bottom - zone.bounds.top));
            }
        }
        // The frame may now cover different icons (and its members moved with
        // it). Rederive ownership and the title inset from the final geometry
        // before the layout is persisted.
        RefreshZoneMembership();
        SaveLayoutSlots();
    }
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    return zoneIndex < zones_.size();
}

void DesktopApp::BeginZoneRename(std::size_t zoneIndex)
{
    if (renameEdit_ != nullptr || zoneIndex >= zones_.size()) return;
    const DesktopZone& zone = zones_[zoneIndex];
    if (IsRectEmptyRect(zone.bounds)) return;

    RECT rect = zone.titleStyle == 2
        ? MakeRect(zone.bounds.left, zone.bounds.top,
              zone.bounds.left + 180, zone.bounds.top + 28)
        : zone.titleBounds;
    if (IsRectEmptyRect(rect))
    {
        rect = MakeRect(zone.bounds.left, zone.bounds.top,
            zone.bounds.left + 180, zone.bounds.top + 28);
    }
    const GridPage* page = FindGridPage(gridPages_, zone.pageId);
    const float scale = page ? GetGridPageCuScale(*page) : 1.0f;
    rect.bottom = rect.top + std::max(
        18, static_cast<int>(std::lround(28.0f * scale)));
    rect.right = std::max(rect.right,
        rect.left + std::max(90, static_cast<int>(std::lround(160.0f * scale))));

    RECT screenRect = rect;
    MapWindowPoints(hwnd_, nullptr,
        reinterpret_cast<POINT*>(&screenRect), 2);

    renameCommitPending_ = false;
    renameController_.BeginZone(zoneIndex);
    renameEdit_ = CreateWindowExW(
        WS_EX_CLIENTEDGE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        L"EDIT", zone.title.c_str(),
        snowdesktop::rename_edit_layout::EditStyle(),
        screenRect.left, screenRect.top,
        screenRect.right - screenRect.left,
        screenRect.bottom - screenRect.top,
        hwnd_, nullptr, instance_, nullptr);
    if (!renameEdit_)
    {
        renameController_.Reset();
        return;
    }
    if (renameFont_) DeleteObject(renameFont_);
    renameFont_ = CreateFontW(
        -std::max(1, static_cast<int>(std::lround(
            ScaleWidgetFontCu(listItemFontSizeCu_, scale)))),
        0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    SendMessageW(renameEdit_, WM_SETFONT,
        reinterpret_cast<WPARAM>(renameFont_ ? renameFont_
            : GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    const int margin = std::max(1,
        static_cast<int>(std::lround(6.0f * scale)));
    SendMessageW(renameEdit_, EM_SETMARGINS,
        EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(margin, margin));
    SetWindowSubclass(renameEdit_, &DesktopApp::RenameEditSubclassProc, 1,
        reinterpret_cast<DWORD_PTR>(this));
    renameEditLayout_.Begin(renameEdit_,
        snowdesktop::rename_edit_layout::HeightAnchor::Top);
    SetWindowPos(renameEdit_, HWND_TOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SendMessageW(renameEdit_, EM_SETSEL, 0,
        static_cast<LPARAM>(zone.title.size()));
    SetFocus(renameEdit_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void DesktopApp::ShowZoneCreateMenu(POINT screenPoint)
{
    POINT clientPoint = screenPoint;
    ScreenToClient(hwnd_, &clientPoint);
    const GridPage* page = GridPageFromPoint(clientPoint);
    if (!page) return;

    PrepareMenuIconsForPoint(screenPoint);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    // Layout presets: three common arrangements that fill a page without
    // requiring the user to draw anything.
    struct Preset
    {
        const char* labelKey;
        int spanColumns;
        int spanRows;
        int offsetColumns;
        int offsetRows;
        int accent;
        int glyphPreset;
    };
    const UINT kPresetFirst = kContextZonePresetFirst;
    // 与参考图一致：常用软件=暖桃+🎨，工作文件=天蓝+📁，正在进行=暖橙+🔥。
    const Preset presets[] = {
        { "zone.preset.apps", 4, 4, 0, 0, 1, 0 },
        { "zone.preset.work", 3, 3, 4, 0, 2, 1 },
        { "zone.preset.doing", 3, 3, 4, 3, 3, 2 },
    };
    UINT command = kPresetFirst;
    for (const auto& preset : presets)
    {
        AppendMenuW(menu, MF_STRING, command, _LW(preset.labelKey));
        ++command;
    }
    SetMenuItemIcon(menu, kContextZoneCreate,
        L"\uF122", MenuIconFont::FluentRegular);

    SetForegroundWindow(hwnd_);
    const UINT chosen = ShowModernMenu(menu, screenPoint, hwnd_);
    DestroyMenu(menu);
    ClearMenuIcons();
    RestoreDesktopWindowLayer();
    RestoreInteractionInputFocus();

    if (chosen >= kPresetFirst && chosen < kPresetFirst + 3)
    {
        const Preset& preset = presets[chosen - kPresetFirst];
        GridCell cell;
        cell.pageId = page->id;
        cell.column = preset.offsetColumns;
        cell.row = preset.offsetRows;
        GridSpan span;
        span.columns = preset.spanColumns;
        span.rows = preset.spanRows;
        AddZonePreset(cell, span, preset.accent, preset.glyphPreset);
    }
    else if (chosen == kContextZoneCreate)
    {
        GridCell cell = CellFromPoint(clientPoint);
        AddZoneAt(cell, {});
    }
}

void DesktopApp::ShowZoneContextMenu(POINT screenPoint, std::size_t zoneIndex)
{
    if (zoneIndex >= zones_.size()) return;
    DesktopZone& zone = zones_[zoneIndex];

    PrepareMenuIconsForPoint(screenPoint);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    HMENU materialMenu = CreatePopupMenu();
    HMENU titleStyleMenu = CreatePopupMenu();
    HMENU accentMenu = CreatePopupMenu();
    HMENU glyphMenu = CreatePopupMenu();
    HMENU opacityMenu = CreatePopupMenu();
    if (materialMenu)
    {
        const struct
        {
            UINT command;
            const char* labelKey;
        } materials[] = {
            { kContextZoneMaterialLight, "zone.material.light" },
            { kContextZoneMaterialDark, "zone.material.dark" },
            { kContextZoneMaterialSolid, "zone.material.solid" },
            { kContextZoneMaterialAcrylic, "zone.material.acrylic" },
        };
        for (const auto& material : materials)
        {
            UINT flags = MF_STRING;
            if (snowdesktop::zone_rules::NormalizeMaterial(zone.material) ==
                static_cast<int>(material.command -
                    kContextZoneMaterialLight) + 1)
                flags |= MF_CHECKED;
            AppendMenuW(materialMenu, flags, material.command,
                _LW(material.labelKey));
        }
        AppendMenuW(menu, MF_POPUP,
            reinterpret_cast<UINT_PTR>(materialMenu), _LW("zone.material"));
    }
    if (titleStyleMenu)
    {
        const struct
        {
            UINT command;
            const char* labelKey;
        } styles[] = {
            { kContextZoneTitlePill, "zone.title_style.pill" },
            { kContextZoneTitlePlain, "zone.title_style.plain" },
            { kContextZoneTitleHidden, "zone.title_style.hidden" },
        };
        for (const auto& style : styles)
        {
            UINT flags = MF_STRING;
            if (zone.titleStyle ==
                static_cast<int>(style.command - kContextZoneTitlePill))
                flags |= MF_CHECKED;
            AppendMenuW(titleStyleMenu, flags, style.command,
                _LW(style.labelKey));
        }
        AppendMenuW(menu, MF_POPUP,
            reinterpret_cast<UINT_PTR>(titleStyleMenu),
            _LW("zone.title_style"));
    }
    if (accentMenu)
    {
        const struct
        {
            const char* labelKey;
        } accents[] = {
            { "zone.accent.default" },
            { "zone.accent.peach" },
            { "zone.accent.sky" },
            { "zone.accent.amber" },
            { "zone.accent.mint" },
            { "zone.accent.lilac" },
            { "zone.accent.graphite" },
        };
        const int current = snowdesktop::zone_rules::NormalizeAccent(zone.accent);
        UINT command = kContextZoneAccentFirst;
        for (const auto& entry : accents)
        {
            UINT flags = MF_STRING;
            if (current ==
                static_cast<int>(command - kContextZoneAccentFirst))
                flags |= MF_CHECKED;
            AppendMenuW(accentMenu, flags, command, _LW(entry.labelKey));
            ++command;
        }
        AppendMenuW(menu, MF_POPUP,
            reinterpret_cast<UINT_PTR>(accentMenu), _LW("zone.accent"));
    }
    if (glyphMenu)
    {
        const struct
        {
            const char* labelKey;
        } glyphs[] = {
            { "zone.glyph.apps" },
            { "zone.glyph.work" },
            { "zone.glyph.doing" },
            { "zone.glyph.archive" },
            { "zone.glyph.reference" },
            { "zone.glyph.play" },
            { "zone.glyph.tools" },
            { "zone.glyph.important" },
        };
        const int currentGlyph =
            snowdesktop::zone_rules::GlyphPresetIndex(zone.glyph);
        UINT command = kContextZoneGlyphFirst;
        for (int index = 0; index < snowdesktop::zone_rules::kGlyphPresetCount;
            ++index)
        {
            UINT flags = MF_STRING;
            if (currentGlyph == index) flags |= MF_CHECKED;
            // Show the actual emoji in front of its label so the menu previews
            // the result instead of only naming it.
            std::wstring label(
                snowdesktop::zone_rules::GlyphPreset(index));
            label += L"  ";
            label += _LW(glyphs[index].labelKey);
            AppendMenuW(glyphMenu, flags, command, label.c_str());
            ++command;
        }
        AppendMenuW(glyphMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(glyphMenu,
            zone.glyph.empty() ? (MF_STRING | MF_CHECKED) : MF_STRING,
            kContextZoneGlyphClear, _LW("zone.glyph.none"));
        AppendMenuW(menu, MF_POPUP,
            reinterpret_cast<UINT_PTR>(glyphMenu), _LW("zone.glyph"));
    }
    if (opacityMenu)
    {
        // Preset steps keep the menu a single click away while still covering
        // everything from barely visible to nearly opaque.
        const int steps[] = { 5, 10, 20, 40, 65, 90 };
        const int current =
            snowdesktop::zone_rules::NormalizePanelOpacity(zone.panelOpacity);
        AppendMenuW(opacityMenu,
            current == snowdesktop::zone_rules::kPanelOpacityFollow
                ? (MF_STRING | MF_CHECKED) : MF_STRING,
            kContextZoneOpacityFollow, _LW("zone.opacity.follow"));
        AppendMenuW(opacityMenu, MF_SEPARATOR, 0, nullptr);
        UINT command = kContextZoneOpacityFirst;
        for (const int step : steps)
        {
            UINT flags = MF_STRING;
            if (current == step) flags |= MF_CHECKED;
            wchar_t label[32]{};
            swprintf_s(label, L"%d%%", step);
            AppendMenuW(opacityMenu, flags, command, label);
            ++command;
        }
        AppendMenuW(menu, MF_POPUP,
            reinterpret_cast<UINT_PTR>(opacityMenu), _LW("zone.opacity"));
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kContextZoneRename, _LW("zone.rename"));
    AppendMenuW(menu, zone.locked ? MF_STRING : MF_STRING,
        kContextZoneLock, zone.locked
            ? _LW("zone.unlock") : _LW("zone.lock"));
    // Only offer the arrangement command when the zone actually owns icons;
    // an empty zone has nothing to compact and a disabled-looking entry would
    // just be noise.
    const bool hasMembers = std::any_of(items_.begin(), items_.end(),
        [&](const DesktopItem& item) { return item.zoneId == zone.id; });
    if (hasMembers)
    {
        AppendMenuW(menu, MF_STRING, kContextZoneCompact,
            _LW("zone.compact"));
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kContextZoneDelete, _LW("zone.delete"));

    if (materialMenu)
        SetMenuItemIcon(menu, reinterpret_cast<UINT_PTR>(materialMenu),
            L"\uF031", MenuIconFont::FluentRegular);
    if (titleStyleMenu)
        SetMenuItemIcon(menu, reinterpret_cast<UINT_PTR>(titleStyleMenu),
            L"\uF3A5", MenuIconFont::FluentRegular);
    if (accentMenu)
        SetMenuItemIcon(menu, reinterpret_cast<UINT_PTR>(accentMenu),
            L"\uF031", MenuIconFont::FluentRegular);
    if (glyphMenu)
        SetMenuItemIcon(menu, reinterpret_cast<UINT_PTR>(glyphMenu),
            L"\uF3A5", MenuIconFont::FluentRegular);
    if (opacityMenu)
        SetMenuItemIcon(menu, reinterpret_cast<UINT_PTR>(opacityMenu),
            L"\uF4A3", MenuIconFont::FluentRegular);
    SetMenuItemIcon(menu, kContextZoneRename, L"\U000F0A39",
        MenuIconFont::FluentRegular);
    if (hasMembers)
    {
        SetMenuItemIcon(menu, kContextZoneCompact,
            snowdesktop::menu_fluent_glyphs::kSort,
            MenuIconFont::FluentRegular);
    }
    SetMenuItemIcon(menu, kContextZoneLock, L"\uF601",
        MenuIconFont::FluentRegular);
    SetMenuItemIcon(menu, kContextZoneDelete, L"\uF34C",
        MenuIconFont::FluentRegular);

    SetForegroundWindow(hwnd_);
    const UINT command = ShowModernMenu(menu, screenPoint, hwnd_);
    DestroyMenu(menu);
    ClearMenuIcons();
    RestoreDesktopWindowLayer();

    if (zoneIndex >= zones_.size())
    {
        RestoreInteractionInputFocus();
        return;
    }
    switch (command)
    {
    case kContextZoneRename:
        BeginZoneRename(zoneIndex);
        return;
    case kContextZoneLock:
        ToggleZoneLock(zoneIndex);
        break;
    case kContextZoneDelete:
        RemoveZone(zoneIndex);
        break;
    case kContextZoneCompact:
        CompactZoneItems(zoneIndex);
        break;
    case kContextZoneMaterialLight:
    case kContextZoneMaterialDark:
    case kContextZoneMaterialSolid:
    case kContextZoneMaterialAcrylic:
        SetZoneMaterial(zoneIndex,
            static_cast<int>(command - kContextZoneMaterialLight) + 1);
        break;
    case kContextZoneTitlePill:
    case kContextZoneTitlePlain:
    case kContextZoneTitleHidden:
        SetZoneTitleStyle(zoneIndex,
            static_cast<int>(command - kContextZoneTitlePill));
        break;
    case kContextZoneGlyphClear:
        SetZoneGlyph(zoneIndex, std::wstring());
        break;
    case kContextZoneOpacityFollow:
        SetZonePanelOpacity(zoneIndex,
            snowdesktop::zone_rules::kPanelOpacityFollow);
        break;
    default:
        if (command >= kContextZoneAccentFirst &&
            command <= kContextZoneAccentLast)
        {
            SetZoneAccent(zoneIndex,
                static_cast<int>(command - kContextZoneAccentFirst));
        }
        else if (command >= kContextZoneGlyphFirst &&
            command <= kContextZoneGlyphLast)
        {
            SetZoneGlyph(zoneIndex, std::wstring(
                snowdesktop::zone_rules::GlyphPreset(
                    static_cast<int>(command - kContextZoneGlyphFirst))));
        }
        else if (command >= kContextZoneOpacityFirst &&
            command <= kContextZoneOpacityLast)
        {
            static constexpr int kSteps[] = { 5, 10, 20, 40, 65, 90 };
            const std::size_t stepIndex = static_cast<std::size_t>(
                command - kContextZoneOpacityFirst);
            if (stepIndex < std::size(kSteps))
                SetZonePanelOpacity(zoneIndex, kSteps[stepIndex]);
        }
        break;
    }
    RestoreInteractionInputFocus();
}
