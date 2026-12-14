#pragma once

#include "large_icon_config.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace snowdesktop::layout_storage
{
inline constexpr int kCurrentSchemaVersion = 1;

struct PageRecord
{
    std::string id;
    std::optional<std::string> name;
    std::optional<int> columns;
    std::optional<int> rows;
};

struct ItemRecord
{
    std::string key;
    std::optional<std::string> page;
    std::optional<int> column;
    std::optional<int> row;
    int width = 1;
    int height = 1;
    std::optional<LargeIconConfig> largeIcon;
    // 自由摆放像素偏移；缺省 0 时行为与旧版本完全一致。
    int freeOffsetX = 0;
    int freeOffsetY = 0;
};

struct WidgetRecord
{
    std::string id;
    std::string page;
    int column = 0;
    int row = 0;
    int width = 1;
    int height = 1;
    std::string type;
    std::optional<std::string> title;
    std::optional<std::string> customTitle;
    std::optional<std::string> titleMode;
    std::string demoIconCategory;
    std::string sourceFolderPath;
    std::string packageId;
    std::string packageSourceProvider;
    std::string packageSourceExternalItemId;
    std::string packageSourceUrl;
    std::string activeCategory;
    int scrollOffset = 0;
    int tabScrollOffset = 0;
    int folderSortMode = -1;
    bool folderSortAscending = true;
    bool autoCollect = false;
    bool listMode = false;
    bool showDetails = false;
    bool detailShowModified = false;
    bool detailShowType = false;
    bool detailShowSize = false;
    std::optional<float> detailModifiedWidth;
    std::optional<float> detailTypeWidth;
    std::optional<float> detailSizeWidth;
    std::optional<float> detailModifiedPosition;
    std::optional<float> detailTypePosition;
    std::optional<float> detailSizePosition;
    std::string contentSortColumn = "none";
    bool contentSortAscending = true;
    bool dateHeaders = false;
    bool showFileCategories = false;
    bool showSearchBox = false;
    bool showOnHoverOnly = false;
    bool privacyMode = false;
    bool scrollContainerMode = false;
    bool largeFolderTitleless = false;
    bool keepWhenDesktopHidden = false;
    bool locked = false;
    bool freePosition = false;
    int freeOffsetX = 0;
    int freeOffsetY = 0;
    int freeWidth = 0;
    int freeHeight = 0;
    std::optional<bool> showTitle;
    std::optional<bool> bottomBarHover;
    std::optional<bool> userRenamed;
    std::vector<std::string> items;
    std::vector<std::string> childWidgets;
};

struct ZoneRecord
{
    std::string id;
    std::string page;
    int column = 0;
    int row = 0;
    int width = 1;
    int height = 1;
    std::string title;
    std::string glyph;
    int material = 1;
    int accent = 0;
    int panelOpacity = 0;
    int titleStyle = 0;
    bool locked = false;
    int freeOffsetX = 0;
    int freeOffsetY = 0;
    int freeWidth = 0;
    int freeHeight = 0;
};

struct DockRecord
{
    std::string type;
    std::string reference;
    bool keepOnDesktop = false;
    int folderSortMode = 0;
    bool folderSortAscending = true;
    std::vector<std::string> folderItems;
    bool listMode = false;
    bool detailShowModified = false;
    bool detailShowType = false;
    bool detailShowSize = false;
    std::optional<float> detailModifiedPosition;
    std::optional<float> detailTypePosition;
    std::optional<float> detailSizePosition;
};

struct Document
{
    int sourceSchemaVersion = 0;
    int schemaVersion = kCurrentSchemaVersion;
    std::optional<int> widgetTitleSchemaVersion;
    std::optional<int> widgetContentOptionsSchemaVersion;
    std::optional<std::string> firstPageMonitor;
    std::optional<std::string> lastPageMonitor;
    std::optional<bool> dockEnabled;
    // cu-native font sizes. The fields without the Cu suffix are legacy point
    // values that are converted once when older layouts are loaded.
    std::optional<float> itemFontSizeCu;
    std::optional<float> listItemFontSizeCu;
    std::optional<float> itemFontSize;
    std::optional<float> listItemFontSize;
    std::optional<float> itemFontWeight;
    std::optional<float> iconSpacing;
    std::optional<float> componentSpacing;
    std::optional<float> iconSizeScale;
    // Legacy layout-wide migration input. New layouts persist the widget field.
    std::optional<bool> collectionLargeFolderTitleless;
    std::optional<int> shortcutArrowMode;
    std::optional<bool> iconBeautifyEnabled;
    std::optional<int> iconBeautifyPreset;
    std::optional<int> iconBeautifyMode;
    std::optional<float> iconBeautifyBgOpacity;
    std::optional<bool> iconBeautifyGradientEnabled;
    std::optional<int> iconBeautifyGradientDirection;
    std::optional<float> iconBeautifyBgStartR;
    std::optional<float> iconBeautifyBgStartG;
    std::optional<float> iconBeautifyBgStartB;
    std::optional<float> iconBeautifyBgEndR;
    std::optional<float> iconBeautifyBgEndG;
    std::optional<float> iconBeautifyBgEndB;
    std::optional<int> iconBeautifyShape;
    std::optional<float> iconBeautifyContentScale;
    // Legacy migration input. New layouts persist numeric texture controls.
    std::optional<int> iconBeautifyFinish;
    std::optional<float> iconBeautifyTextureHighlightStrength;
    std::optional<float> iconBeautifyTextureHighlightSize;
    std::optional<float> iconBeautifyTextureHighlightAngle;
    std::optional<float> iconBeautifyTextureShadeStrength;
    std::optional<float> iconBeautifyTextureEdgeHighlight;
    std::optional<bool> iconBeautifyFilterEnabled;
    std::optional<float> iconBeautifyFilterStrength;
    std::optional<float> iconBeautifyFilterTintR;
    std::optional<float> iconBeautifyFilterTintG;
    std::optional<float> iconBeautifyFilterTintB;
    std::optional<bool> iconBeautifyOutlineEnabled;
    // Legacy migration input. New layouts persist iconBeautifyOutlineEnabled.
    std::optional<int> iconBeautifyOutlineMode;
    std::optional<float> iconBeautifyOutlineWidth;
    std::optional<float> iconBeautifyOutlineOpacity;
    std::optional<float> iconBeautifyOutlineR;
    std::optional<float> iconBeautifyOutlineG;
    std::optional<float> iconBeautifyOutlineB;
    std::optional<float> iconBeautifyShadowStrength;
    std::vector<PageRecord> pages;
    std::vector<ItemRecord> items;
    std::vector<WidgetRecord> widgets;
    /**
     * @brief 页内分区记录。
     *
     * 分区是纯视觉版面对象。字段全部可选解析：损坏或未知的分区只在加载
     * 时被跳过，绝不把整份布局判为无效，避免一个版面装饰损坏用户桌面。
     */
    std::vector<ZoneRecord> zones;
    std::vector<DockRecord> dockEntries;
    std::vector<std::string> navTabOrder;
};

enum class LoadStatus
{
    Missing,
    LoadedPrimary,
    RecoveredBackup,
    Invalid,
};

struct LoadResult
{
    LoadStatus status = LoadStatus::Missing;
    std::string error;
};

std::filesystem::path BackupPath(const std::filesystem::path& layoutPath);
bool ParseDocument(std::string_view contents, Document& document,
    std::string* error = nullptr);
bool ValidateDocument(std::string_view contents, std::string* error = nullptr);
LoadResult LoadDocument(const std::filesystem::path& layoutPath,
    Document& document);
bool SaveDocument(const std::filesystem::path& layoutPath,
    std::string_view contents, std::string* error = nullptr);
}
