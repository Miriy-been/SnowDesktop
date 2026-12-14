/**
 * @file types.h
 * @brief 桌面网格系统核心类型定义
 * @details 定义桌面网格布局、桌面项、组件、文件夹条目等核心数据结构，
 *          以及 PIDL 智能包装器和枚举上下文等辅助类型
 */

#pragma once
#include <shlobj.h>

#include "constants.h"
#include "folder_sort_rules.h"
#include "list_detail_rules.h"
#include "large_icon_config.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <unordered_map>
#include <atomic>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <thread>

enum class IconState : uint8_t {
    Loading,
    IconReady,
    FullQuality
};

// ── Grid Layout Types ──────────────────────

/**
 * @brief 网格单元格
 * @details 表示桌面网格中的一个单元格位置，包含页面ID、列号和行号
 */
struct GridCell
{
    std::wstring pageId;
    int column = 0;
    int row = 0;
};

/**
 * @brief 网格跨度
 * @details 表示单元格在网格中占据的列数和行数
 */
struct GridSpan
{
    int columns = 1;
    int rows = 1;
};

/**
 * @brief 布局记录
 * @details 记录桌面项在网格中的完整布局信息，包含单元格位置、跨度和传统布局槽位
 */
struct LayoutRecord
{
    GridCell cell;
    GridSpan span;
    std::optional<snowdesktop::LargeIconConfig> largeIcon;
    bool hasGrid = false;
    int legacySlot = -1;
    // 自由摆放像素偏移：叠加在网格矩形之上，0 表示严格贴网格。
    int freeOffsetX = 0;
    int freeOffsetY = 0;
};

/**
 * @brief 网格页面
 * @details 表示一个显示器对应的网格页面，包含显示器边界、工作区、网格行列数及边距等布局参数
 */
struct GridPage
{
    std::wstring id;
    std::wstring monitorId;
    RECT bounds{};
    RECT workArea{};
    // System work area before SnowDesktop reserves space for its Dock.
    // Page visual metrics use this stable area so changing layout spacing
    // cannot resize icons when the floating Dock margin changes.
    RECT visualWorkArea{};
    bool isPrimary = false;
    UINT dpiX = 96;
    UINT dpiY = 96;
    int columns = 1;
    int rows = 1;
    int cellWidth = kCellWidth;
    int cellHeight = kMinCellHeight;
    // Stable center-to-center pitch before the configurable gap is applied.
    // Item visual metrics use this pitch so spacing cannot resize icons.
    int itemPitchWidth = kCellWidth;
    int itemPitchHeight = kMinCellHeight;
    int gapX = 0;
    int gapY = 0;
    int marginX = kGridMarginX;
    int marginY = kGridMarginY;
};

/**
 * @brief 页内分区
 * @details 分区是贴在桌面图标之下的页面级版面对象：只提供半透明面板与
 *          标题胶囊，不占用图标槽位、不接收拖放载荷。位置和尺寸以网格
 *          单元格为单位，随页面网格、DPI 与显示器变化一起重算。
 */
struct DesktopZone
{
    std::wstring id;
    std::wstring pageId;
    std::wstring title;
    /// 标题胶囊前缀的彩色图标（如 emoji）；空表示不显示。
    std::wstring glyph;
    GridCell gridCell;
    GridSpan gridSpan;
    /// 表面处理：1 浅色磨砂，2 深色磨砂，3 纯色，4 亚克力。
    int material = 1;
    /// 颜色身份：0 按页内次序自动分配，1..6 对应 accents[]。
    int accent = 0;
    /// 面板不透明度百分比：0 跟随配色（受 panel.opacity 系数影响），
    /// 1..100 显式指定，优先于配色与全局系数。
    int panelOpacity = 0;
    /// 0 胶囊标题，1 纯文字，2 无标题。
    int titleStyle = 0;
    bool locked = false;
    /// 自由摆放：bounds = 网格位 + 像素偏移，始终生效。
    int freeOffsetX = 0;
    int freeOffsetY = 0;
    /// 自由摆放像素尺寸：>0 时覆盖 gridSpan 派生的尺寸。
    int freeWidth = 0;
    int freeHeight = 0;
    /// 运行期缓存：由 LayoutItems 按页面网格重算，不持久化。
    RECT bounds{};
    RECT titleBounds{};
};

