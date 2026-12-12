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
constexpr float kZoneEdgeBandCu = snowdesktop::zone_style::kEdgeBandCu;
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
    const int offsetY = std::max(0, static_cast<int>(
        std::lround(title.offsetY * scale)));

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

    const int width = std::max(
        height,
        padX * 2 + static_cast<int>(std::lround(textWidth)));
    const int left = zone.bounds.left + inset;
    const int top = zone.bounds.top + inset + offsetY;
    return MakeRect(left, top, left + width, top + height);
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

bool DesktopApp::ResolveZoneAppearance(const DesktopZone& zone,
    PersonalizationSettings& appearance) const
{
    // Only material 0 follows the global personalization; the rest come from
    // the hot-reloadable token file.
    if (snowdesktop::zone_rules::NormalizeMaterial(zone.material) == 0)
    {
        appearance = CurrentPersonalization();
        return false;
    }
    appearance = CurrentPersonalization();
    return true;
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
        zone.titleBounds = GetZoneTitleRect(zone);
    }
}

std::size_t DesktopApp::HitTestZone(POINT point, int& part) const
{
    part = 0;
    // Later zones are drawn later, so hit-test from front to back.
    for (std::size_t index = zones_.size(); index > 0; --index)
    {
        const DesktopZone& zone = zones_[index - 1];
        if (IsRectEmptyRect(zone.bounds)) continue;
        if (zone.titleStyle != 2 && !IsRectEmptyRect(zone.titleBounds) &&
            PtInRect(&zone.titleBounds, point))
        {
            part = 1;
            return index - 1;
        }
        const GridPage* page = FindGridPage(gridPages_, zone.pageId);
        const float scale = page ? GetGridPageCuScale(*page) : 1.0f;
        const int handle = std::max(8, static_cast<int>(
            std::lround(kZoneHandleCu * scale)));
        RECT corner = zone.bounds;
        corner.left = std::max(corner.left, corner.right - handle);
        corner.top = std::max(corner.top, corner.bottom - handle);
        if (PtInRect(&corner, point))
        {
            part = 2;
            return index - 1;
        }
        // The panel edge is always a grab band. It keeps titleless zones
        // movable without giving the interior (where icons live) a hit area.
        const int band = std::max(4, static_cast<int>(
            std::lround(kZoneEdgeBandCu * scale)));
        RECT top = zone.bounds;
        top.bottom = std::min(top.bottom, top.top + band);
        if (PtInRect(&top, point))
        {
            part = 1;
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

bool DesktopApp::RemoveZone(std::size_t zoneIndex)
{
    if (zoneIndex >= zones_.size()) return false;
    zones_.erase(zones_.begin() + static_cast<std::ptrdiff_t>(zoneIndex));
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
    SaveLayoutSlots();
    InvalidateDragStaticScene();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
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

void DesktopApp::ReloadZoneStyleTokens()
{
    std::string error;
    if (!snowdesktop::zone_style::Reload(
            snowdesktop::zone_style::GetTokensPath(), &error))
    {
        return;
    }
    zoneTitleTextFormats_.clear();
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
    const bool lightContent = IsLightContentTheme();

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
        const bool followsGlobal = materialIndex == 0;
        const auto& material = tokens.materials[
            std::min(materialIndex, tokens.materials.size() - 1)];

        // 0 means follow the global component appearance; the tint still comes
        // from personalization but the geometry/effects stay consistent.
        D2D1_COLOR_F tint{};
        float tintAlpha = 0.0f;
        float gradientEnd = 0.0f;
        float blurRadius = 0.0f;
        float cornerRadius = 0.0f;
        float borderAlpha = 0.0f;
        float innerHighlight = 0.0f;
        float shadowAlpha = 0.0f;
        float shadowBlur = 0.0f;
        float shadowOffsetY = 0.0f;
        bool acrylicNoise = false;
        bool darkText = lightContent;
        if (followsGlobal)
        {
            const auto& p = CurrentPersonalization();
            tint = D2D1::ColorF(p.widgetBgR, p.widgetBgG, p.widgetBgB, 1.0f);
            tintAlpha = p.widgetAlpha;
            gradientEnd = p.gradientEndA;
            blurRadius = p.glassBlurRadius;
            cornerRadius = p.cornerRadius;
            borderAlpha = p.widgetBorderAlpha;
            innerHighlight = p.widgetEdgeHighlightEnabled
                ? p.widgetEdgeHighlightStrength : 0.0f;
            acrylicNoise = p.acrylicEnabled;
            darkText = p.contentTheme == 1;
        }
        else
        {
            tint = D2D1::ColorF(
                material.tintR, material.tintG, material.tintB, 1.0f);
            tintAlpha = material.tintAlpha;
            gradientEnd = material.gradientEndAlpha;
            blurRadius = material.blurRadius;
            cornerRadius = material.cornerRadius;
            borderAlpha = material.borderAlpha;
            innerHighlight = material.innerHighlight;
            shadowAlpha = material.shadowAlpha;
            shadowBlur = material.shadowBlur;
            shadowOffsetY = material.shadowOffsetY;
            acrylicNoise = material.acrylicNoise;
            darkText = material.contentTheme == 1;
        }

        const float radius = std::max(0.0f,
            static_cast<float>(std::lround(cornerRadius * scale)));
        const D2D1_ROUNDED_RECT rounded =
            D2D1::RoundedRect(ToD2DRect(frame), radius, radius);

        // 1. Soft outer shadow first, so the panel edge reads against busy
        // wallpaper. A cheap approximation: a few translucent offset rounds.
        if (shadowAlpha > 0.0f && shadowBlur > 0.0f)
        {
            const int layers = 3;
            for (int layer = 0; layer < layers; ++layer)
            {
                const float t = static_cast<float>(layer + 1) /
                    static_cast<float>(layers);
                const float spread = shadowBlur * 0.5f * t * scale;
                const D2D1_ROUNDED_RECT halo = D2D1::RoundedRect(
                    D2D1::RectF(
                        static_cast<float>(frame.left) - spread * 0.25f,
                        static_cast<float>(frame.top) + shadowOffsetY * scale,
                        static_cast<float>(frame.right) + spread * 0.25f,
                        static_cast<float>(frame.bottom) +
                            shadowOffsetY * scale + spread * 0.5f),
                    radius + spread * 0.5f, radius + spread * 0.5f);
                const D2D1_COLOR_F shadowColor = D2D1::ColorF(
                    0.0f, 0.0f, 0.0f, shadowAlpha * 0.28f / t);
                if (auto* brush = GetCachedBrush(ctx, shadowColor))
                    ctx->FillRoundedRectangle(halo, brush);
            }
        }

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

        // 5. Hairline border.
        if (borderAlpha > 0.0f)
        {
            const D2D1_COLOR_F border = D2D1::ColorF(
                darkText ? 0.0f : 1.0f, darkText ? 0.0f : 1.0f,
                darkText ? 0.0f : 1.0f, borderAlpha);
            if (auto* brush = GetCachedBrush(ctx, border))
                ctx->DrawRoundedRectangle(rounded, brush, 1.0f);
        }

        // 6. Inner top highlight: the "lit edge" that makes frosted glass read
        // as a physical surface instead of a flat rectangle.
        if (innerHighlight > 0.0f)
        {
            const D2D1_ROUNDED_RECT inner = D2D1::RoundedRect(
                D2D1::RectF(
                    static_cast<float>(frame.left) + 1.0f,
                    static_cast<float>(frame.top) + 1.0f,
                    static_cast<float>(frame.right) - 1.0f,
                    static_cast<float>(frame.bottom) - 1.0f),
                std::max(0.0f, radius - 1.0f),
                std::max(0.0f, radius - 1.0f));
            const D2D1_COLOR_F highlight = D2D1::ColorF(
                1.0f, 1.0f, 1.0f, innerHighlight * 0.55f);
            if (auto* brush = GetCachedBrush(ctx, highlight))
                ctx->DrawRoundedRectangle(inner, brush, 1.0f);
        }

        // 7. Title.
        if (zone.titleStyle != 2 && !zone.title.empty())
        {
            const RECT pill = zone.titleBounds;
            if (zone.titleStyle == 0)
            {
                const D2D1_COLOR_F pillFill = darkText
                    ? D2D1::ColorF(1.0f, 1.0f, 1.0f,
                        titleToken.backgroundAlpha)
                    : D2D1::ColorF(0.97f, 0.95f, 0.90f,
                        titleToken.backgroundAlpha);
                const D2D1_COLOR_F pillBorder = D2D1::ColorF(
                    0.0f, 0.0f, 0.0f, darkText ? 0.06f : 0.10f);
                const float pillRadius = static_cast<float>(
                    std::max(2.0, static_cast<double>(pill.bottom - pill.top) *
                        titleToken.cornerRatio));
                DrawD2DRoundedRectangle(ctx, pill, pillRadius,
                    pillFill, pillBorder, 1.0f);
            }
            const D2D1_COLOR_F titleColor = darkText
                ? D2D1::ColorF(0.12f, 0.13f, 0.17f, 0.95f)
                : D2D1::ColorF(0.98f, 0.97f, 0.94f, 0.96f);
            if (zone.titleStyle == 1)
            {
                RECT shadowRect = pill;
                OffsetRect(&shadowRect, 1, 1);
                DrawD2DTextEllipsis(ctx, zone.title, shadowRect,
                    GetZoneTitleTextFormat(),
                    D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.55f),
                    DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
            DrawD2DTextEllipsis(ctx, zone.title, pill,
                GetZoneTitleTextFormat(), titleColor,
                DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }

        // 8. Hover-only resize affordance.
        if (!zone.locked && PtInRect(&zone.bounds, lastMousePoint_))
        {
            const int handle = std::max(8, static_cast<int>(
                std::lround(kZoneHandleCu * scale)));
            RECT corner = zone.bounds;
            corner.left = std::max(corner.left, corner.right - handle);
            corner.top = std::max(corner.top, corner.bottom - handle);
            const D2D1_COLOR_F handleFill = darkText
                ? D2D1::ColorF(0.06f, 0.08f, 0.12f, 0.22f)
                : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.22f);
            DrawD2DRoundedRectangle(ctx, corner, radius * 0.5f,
                handleFill, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f), 0.0f);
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