/**
 * @brief 待处理的网格移动
 * @details 记录网格项待执行的目标单元格移动操作
 */
struct PendingGridMove
{
    size_t index = 0;
    GridCell cell;
};

/**
 * @brief 待处理的组件移动
 * @details 记录组件待执行的目标单元格移动操作
 */
struct PendingWidgetMove
{
    size_t index = 0;
    GridCell cell;
};

/** 桌面组件类型 */
enum class DesktopWidgetType
{
    Collection,      /**< 集合组件 */
    CollectionGroup, /**< 集合组组件 */
    FileGroup,       /**< 文件组组件 */
    FileCategories,  /**< 文件分类组件 */
    FolderMapping,   /**< 文件夹映射组件 */
    LuaScript,       /**< Lua 脚本组件 */
    Guide,           /**< 分页指南组件 */
    Count,           /**< 组件类型注册表边界；不得用于持久化 */
};

// ── PIDL Wrapper ───────────────────────────

/**
 * @brief PIDL 智能包装器
 * @details 封装 PIDLIST_ABSOLUTE 的生命周期管理，支持移动语义，禁止拷贝。自动调用 ILFree 释放
 */
struct Pidl
{
    PIDLIST_ABSOLUTE value = nullptr;

    Pidl() = default;
    explicit Pidl(PIDLIST_ABSOLUTE pidl) : value(pidl) {}
    ~Pidl() { reset(); }

    Pidl(const Pidl&) = delete;
    Pidl& operator=(const Pidl&) = delete;

    Pidl(Pidl&& other) noexcept : value(other.value) { other.value = nullptr; }

    Pidl& operator=(Pidl&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            value = other.value;
            other.value = nullptr;
        }
        return *this;
    }

    void reset(PIDLIST_ABSOLUTE pidl = nullptr)
    {
        if (value != nullptr)
        {
            ILFree(value);
        }
        value = pidl;
    }

    [[nodiscard]] PIDLIST_ABSOLUTE get() const { return value; }
};

// ── DesktopItem ────────────────────────────

/**
 * @brief 桌面项
 * @details 表示桌面上的一个图标项，包含名称、PIDL、图标、布局信息、选择状态等属性。
 *          支持移动语义，管理图标位图的生命周期
 */
struct DesktopItem
{
    std::wstring name;
    std::wstring parsingName;
    std::wstring layoutKey;
    std::wstring desktopIconClsid;
    std::wstring typeName;
    std::optional<FILETIME> modifiedTime;
    std::optional<std::uint64_t> fileSize;
    Pidl absolutePidl;
    Pidl childPidl;
    HBITMAP iconBitmap = nullptr;
    SIZE iconBitmapSize{};
    int sysIconIndex = -1;
    RECT bounds{};
    int slot = 0;
    GridCell gridCell;
    GridSpan gridSpan;
    // 所属分区 id。每次布局都按几何关系重新推导，不写入布局文件：
    // 图标整体落在哪个分区的矩形内就归属哪个分区，拖出后自动脱离。
    std::wstring zoneId;
    /**
     * 自由摆放像素偏移：bounds = 网格矩形 + offset。
     *
     * 图标仍以网格格为准（占位、拖放、整理都按网格），但允许整块像素平移，
     * 这样跟着分区拖动时能像素级同步，不会一格格跳。为 0 时严格贴网格，
     * 任何一次独立的网格落位都会把它清零，行为与旧版本一致。
     */
    int freeOffsetX = 0;
    int freeOffsetY = 0;
    /**
     * 分区内容上边距（像素，运行期，不持久化）。
     *
     * 标题胶囊默认跨骑面板上边缘，下沿会压进面板。分区内的图标按这个值
     * 向下让位，保证标题与图标之间始终留出清晰的距离。每次布局重新计算，
     * 因此图标离开分区后立刻回到自己的网格格，不会残留偏移。
     */
    int zoneInsetY = 0;
    std::optional<snowdesktop::LargeIconConfig> largeIcon;
    bool selected = false;
    bool shortcutArrow = false;
    bool isShortcut = false;
    bool isApplicationShortcut = false;
    bool iconIsMediaThumbnail = false;
    bool isCut = false;
    IconState iconState = IconState::Loading;

    DesktopItem() = default;

    DesktopItem(DesktopItem&& other) noexcept
        : name(std::move(other.name)),
          parsingName(std::move(other.parsingName)),
          layoutKey(std::move(other.layoutKey)),
          desktopIconClsid(std::move(other.desktopIconClsid)),
          typeName(std::move(other.typeName)),
          modifiedTime(other.modifiedTime),
          fileSize(other.fileSize),
          absolutePidl(std::move(other.absolutePidl)),
          childPidl(std::move(other.childPidl)),
          iconBitmap(other.iconBitmap),
          iconBitmapSize(other.iconBitmapSize),
          sysIconIndex(other.sysIconIndex),
          bounds(other.bounds),
          slot(other.slot),
          gridCell(std::move(other.gridCell)),
          gridSpan(other.gridSpan),
          zoneId(std::move(other.zoneId)),
          freeOffsetX(other.freeOffsetX),
          freeOffsetY(other.freeOffsetY),
          zoneInsetY(other.zoneInsetY),
          largeIcon(std::move(other.largeIcon)),
          selected(other.selected),
          shortcutArrow(other.shortcutArrow),
          isShortcut(other.isShortcut),
          isApplicationShortcut(other.isApplicationShortcut),
          iconIsMediaThumbnail(other.iconIsMediaThumbnail),
          isCut(other.isCut),
          iconState(other.iconState)
    {
        other.iconBitmap = nullptr;
        other.iconBitmapSize = {};
    }

    DesktopItem& operator=(DesktopItem&& other) noexcept
    {
        if (this != &other)
        {
            if (iconBitmap != nullptr)
            {
                DeleteObject(iconBitmap);
            }

            name = std::move(other.name);
            parsingName = std::move(other.parsingName);
            layoutKey = std::move(other.layoutKey);
            desktopIconClsid = std::move(other.desktopIconClsid);
            typeName = std::move(other.typeName);
            modifiedTime = other.modifiedTime;
            fileSize = other.fileSize;
            absolutePidl = std::move(other.absolutePidl);
            childPidl = std::move(other.childPidl);
            iconBitmap = other.iconBitmap;
            iconBitmapSize = other.iconBitmapSize;
            sysIconIndex = other.sysIconIndex;
            bounds = other.bounds;
            slot = other.slot;
            gridCell = std::move(other.gridCell);
            gridSpan = other.gridSpan;
            zoneId = std::move(other.zoneId);
            freeOffsetX = other.freeOffsetX;
            freeOffsetY = other.freeOffsetY;
            zoneInsetY = other.zoneInsetY;
            largeIcon = std::move(other.largeIcon);
            selected = other.selected;
            shortcutArrow = other.shortcutArrow;
            isShortcut = other.isShortcut;
            isApplicationShortcut = other.isApplicationShortcut;
            iconIsMediaThumbnail = other.iconIsMediaThumbnail;
            isCut = other.isCut;
            iconState = other.iconState;
            other.iconBitmap = nullptr;
            other.iconBitmapSize = {};
        }
        return *this;
    }

    ~DesktopItem()
    {
        if (iconBitmap != nullptr)
        {
            DeleteObject(iconBitmap);
        }
    }
};

// ── FolderEntry ────────────────────────────

/**
 * @brief 文件夹条目
 * @details 表示文件夹映射组件中的一个文件或子目录条目，包含路径、图标、选择状态等信息
 */
struct FolderEntry
{
    std::wstring name;
    std::wstring fullPath;
    std::wstring typeName;
    bool isDirectory = false;
    FILETIME lastWriteTime{};
    std::optional<std::uint64_t> fileSize;
    int sysIconIndex = -1;
    HBITMAP iconBitmap = nullptr;
    SIZE iconBitmapSize{};
    bool selected = false;
    bool isCut = false;
    bool shortcutArrow = false;
    bool isShortcut = false;
    bool isApplicationShortcut = false;
    bool iconIsMediaThumbnail = false;
    IconState iconState = IconState::Loading;

    FolderEntry() = default;

    FolderEntry(const FolderEntry& other)
        : name(other.name),
          fullPath(other.fullPath),
          typeName(other.typeName),
          isDirectory(other.isDirectory),
          lastWriteTime(other.lastWriteTime),
          fileSize(other.fileSize),
          sysIconIndex(other.sysIconIndex),
          iconBitmap(nullptr),
          iconBitmapSize(other.iconBitmapSize),
          selected(other.selected),
          isCut(other.isCut),
          shortcutArrow(other.shortcutArrow),
          isShortcut(other.isShortcut),
          isApplicationShortcut(other.isApplicationShortcut),
          iconIsMediaThumbnail(other.iconIsMediaThumbnail),
          iconState(other.iconState)
    {
        if (other.iconBitmap != nullptr)
        {
            iconBitmap = CopyFolderEntryBitmap(other.iconBitmap, iconBitmapSize);
        }
    }

    FolderEntry& operator=(const FolderEntry& other)
    {
        if (this != &other)
        {
            if (iconBitmap != nullptr)
            {
                DeleteObject(iconBitmap);
                iconBitmap = nullptr;
                iconBitmapSize = {};
            }
            name = other.name;
            fullPath = other.fullPath;
            typeName = other.typeName;
            isDirectory = other.isDirectory;
            lastWriteTime = other.lastWriteTime;
            fileSize = other.fileSize;
            sysIconIndex = other.sysIconIndex;
            iconBitmapSize = other.iconBitmapSize;
            selected = other.selected;
            isCut = other.isCut;
            shortcutArrow = other.shortcutArrow;
            isShortcut = other.isShortcut;
            isApplicationShortcut = other.isApplicationShortcut;
            iconIsMediaThumbnail = other.iconIsMediaThumbnail;
            iconState = other.iconState;
            if (other.iconBitmap != nullptr)
            {
                iconBitmap = CopyFolderEntryBitmap(other.iconBitmap, iconBitmapSize);
            }
        }
        return *this;
    }

private:
    static HBITMAP CopyFolderEntryBitmap(HBITMAP source, SIZE& outSize)
    {
        if (source == nullptr) return nullptr;
        BITMAP bm{};
        if (GetObjectW(source, sizeof(bm), &bm) == 0) return nullptr;
        HDC screenDc = GetDC(nullptr);
        HDC srcDc = CreateCompatibleDC(screenDc);
        HDC dstDc = CreateCompatibleDC(screenDc);
        HBITMAP result = CreateCompatibleBitmap(screenDc, bm.bmWidth, bm.bmHeight);
        HBITMAP oldSrc = static_cast<HBITMAP>(SelectObject(srcDc, source));
        HBITMAP oldDst = static_cast<HBITMAP>(SelectObject(dstDc, result));
        BitBlt(dstDc, 0, 0, bm.bmWidth, bm.bmHeight, srcDc, 0, 0, SRCCOPY);
        SelectObject(srcDc, oldSrc);
        SelectObject(dstDc, oldDst);
        DeleteDC(srcDc);
        DeleteDC(dstDc);
        ReleaseDC(nullptr, screenDc);
        outSize = { bm.bmWidth, bm.bmHeight };
        return result;
    }

public:

    ~FolderEntry()
    {
        if (iconBitmap != nullptr)
        {
            DeleteObject(iconBitmap);
        }
    }

    FolderEntry(FolderEntry&& other) noexcept
        : name(std::move(other.name)),
          fullPath(std::move(other.fullPath)),
          typeName(std::move(other.typeName)),
          isDirectory(other.isDirectory),
          lastWriteTime(other.lastWriteTime),
          fileSize(other.fileSize),
          sysIconIndex(other.sysIconIndex),
          iconBitmap(other.iconBitmap),
          iconBitmapSize(other.iconBitmapSize),
          selected(other.selected),
          isCut(other.isCut),
          shortcutArrow(other.shortcutArrow),
          isShortcut(other.isShortcut),
          isApplicationShortcut(other.isApplicationShortcut),
          iconIsMediaThumbnail(other.iconIsMediaThumbnail),
          iconState(other.iconState)
    {
        other.iconBitmap = nullptr;
        other.iconBitmapSize = {};
    }

    FolderEntry& operator=(FolderEntry&& other) noexcept
    {
        if (this != &other)
        {
            if (iconBitmap != nullptr)
            {
                DeleteObject(iconBitmap);
            }
            name = std::move(other.name);
            fullPath = std::move(other.fullPath);
            typeName = std::move(other.typeName);
            isDirectory = other.isDirectory;
            lastWriteTime = other.lastWriteTime;
            fileSize = other.fileSize;
            sysIconIndex = other.sysIconIndex;
            iconBitmap = other.iconBitmap;
            iconBitmapSize = other.iconBitmapSize;
            selected = other.selected;
            isCut = other.isCut;
            shortcutArrow = other.shortcutArrow;
            isShortcut = other.isShortcut;
            isApplicationShortcut = other.isApplicationShortcut;
            iconIsMediaThumbnail = other.iconIsMediaThumbnail;
            iconState = other.iconState;
            other.iconBitmap = nullptr;
            other.iconBitmapSize = {};
        }
        return *this;
    }
};

/**
 * @brief 桌面组件
 * @details 表示桌面上的一个组件实例，可以是集合、文件分类、文件夹映射或 Lua 脚本组件。
 *          包含位置、尺寸、滚动状态及内部条目列表等完整状态信息
 */
struct DesktopWidget
{
    std::wstring id;
    DesktopWidgetType type = DesktopWidgetType::Collection;
    std::wstring title;
    std::wstring customTitle;
    std::wstring scriptTitle;
    // Empty means Demo Mode infers a category from the collection contents.
    std::wstring demoIconCategory;
    std::wstring sourceFolderPath;
    GridCell gridCell;
    GridSpan gridSpan;
    GridSpan minGridSpan{ 1, 1 };
    GridSpan maxGridSpan{ 0, 0 }; // 0 means unrestricted (up to the current grid page)
    RECT bounds{};
    float cellScale = 1.0f; // Runtime layout cache; recalculated by LayoutItems().
    bool selected = false;
    bool autoCollect = false;
    bool listMode = false;
    bool showDetails = false;
    bool detailShowModified = false;
    bool detailShowType = false;
    bool detailShowSize = false;
    float detailModifiedPosition =
        snowdesktop::list_detail_rules::kDefaultModifiedPosition;
    float detailTypePosition =
        snowdesktop::list_detail_rules::kDefaultTypePosition;
    float detailSizePosition =
        snowdesktop::list_detail_rules::kDefaultSizePosition;
    snowdesktop::list_detail_rules::Column contentSortColumn =
        snowdesktop::list_detail_rules::Column::None;
    bool contentSortAscending = true;
    bool showTitle = false;
    bool bottomBarHover = true;
    int scrollOffset = 0;
    int tabScrollOffset = 0;
    // Folder mappings share this order across their desktop, FileGroup and
    // Dock-popup hosts. -1 preserves an explicitly dragged/manual order.
    int folderSortMode = -1;
    bool folderSortAscending = true;
    std::wstring activeCategoryId;
    std::wstring packageId;        ///< Lua package UUID used by layouts/runtime
    std::wstring packageSourceProvider; ///< Package provider captured for recovery
    std::wstring packageSourceExternalItemId; ///< Provider item identity captured for recovery
    std::wstring packageSourceUrl; ///< Human-facing package source page
    bool showOnHoverOnly = false;
    bool keepWhenDesktopHidden = false;
    bool privacyMode = false;
    bool scrollContainerMode = false;
    bool largeFolderTitleless = false;
    // 组件锁定：锁定后不可拖动/缩放（删除仍可经菜单）。
    bool locked = false;
    // 自由摆放：不吸附网格，bounds = 网格位 + freeOffset。
    bool freePosition = false;
    int freeOffsetX = 0;
    int freeOffsetY = 0;
    // 自由摆放像素缩放：>0 时覆盖 gridSpan 派生的尺寸（物理像素）。
    int freeWidth = 0;
    int freeHeight = 0;
    bool userRenamed = false; // Compatibility mirror of !customTitle.empty().
    bool dateHeaders = false;
    bool showFileCategories = false;
    bool showSearchBox = false;
    std::vector<std::wstring> itemKeys;
    std::vector<std::wstring> childWidgetIds;
    std::vector<FolderEntry> folderEntries;
};

/** Dock 中的引用类型。Dock 只保存布局引用，不复制实际文件。 */
enum class DockEntryType
{
    DesktopItem,
    Collection,
    FolderMapping,
};

/**
 * @brief 主屏 Dock 条目。
 * @details DesktopItem 使用 layoutKey，Collection/FolderMapping 使用 widget id。
 *          DesktopItem 的 keepOnDesktop=true 表示 Ctrl“假复制”；
 *          Collection/FolderMapping 始终是唯一实例，进入 Dock 后不会保留桌面入口。
 */
struct DockEntry
{
    DockEntryType type = DockEntryType::DesktopItem;
    std::wstring reference;
    bool keepOnDesktop = false;
    bool selected = false;
    // Direct folder items and folder shortcuts have no persistent
    // FolderMapping widget, so their popup order belongs to the Dock entry.
    int folderSortMode =
        snowdesktop::folder_sort_rules::kName;
    bool folderSortAscending = true;
    std::vector<std::wstring> folderItemKeys;
    // Direct folder items have no source widget. Persist the popup display
    // options on the Dock entry so they can use the same list/detail view as
    // widget-backed folder popups.
    bool listMode = false;
    bool detailShowModified = false;
    bool detailShowType = false;
    bool detailShowSize = false;
    float detailModifiedPosition =
        snowdesktop::list_detail_rules::kDefaultModifiedPosition;
    float detailTypePosition =
        snowdesktop::list_detail_rules::kDefaultTypePosition;
    float detailSizePosition =
        snowdesktop::list_detail_rules::kDefaultSizePosition;
};

struct DockUsageRecord
{
    int launchCount = 0;
    int lastUsed = 0;
};

/**
 * @brief 桌面窗口句柄集合
 * @details 缓存桌面相关的重要窗口句柄，包括 Progman、DefView、ListView 等
 */
struct DesktopWindows
{
    HWND progman = nullptr;
    HWND defView = nullptr;
    HWND listView = nullptr;
    HWND host = nullptr;
    bool listViewWasVisible = false;
};

/**
 * @brief DefView 搜索结果
 * @details 存储通过 FindWindow 搜索 DefView 窗口的结果，并限定为
 * Explorer Shell 进程创建的真实桌面视图。
 */
struct DefViewSearch
{
    HWND defView = nullptr;
    HWND parent = nullptr;
    DWORD shellProcessId = 0;
};

/**
 * @brief 显示器枚举上下文
 * @details 在枚举显示器时传递的上下文参数，用于收集所有显示器的虚拟坐标和网格页面信息
 */
struct MonitorEnumContext
{
    int virtualLeft = 0;
    int virtualTop = 0;
    std::vector<GridPage>* pages = nullptr;
};
