#include "app.h"
#include "../settings_window.h"
#include "popup_window_pair_z_order.h"
#include "dock_taskbar_diagnostics.h"
#include "../shell_context_menu_invoke.h"
#include "../shell_context_menu_site.h"
#include "../menu_fluent_glyphs.h"
#include "../widget_package_image_cache.h"

// Shell New menu, desktop host restoration and protected-icon handling.

namespace
{
struct ShellMenuTrackerWindowContext
{
    HWND forwardingOwner = nullptr;
    WNDPROC originalProcedure = nullptr;
};

bool IsShellMenuOwnerMessage(UINT message)
{
    return message == WM_INITMENUPOPUP ||
        message == WM_DRAWITEM ||
        message == WM_MEASUREITEM ||
        message == WM_MENUCHAR;
}

LRESULT CALLBACK ShellMenuTrackerWindowProc(
    HWND hwnd,
    UINT message,
    WPARAM wParam,
    LPARAM lParam)
{
    auto* context = reinterpret_cast<ShellMenuTrackerWindowContext*>(
        GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (context &&
        IsShellMenuOwnerMessage(message) &&
        context->forwardingOwner &&
        IsWindow(context->forwardingOwner))
    {
        return SendMessageW(
            context->forwardingOwner,
            message,
            wParam,
            lParam);
    }

    if (context && context->originalProcedure)
    {
        return CallWindowProcW(
            context->originalProcedure,
            hwnd,
            message,
            wParam,
            lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}
}

DesktopApp::ShellPopupMenuLayerGuard::
ShellPopupMenuLayerGuard(DesktopApp& app)
    : app_(app),
      active_(!app.ShouldKeepFloatingPopupTopmostForShellMenu())
{
    if (active_)
        app_.BeginShellPopupMenuLayer();
}

DesktopApp::ShellPopupMenuLayerGuard::
~ShellPopupMenuLayerGuard()
{
    if (active_)
        app_.EndShellPopupMenuLayer();
}

UINT DesktopApp::TrackShellPopupMenuWithDesktopPump(
    HMENU menu,
    UINT flags,
    POINT screenPoint,
    HWND owner)
{
    if (!menu || !owner || !IsWindow(owner))
        return 0;

    HANDLE completedEvent = CreateEventW(
        nullptr, TRUE, FALSE, nullptr);
    if (!completedEvent)
    {
        WriteDiagnosticLogEntry(
            L"Native menu tracker event unavailable; menu was not opened");
        return 0;
    }

    std::atomic<UINT> selectedCommand{ 0 };
    const bool topmost =
        ShouldKeepFloatingPopupTopmostForShellMenu();
    shellPopupTrackerCancelRequested_.store(
        false, std::memory_order_release);
    std::thread tracker;
    try
    {
        tracker = std::thread([this,
            menu, flags, screenPoint, owner, topmost,
            completedEvent, &selectedCommand]() {
            const HRESULT comResult = CoInitializeEx(
                nullptr, COINIT_APARTMENTTHREADED);

            ShellMenuTrackerWindowContext windowContext{};
            windowContext.forwardingOwner = owner;
            HWND trackerOwner = CreateWindowExW(
                WS_EX_TOOLWINDOW |
                    (topmost ? WS_EX_TOPMOST : 0),
                L"STATIC",
                L"SnowDesktop Shell Menu Tracker",
                WS_POPUP,
                -32000,
                -32000,
                1,
                1,
                nullptr,
                nullptr,
                GetModuleHandleW(nullptr),
                nullptr);
            if (trackerOwner)
            {
                SetWindowLongPtrW(
                    trackerOwner,
                    GWLP_USERDATA,
                    reinterpret_cast<LONG_PTR>(&windowContext));
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR originalProcedure = SetWindowLongPtrW(
                    trackerOwner,
                    GWLP_WNDPROC,
                    reinterpret_cast<LONG_PTR>(
                        ShellMenuTrackerWindowProc));
                if (originalProcedure ||
                    GetLastError() == ERROR_SUCCESS)
                {
                    windowContext.originalProcedure =
                        reinterpret_cast<WNDPROC>(originalProcedure);
                }
                else
                {
                    SetWindowLongPtrW(
                        trackerOwner,
                        GWLP_USERDATA,
                        0);
                    DestroyWindow(trackerOwner);
                    trackerOwner = nullptr;
                }
            }

            UINT command = 0;
            if (trackerOwner)
            {
                shellPopupTrackerOwnerHwnd_.store(
                    trackerOwner, std::memory_order_release);
                ShowWindow(trackerOwner, SW_SHOWNA);
                SetForegroundWindow(trackerOwner);
                if (!shellPopupTrackerCancelRequested_.load(
                        std::memory_order_acquire))
                {
                    command = TrackPopupMenuEx(
                        menu, flags,
                        screenPoint.x, screenPoint.y,
                        trackerOwner, nullptr);
                }
                shellPopupTrackerOwnerHwnd_.store(
                    nullptr, std::memory_order_release);
                DestroyWindow(trackerOwner);
            }
            else
            {
                WriteDiagnosticLogEntry(
                    L"Native menu tracker owner window unavailable; menu was not opened");
            }
            selectedCommand.store(
                command, std::memory_order_release);
            SetEvent(completedEvent);
            if (SUCCEEDED(comResult))
                CoUninitialize();
        });
    }
    catch (...)
    {
        CloseHandle(completedEvent);
        WriteDiagnosticLogEntry(
            L"Native menu tracker thread unavailable; menu was not opened");
        return 0;
    }

    bool quitPending = false;
    WPARAM quitCode = 0;
    bool waitFailed = false;
    while (WaitForSingleObject(completedEvent, 0) !=
        WAIT_OBJECT_0)
    {
        HANDLE waitHandles[2]{ completedEvent, nullptr };
        DWORD handleCount = 1;
        HANDLE animationWait =
            uiAnimationScheduler_.WaitHandle();
        if (animationWait)
            waitHandles[handleCount++] = animationWait;

        const DWORD waitResult = MsgWaitForMultipleObjectsEx(
            handleCount,
            waitHandles,
            INFINITE,
            QS_ALLINPUT,
            MWMO_INPUTAVAILABLE);
        if (waitResult == WAIT_FAILED)
        {
            waitFailed = true;
            shellPopupTrackerCancelRequested_.store(
                true, std::memory_order_release);
            const HWND trackerOwner =
                shellPopupTrackerOwnerHwnd_.load(
                    std::memory_order_acquire);
            if (trackerOwner && IsWindow(trackerOwner))
                SendMessageW(trackerOwner, WM_CANCELMODE, 0, 0);
            break;
        }
        if (waitResult == WAIT_OBJECT_0)
            break;

        const bool animationWasReady =
            animationWait &&
            waitResult == WAIT_OBJECT_0 + 1;
        MSG message{};
        unsigned processedMessages = 0;
        while (processedMessages < 64 &&
            PeekMessageW(
                &message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                quitPending = true;
                quitCode = message.wParam;
                shellPopupTrackerCancelRequested_.store(
                    true, std::memory_order_release);
                const HWND trackerOwner =
                    shellPopupTrackerOwnerHwnd_.load(
                        std::memory_order_acquire);
                if (trackerOwner && IsWindow(trackerOwner))
                {
                    SendMessageW(
                        trackerOwner, WM_CANCELMODE, 0, 0);
                }
                ++processedMessages;
                continue;
            }
            const bool settingsMessageHandled =
                settingsWindow_ &&
                (settingsWindow_->PreTranslateMessage(&message) ||
                    settingsWindow_->ProcessTabNavigation(&message));
            if (!settingsMessageHandled)
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            FlushPendingCompositionCommit();
            FlushPendingQuickNavigationCompositionCommit();
            ++processedMessages;
        }

        if (animationWait &&
            (animationWasReady ||
                WaitForSingleObject(animationWait, 0) ==
                    WAIT_OBJECT_0))
        {
            uiAnimationScheduler_.DispatchDue();
            FlushPendingCompositionCommit();
            FlushPendingQuickNavigationCompositionCommit();
        }
    }

    if (waitFailed &&
        WaitForSingleObject(completedEvent, 1000) !=
            WAIT_OBJECT_0)
    {
        WriteDiagnosticLogEntry(
            L"Native menu tracker did not stop after wait failure");
    }
    tracker.join();
    const UINT command = selectedCommand.load(
        std::memory_order_acquire);
    shellPopupTrackerCancelRequested_.store(
        false, std::memory_order_release);
    CloseHandle(completedEvent);
    PostMessageW(owner, WM_NULL, 0, 0);
    if (quitPending)
        PostQuitMessage(static_cast<int>(quitCode));
    return command;
}

BOOL DesktopApp::InvokeShellMenuCommand(
    IContextMenu* menu, CMINVOKECOMMANDINFOEX& invoke,
    snowdesktop::ShellContextMenuSite* site)
{
    if (!menu)
        return FALSE;

    // The tracker has already destroyed its foreground window. The tray
    // control is hidden and NOACTIVATE; reuse the persistent input proxy so
    // elevation/extension dialogs have an activatable owner that outlives
    // InvokeCommand, including verbs that open a modeless window.
    const HWND owner = inputHwnd_ && IsWindow(inputHwnd_)
        ? inputHwnd_ : ShellDialogOwnerHwnd();
    invoke.hwnd = owner;
    if (site)
        site->SetInvocationOwner(owner);

    snowdesktop::UiAnimationScheduler::MessagePumpScope pump(
        uiAnimationScheduler_, [this]() {
            FlushPendingCompositionCommit();
            FlushPendingQuickNavigationCompositionCommit();
        });
    if (!pump.IsAvailable())
        WriteDiagnosticLogEntry(L"Shell invocation animation pump unavailable");

    const bool foregroundReady = FocusKeyboardWindow(
        owner, true, L"Shell command owner");
    wchar_t message[224]{};
    swprintf_s(message,
        L"Shell command begin owner=%p foregroundReady=%d animationPump=%d verb=%p",
        owner, foregroundReady, pump.IsAvailable(), invoke.lpVerb);
    WriteDiagnosticLogEntry(message);
    const BOOL result = SafeInvokeCommand(
        menu, reinterpret_cast<LPCMINVOKECOMMANDINFO>(&invoke));
    WriteDiagnosticLogEntry(L"Shell command returned");
    return result;
}

void DesktopApp::ShowNewMenuAndInvoke(POINT screenPoint, const std::wstring& targetDir)
{
    // Remember where the user right-clicked. Files created by this menu then
    // land under the cursor instead of the first free cell the reload finds.
    // Only the desktop itself participates; folder surfaces place their own
    // entries through the folder placement path.
    pendingNewItemPlacement_ = false;
    {
        wchar_t desktopDir[MAX_PATH]{};
        if (!targetDir.empty() &&
            SHGetSpecialFolderPathW(nullptr, desktopDir,
                CSIDL_DESKTOPDIRECTORY, FALSE) &&
            CompareStringOrdinal(targetDir.c_str(), -1, desktopDir, -1,
                TRUE) == CSTR_EQUAL)
        {
            POINT clientPoint = screenPoint;
            ScreenToClient(hwnd_, &clientPoint);
            const GridCell cell = CellFromPoint(clientPoint);
            if (!cell.pageId.empty())
            {
                pendingNewItemPlacement_ = true;
                pendingNewItemCell_ = cell;
                pendingNewItemExistingKeys_ = SnapshotDesktopKeys();
                pendingNewItemTick_ = GetTickCount();
            }
        }
    }
    ComPtr<IContextMenu> ctxMenu;
    if (FAILED(CoCreateInstance(CLSID_NewMenu, nullptr, CLSCTX_INPROC_SERVER,
        IID_IContextMenu, reinterpret_cast<void**>(ctxMenu.GetAddressOf()))) || !ctxMenu)
        return;

    ComPtr<IShellExtInit> shellExtInit;
    if (FAILED(ctxMenu.As(&shellExtInit)) || !shellExtInit)
        return;

    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(targetDir.c_str(), nullptr, &pidl, 0, nullptr)) || pidl == nullptr)
        return;

    HRESULT hr = shellExtInit->Initialize(pidl, nullptr, 0);
    ILFree(pidl);
    if (FAILED(hr)) return;

    HMENU tmpMenu = CreatePopupMenu();
    if (!tmpMenu) return;
    hr = ctxMenu->QueryContextMenu(tmpMenu, 0, 1, 0x7FFF, CMF_NORMAL);
    if (FAILED(hr)) { DestroyMenu(tmpMenu); return; }

    HMENU newSub = GetSubMenu(tmpMenu, 0);
    if (!newSub) { DestroyMenu(tmpMenu); return; }

    ctxMenu.As(&newMenuContextMenu_);
    const HWND menuOwner = ShellDialogOwnerHwnd();
    SetForegroundWindow(menuOwner);
    UINT cmd = 0;
    {
        ShellPopupMenuLayerGuard shellMenuLayer(*this);
        cmd = TrackShellPopupMenuWithDesktopPump(
            newSub,
            TPM_RETURNCMD | TPM_LEFTALIGN | TPM_LEFTBUTTON,
            screenPoint, menuOwner);
    }
    newMenuContextMenu_.Reset();

    if (cmd != 0 && cmd >= 1)
    {
        CMINVOKECOMMANDINFOEX invoke{};
        invoke.cbSize = sizeof(invoke);
        invoke.fMask = CMIC_MASK_UNICODE;
        invoke.hwnd = ShellDialogOwnerHwnd();
        invoke.lpVerb = MAKEINTRESOURCEA(cmd - 1);
        invoke.lpVerbW = MAKEINTRESOURCEW(cmd - 1);
        std::string invocationDirectoryA;
        snowdesktop::SetShellInvocationDirectory(
            invoke, targetDir, invocationDirectoryA);
        invoke.nShow = SW_SHOWNORMAL;
        InvokeShellMenuCommand(ctxMenu.Get(), invoke);
    }

    for (int i = GetMenuItemCount(tmpMenu) - 1; i >= 0; --i)
    {
        if (GetSubMenu(tmpMenu, i) == nullptr)
            RemoveMenu(tmpMenu, i, MF_BYPOSITION);
    }
    DestroyMenu(tmpMenu);
    RestoreDesktopWindowLayer();
    RestoreInteractionInputFocus();
}


namespace
{
// ── Real file-type icons for the "New" cascade ──────────────────────────
//
// The Shell new menu only names its entries after a file extension ("DOC",
// "PPTX", "XLS"). Drawing one shared document glyph for all of them makes the
// rows hard to tell apart, while Explorer shows the registered type icon in
// full colour. Ask the Shell for that icon per extension and hand the pixels
// to the menu's image path, so every row carries its real, distinguishable
// icon. Falls back to the shared glyph when no icon is registered.

// Rasterise an HICON into premultiplied BGRA pixels for menu_icon.
bool IconToPixels(HICON icon, int size, std::vector<std::uint8_t>& pixels)
{
    if (!icon || size <= 0) return false;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;   // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* raw = nullptr;
    HBITMAP dib = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &raw,
        nullptr, 0);
    if (!dib || !raw)
    {
        if (dib) DeleteObject(dib);
        return false;
    }
    bool ok = false;
    if (HDC dc = CreateCompatibleDC(nullptr))
    {
        HGDIOBJ previous = SelectObject(dc, dib);
        std::memset(raw, 0, static_cast<size_t>(size) * size * 4);
        ok = DrawIconEx(dc, 0, 0, icon, size, size, 0, nullptr,
            DI_NORMAL) != FALSE;
        SelectObject(dc, previous);
        DeleteDC(dc);
    }
    if (ok)
    {
        const auto* source = static_cast<const std::uint8_t*>(raw);
        pixels.assign(source,
            source + static_cast<size_t>(size) * size * 4);
        // The Shell hands back straight alpha; the menu blends premultiplied.
        for (size_t offset = 0; offset + 3 < pixels.size(); offset += 4)
        {
            const unsigned alpha = pixels[offset + 3];
            for (size_t channel = 0; channel < 3; ++channel)
                pixels[offset + channel] = static_cast<std::uint8_t>(
                    (pixels[offset + channel] * alpha + 127) / 255);
        }
    }
    DeleteObject(dib);
    return ok;
}

// Source resolution for menu icons. Rasterising a Shell icon straight into
// the final 18 px slot made low-resolution types (their registered icon only
// carries a 16 px image) look thin and half-drawn, so capture at a fixed
// larger size and let the menu's scaler reduce it with interpolation.
constexpr int kIconSourcePixels = 32;

// Build the icon for one extension through the Shell association database.
bool LoadTypeIconPixels(const std::wstring& extension,
    std::vector<std::uint8_t>& pixels)
{
    if (extension.size() < 2 || extension[0] != L'.') return false;
    // A synthetic path is enough: SHGFI_USEFILEATTRIBUTES resolves the icon
    // from the extension alone, exactly as Explorer's own New menu does, and
    // no such file has to exist on disk.
    const std::wstring probePath = L"C:\\__SnowDesktopType__" + extension;
    SHFILEINFOW info{};
    if (!SHGetFileInfoW(probePath.c_str(), FILE_ATTRIBUTE_NORMAL, &info,
            sizeof(info),
            SHGFI_ICON | SHGFI_USEFILEATTRIBUTES | SHGFI_LARGEICON) ||
        !info.hIcon)
        return false;
    const bool ok = IconToPixels(info.hIcon, kIconSourcePixels, pixels);
    DestroyIcon(info.hIcon);
    return ok;
}

// Same treatment for the two Shell-defined entries: a directory for "folder"
// and a synthetic .lnk for "shortcut". Using the registered icons keeps every
// row in one visual language instead of mixing colour bitmaps with
// monochrome Fluent glyphs.
bool LoadShellEntryPixels(bool directory, std::vector<std::uint8_t>& pixels)
{
    const std::wstring probePath = directory
        ? L"C:\\__SnowDesktopFolder__"
        : L"C:\\__SnowDesktopShortcut__.lnk";
    SHFILEINFOW info{};
    if (!SHGetFileInfoW(probePath.c_str(),
            directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL,
            &info, sizeof(info),
            SHGFI_ICON | SHGFI_USEFILEATTRIBUTES | SHGFI_LARGEICON) ||
        !info.hIcon)
        return false;
    const bool ok = IconToPixels(info.hIcon, kIconSourcePixels, pixels);
    DestroyIcon(info.hIcon);
    return ok;
}
} // namespace

// 系统"新建"级联使用私有命令区间，避开宿主 41000+ 的菜单命令。
static constexpr UINT kShellNewCommandFirst = 0x10000;
static constexpr UINT kShellNewCommandLast =
    kShellNewCommandFirst + 0x7FFE;

bool DesktopApp::AttachShellNewSubmenu(HMENU parentMenu, POINT screenPoint,
    const std::wstring& targetDir, int insertPosition)
{
    // 子菜单的所有权随后交归 parentMenu，这里只清掉上一轮残留的句柄。
    ReleaseShellNewSubmenu();
    if (!parentMenu || targetDir.empty()) return false;

    // 记录点击位置，新建出来的文件落到光标处而不是第一个空位。
    pendingNewItemPlacement_ = false;
    {
        POINT clientPoint = screenPoint;
        ScreenToClient(hwnd_, &clientPoint);
        const GridCell cell = CellFromPoint(clientPoint);
        if (!cell.pageId.empty())
        {
            pendingNewItemPlacement_ = true;
            pendingNewItemCell_ = cell;
            pendingNewItemExistingKeys_ = SnapshotDesktopKeys();
            pendingNewItemTick_ = GetTickCount();
        }
    }

    ComPtr<IContextMenu> ctxMenu;
    if (FAILED(CoCreateInstance(CLSID_NewMenu, nullptr,
            CLSCTX_INPROC_SERVER, IID_IContextMenu,
            reinterpret_cast<void**>(ctxMenu.GetAddressOf()))) || !ctxMenu)
    {
        pendingNewItemPlacement_ = false;
        return false;
    }
    ComPtr<IShellExtInit> shellExtInit;
    if (FAILED(ctxMenu.As(&shellExtInit)) || !shellExtInit)
    {
        pendingNewItemPlacement_ = false;
        return false;
    }
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(targetDir.c_str(), nullptr, &pidl,
            0, nullptr)) || pidl == nullptr)
    {
        pendingNewItemPlacement_ = false;
        return false;
    }
    HRESULT hr = shellExtInit->Initialize(pidl, nullptr, 0);
    ILFree(pidl);
    if (FAILED(hr))
    {
        pendingNewItemPlacement_ = false;
        return false;
    }

    HMENU root = CreatePopupMenu();
    if (!root)
    {
        pendingNewItemPlacement_ = false;
        return false;
    }
    hr = ctxMenu->QueryContextMenu(root, 0, kShellNewCommandFirst,
        kShellNewCommandLast, CMF_NORMAL);
    if (FAILED(hr))
    {
        DestroyMenu(root);
        pendingNewItemPlacement_ = false;
        return false;
    }
    HMENU cascade = GetSubMenu(root, 0);
    if (!cascade)
    {
        DestroyMenu(root);
        pendingNewItemPlacement_ = false;
        return false;
    }
    // The Shell new menu fills itself lazily: QueryContextMenu only lays out the
    // skeleton and the real file-type rows appear once the popup receives
    // WM_INITMENUPOPUP. A native tracker sends that; rendering the cascade
    // ourselves does not. Forward the message to the Shell context directly so
    // the cascade is populated before the custom menu reads it (measured: the
    // cascade goes from one placeholder row to the full file-type list).
    {
        ComPtr<IContextMenu2> messages;
        if (FAILED(ctxMenu.As(&messages)) || !messages)
        {
            DestroyMenu(cascade);
            DestroyMenu(root);
            pendingNewItemPlacement_ = false;
            return false;
        }
        messages->HandleMenuMsg(WM_INITMENUPOPUP,
            reinterpret_cast<WPARAM>(cascade), 0);
    }
    // Reject a cascade that still holds nothing but placeholders, so the caller
    // can fall back to the native popup instead of drawing an empty menu.
    {
        bool hasReadableRow = false;
        for (int index = 0; index < GetMenuItemCount(cascade); ++index)
        {
            wchar_t label[256]{};
            MENUITEMINFOW probe{sizeof(probe)};
            probe.fMask = MIIM_STRING | MIIM_FTYPE;
            probe.dwTypeData = label;
            probe.cch = static_cast<UINT>(std::size(label));
            if (!GetMenuItemInfoW(cascade, static_cast<UINT>(index), TRUE,
                    &probe))
                continue;
            if (probe.fType & MFT_SEPARATOR) continue;
            if (label[0] != 0)
            {
                hasReadableRow = true;
                break;
            }
        }
        if (!hasReadableRow)
        {
            DestroyMenu(cascade);
            DestroyMenu(root);
            pendingNewItemPlacement_ = false;
            return false;
        }
    }
    // RemoveMenu 只摘除条目，不会销毁子菜单；随后 root 可以安全释放。
    RemoveMenu(root, 0, MF_BYPOSITION);
    DestroyMenu(root);

    // Give every row a distinguishable icon, all from the Shell's registered
    // type icons so folder, shortcut and file types share one visual language.
    const auto applyShellIcon =
        [&](UINT command, std::vector<std::uint8_t> pixels) -> bool
    {
        if (pixels.empty()) return false;
        snowdesktop::widget_runtime::PackageImageSource source;
        source.pixels = std::move(pixels);
        source.width = static_cast<std::uint32_t>(kIconSourcePixels);
        source.height = static_cast<std::uint32_t>(kIconSourcePixels);
        source.stride = static_cast<std::uint32_t>(kIconSourcePixels) * 4;
        SetMenuItemImage(cascade, command, source);
        return true;
    };
    for (int index = 0; index < GetMenuItemCount(cascade); ++index)
    {
        MENUITEMINFOW probe{sizeof(probe)};
        probe.fMask = MIIM_ID | MIIM_SUBMENU | MIIM_FTYPE;
        if (!GetMenuItemInfoW(cascade, static_cast<UINT>(index), TRUE,
                &probe) || (probe.fType & MFT_SEPARATOR))
            continue;
        if (probe.hSubMenu) continue;
        if (probe.wID < kShellNewCommandFirst ||
            probe.wID > kShellNewCommandLast)
            continue;
        char verb[128]{};
        if (FAILED(ctxMenu->GetCommandString(
                probe.wID - kShellNewCommandFirst, GCS_VERBA, nullptr,
                verb, sizeof(verb))))
            verb[0] = '\0';
        std::vector<std::uint8_t> pixels;
        if (lstrcmpiA(verb, "NewFolder") == 0)
        {
            if (LoadShellEntryPixels(true, pixels) &&
                applyShellIcon(probe.wID, std::move(pixels)))
                continue;
            SetMenuItemIcon(cascade, probe.wID,
                snowdesktop::menu_fluent_glyphs::kDesktopFiles,
                MenuIconFont::FluentRegular);
            continue;
        }
        if (lstrcmpiA(verb, "NewLink") == 0)
        {
            if (LoadShellEntryPixels(false, pixels) &&
                applyShellIcon(probe.wID, std::move(pixels)))
                continue;
            SetMenuItemIcon(cascade, probe.wID,
                snowdesktop::menu_fluent_glyphs::kLinkAdd,
                MenuIconFont::FluentRegular);
            continue;
        }
        // The verb is the file extension for regular type entries.
        if (verb[0] == '.' &&
            LoadTypeIconPixels(Utf8ToWide(verb), pixels) &&
            applyShellIcon(probe.wID, std::move(pixels)))
            continue;
        SetMenuItemIcon(cascade, probe.wID, L"\uF394",
            MenuIconFont::FluentRegular);
    }

    ctxMenu.As(&newMenuContextMenu_);
    MENUITEMINFOW item{sizeof(item)};
    item.fMask = MIIM_ID | MIIM_SUBMENU | MIIM_STRING | MIIM_STATE;
    item.wID = kContextNewMenu;
    item.hSubMenu = cascade;
    item.dwTypeData = const_cast<wchar_t*>(_LW("app.menu.new"));
    item.fState = MFS_ENABLED;
    if (!InsertMenuItemW(parentMenu, static_cast<UINT>(insertPosition), TRUE,
            &item))
    {
        DestroyMenu(cascade);
        newMenuContextMenu_.Reset();
        pendingNewItemPlacement_ = false;
        return false;
    }
    shellNewSubmenu_ = cascade;
    SetMenuItemIcon(parentMenu, kContextNewMenu,
        snowdesktop::menu_fluent_glyphs::kNewItem,
        MenuIconFont::FluentRegular);
    return true;
}

bool DesktopApp::InvokeAttachedShellNewCommand(UINT command)
{
    if (!shellNewSubmenu_ || !newMenuContextMenu_) return false;
    if (command < kShellNewCommandFirst || command > kShellNewCommandLast)
        return false;
    MENUITEMINFOW info{sizeof(info)};
    info.fMask = MIIM_STATE | MIIM_SUBMENU;
    if (!GetMenuItemInfoW(shellNewSubmenu_, command, FALSE, &info))
        return false;
    if (info.hSubMenu || (info.fState & (MFS_DISABLED | MFS_GRAYED)))
        return false;

    wchar_t desktopPath[MAX_PATH]{};
    if (!SHGetSpecialFolderPathW(nullptr, desktopPath,
            CSIDL_DESKTOPDIRECTORY, FALSE))
        return false;
    CMINVOKECOMMANDINFOEX invoke{};
    invoke.cbSize = sizeof(invoke);
    invoke.fMask = CMIC_MASK_UNICODE;
    invoke.hwnd = ShellDialogOwnerHwnd();
    invoke.lpVerb = MAKEINTRESOURCEA(command - kShellNewCommandFirst);
    invoke.lpVerbW = MAKEINTRESOURCEW(command - kShellNewCommandFirst);
    std::string invocationDirectoryA;
    snowdesktop::SetShellInvocationDirectory(invoke, desktopPath,
        invocationDirectoryA);
    invoke.nShow = SW_SHOWNORMAL;
    InvokeShellMenuCommand(newMenuContextMenu_.Get(), invoke);
    return true;
}

void DesktopApp::ReleaseShellNewSubmenu()
{
    // 子菜单是 parentMenu 的子项，随 parentMenu 一起销毁；这里只放弃引用。
    shellNewSubmenu_ = nullptr;
    newMenuContextMenu_.Reset();
}

/**
 * @brief 通过 Shell IContextMenu 显示桌面的系统背景右键菜单。
 *        使用 desktopFolder_->CreateViewObject 获取桌面文件夹的
 *        IContextMenu 接口，显示系统提供的背景菜单（如显示设置、个性化等）。
 * @param screenPoint 菜单弹出的屏幕坐标。
 */
void DesktopApp::ShowDesktopBackgroundContextMenu(POINT screenPoint)
{
    const HWND menuOwner = ShellDialogOwnerHwnd();
    snowdesktop::ShellContextMenuSite menuSite;
    menuSite.Initialize(desktopFolder_.Get(), menuOwner);
    HWND shellOwner = menuSite.HostWindow()
        ? menuSite.HostWindow() : menuOwner;
    ComPtr<IContextMenu> contextMenu;
    HRESULT hr = desktopFolder_->CreateViewObject(shellOwner, IID_IContextMenu,
        reinterpret_cast<void**>(contextMenu.GetAddressOf()));
    if (FAILED(hr) || !contextMenu)
        return;
    menuSite.Attach(contextMenu.Get());

    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    constexpr UINT kFirstCmd = 1;
    constexpr UINT kLastCmd = 0x7FFF;
    hr = contextMenu->QueryContextMenu(menu, 0, kFirstCmd, kLastCmd,
        CMF_NORMAL | CMF_SYNCCASCADEMENU);
    if (FAILED(hr)) { DestroyMenu(menu); RestoreDesktopWindowLayer(); return; }

    contextMenu.As(&activeContextMenu2_);
    contextMenu.As(&activeContextMenu3_);

    SetForegroundWindow(menuOwner);
    ShellPopupMenuLayerGuard shellMenuLayer(*this);
    UINT cmd = TrackShellPopupMenuWithDesktopPump(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
        screenPoint, menuOwner);

    activeContextMenu2_.Reset();
    activeContextMenu3_.Reset();

    if (cmd != 0)
    {
        const std::wstring invocationDirectory =
            snowdesktop::DesktopShellInvocationDirectory();
        CMINVOKECOMMANDINFOEX invoke{};
        invoke.cbSize = sizeof(invoke);
        invoke.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
        invoke.hwnd = ShellDialogOwnerHwnd();
        invoke.lpVerb = MAKEINTRESOURCEA(cmd - kFirstCmd);
        invoke.lpVerbW = MAKEINTRESOURCEW(cmd - kFirstCmd);
        std::string invocationDirectoryA;
        snowdesktop::SetShellInvocationDirectory(
            invoke, invocationDirectory, invocationDirectoryA);
        invoke.nShow = SW_SHOWNORMAL;
        invoke.ptInvoke = screenPoint;
        InvokeShellMenuCommand(contextMenu.Get(), invoke, &menuSite);
        RequestShellRefresh();
    }
    DestroyMenu(menu);
    RestoreDesktopWindowLayer();
    if (cmd == 0)
        RestoreInteractionInputFocus();
}

/**
 * @brief 恢复桌面窗口的 Z 序层次位置。
 *        菜单弹出后可能改变窗口 Z 序，此方法将窗口恢复到正确的位置。
 *        有父窗口时置顶（HWND_TOP），无父窗口时置底（HWND_BOTTOM）。
 */
void DesktopApp::RestoreDesktopWindowLayer()
{
    ApplyFloatingDockLayerPolicy();
    ApplyFloatingPopupLayerPolicy();
    if (!hwnd_ || !IsWindow(hwnd_))
        return;
    POINT origin{ virtualLeft_, virtualTop_ };
    HWND parent = GetParent(hwnd_);
    if (parent)
    {
        ScreenToClient(parent, &origin);
        SetWindowPos(hwnd_, HWND_TOP, origin.x, origin.y, virtualWidth_, virtualHeight_, SWP_NOACTIVATE);
    }
    else
    {
        SetWindowPos(hwnd_, HWND_BOTTOM, virtualLeft_, virtualTop_, virtualWidth_, virtualHeight_, SWP_NOACTIVATE);
    }
}

void DesktopApp::ApplyFloatingDockLayerPolicy()
{
    for (const auto& host : persistentDockHosts_)
        if (host)
            ApplyFloatingDockLayerPolicy(*host);
}

void DesktopApp::ApplyFloatingDockLayerPolicy(
    PersistentDockHost& host)
{
    if (!host.active || !host.hwnd ||
        !IsWindow(host.hwnd))
        return;
    if (dockWindowTransitionLayerUpdateActive_)
        return;
    const bool wasTopmost =
        snowdesktop::popup_window_pair_z_order::IsTopmost(host.hwnd);
    dockWindowTransitionLayerUpdateActive_ = true;
    struct LayerUpdateScope final
    {
        bool& active;
        ~LayerUpdateScope() { active = false; }
    } layerUpdateScope{dockWindowTransitionLayerUpdateActive_};
    const HWND transitionWindow = dockWindowTransition_
        ? dockWindowTransition_->GetPresentationWindow() : nullptr;
    const HWND navigationWindow =
        quickNavigationInvocationSource_ == QuickNavigationInvocationSource::DockSearch &&
        quickNavigationAnimation_.IsAnimating()
            ? quickNavigationHwnd_ : nullptr;
    RECT dockBounds{};
    const bool hasDockBounds = GetWindowRect(host.hwnd, &dockBounds) != FALSE;
    const auto intersectsPresentation = [&dockBounds, hasDockBounds](HWND window) {
        RECT bounds{}, overlap{};
        return hasDockBounds && window && IsWindow(window) &&
            GetWindowRect(window, &bounds) &&
            IntersectRect(&overlap, &bounds, &dockBounds);
    };
    const bool intersectsTransition = intersectsPresentation(transitionWindow);
    const bool intersectsNavigation = intersectsPresentation(navigationWindow);
    if ((intersectsTransition || intersectsNavigation) && ShouldShowPersistentDockHost(host) &&
        IsWindowVisible(host.hwnd))
    {
        // Borrow the presentation band without changing the Dock's summon,
        // input or focus state. Always move the content/backdrop as a pair.
        host.backdrop.SetPopupWindowPairZOrder(
            host.hwnd, HWND_TOPMOST, true);
        if (!wasTopmost)
            snowdesktop::dock_taskbar_diagnostics::Record(
                L"dock-promoted-for-animation", host.hwnd);
        const HWND nextWindow = GetWindow(host.hwnd, GW_HWNDNEXT);
        const HWND pairEnd = host.backdrop.IsBackdropWindow(nextWindow)
            ? nextWindow : host.hwnd;
        // An already-topmost pair deliberately does not raise itself above
        // menus on policy refresh. Lower the transition below its complete
        // pair instead of inserting it between the content and glass helper.
        if (intersectsTransition &&
            snowdesktop::popup_window_pair_z_order::IsTopmost(pairEnd) &&
            !snowdesktop::popup_window_pair_z_order::IsAbove(
                pairEnd, transitionWindow))
        {
            SetWindowPos(transitionWindow, pairEnd, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                    SWP_NOOWNERZORDER);
        }
        if (intersectsNavigation &&
            snowdesktop::popup_window_pair_z_order::IsTopmost(pairEnd) &&
            !snowdesktop::popup_window_pair_z_order::IsAbove(pairEnd, navigationWindow))
        {
            // Quick Navigation has a separate glass HWND. Lower its complete
            // pair, only when necessary, so another Dock already above it is
            // never crossed while processing a later host. Reordering leaves
            // keyboard focus alone; the native edit is transparent in motion.
            quickNavBackdropCompositor_.SetPopupWindowPairZOrder(
                navigationWindow, pairEnd, true);
        }
        ApplyDragPreviewLayerPolicy();
        return;
    }
    const bool promoted =
        IsPersistentDockHostEffectivelyFloating(host);
    const bool systemShowDesktopGuard =
        systemShowDesktopDockLayerGuardActive_ &&
        ShouldShowPersistentDockHost(host);

    if (!promoted && !systemShowDesktopGuard)
    {
        // A desktop-band Dock is still a top-level no-activate window. Place
        // it immediately above Explorer's desktop host and therefore below
        // every ordinary application, while preserving the same HWND and
        // compositor resources used by floating mode.
        HWND insertAfter = nullptr;
        const HWND desktopHost =
            desktopWindows_.host && IsWindow(desktopWindows_.host)
                ? desktopWindows_.host : nullptr;
        if (desktopHost)
        {
            insertAfter = GetWindow(desktopHost, GW_HWNDPREV);
            while (insertAfter)
            {
                wchar_t className[96]{};
                GetClassNameW(
                    insertAfter, className,
                    static_cast<int>(std::size(className)));
                if (!IsPersistentDockHostWindow(insertAfter) &&
                    _wcsicmp(
                        className,
                        L"SnowDesktopBackdropWindow") != 0)
                {
                    break;
                }
                insertAfter = GetWindow(
                    insertAfter, GW_HWNDPREV);
            }
        }
        host.backdrop.SetPopupWindowPairZOrder(
            host.hwnd,
            // HWND_TOP keeps an already-topmost content window in its band.
            // If Explorer's desktop anchor is unavailable, explicitly demote.
            insertAfter ? insertAfter : HWND_NOTOPMOST,
            false);
        if (wasTopmost)
            snowdesktop::dock_taskbar_diagnostics::Record(
                L"dock-returned-to-desktop-band", host.hwnd);
        return;
    }

    const bool shouldBeTopmost = systemShowDesktopGuard ||
        snowdesktop::floating_dock_rules::
            ShouldFloatingDockBeTopmost(
                promoted,
                shellPopupMenuLayerDepth_);
    host.backdrop.SetPopupWindowPairZOrder(
        host.hwnd,
        shouldBeTopmost
            ? HWND_TOPMOST : HWND_NOTOPMOST,
        shouldBeTopmost);
    if (wasTopmost != shouldBeTopmost)
        snowdesktop::dock_taskbar_diagnostics::Record(
            systemShowDesktopGuard ? L"dock-show-desktop-band" : L"dock-normal-layer-policy",
            host.hwnd);
    ApplyDragPreviewLayerPolicy();
}

bool DesktopApp::ShouldKeepFloatingPopupTopmostForShellMenu() const
{
    return IsCollectionPopupHostedByFloatingWindow() &&
        floatingPopupHwnd_ &&
        IsWindow(floatingPopupHwnd_) &&
        IsWindowVisible(floatingPopupHwnd_);
}

void DesktopApp::BeginShellPopupMenuLayer()
{
    // Flush the frame that opened the native menu before its tracking thread
    // takes pointer capture. The desktop pump remains live for the session.
    FlushPendingCompositionCommit();
    FlushPendingQuickNavigationCompositionCommit();
    ++shellPopupMenuLayerDepth_;
    if (shellPopupMenuLayerDepth_ == 1)
    {
        if (shellHoverTraceActive_)
            FlushShellHoverTrace();
        BeginShellHoverTrace();
    }
    RecordShellHoverTrace(
        ShellHoverTraceEvent::MenuBegin);
    ApplyFloatingDockLayerPolicy();
    ApplyFloatingPopupLayerPolicy();
}

void DesktopApp::EndShellPopupMenuLayer()
{
    RecordShellHoverTrace(
        ShellHoverTraceEvent::MenuEnd);
    if (shellPopupMenuLayerDepth_ > 0)
        --shellPopupMenuLayerDepth_;
    else
        shellPopupMenuLayerDepth_ = 0;
    if (shellPopupMenuLayerDepth_ == 0)
        shellHoverTraceMenuEndTick_ = GetTickCount64();
    ApplyFloatingDockLayerPolicy();
    ApplyFloatingPopupLayerPolicy();
    // A verb may have activated an external dialog or application. Restore
    // Dock keyboard ownership only while the foreground still belongs to us.
    DWORD foregroundProcess = 0;
    if (const HWND foreground = GetForegroundWindow())
        GetWindowThreadProcessId(foreground, &foregroundProcess);
    if (foregroundProcess == GetCurrentProcessId())
        RefocusFloatingDockKeyboardSession();
    if (shellPopupMenuLayerDepth_ == 0)
    {
        ReconcileDesktopHoverState(
            snowdesktop::desktop_hover_rules::
                ShellPopupCloseReconcileMode());
    }
    FlushPendingCompositionCommit();
    FlushPendingQuickNavigationCompositionCommit();
}

/**
 * @brief 判断指定桌面项是否为受保护的系统图标。
 *        通过比较 CLSID 判断是否为此电脑、用户文件、网络、
 *        控制面板或回收站等系统图标。
 * @param item 要检查的桌面项。
 * @return 如果是受保护的系统图标返回 true，否则返回 false。
 */
bool DesktopApp::IsProtectedDesktopIcon(const DesktopItem& item) const
{
    std::wstring clsid = !item.desktopIconClsid.empty()
        ? item.desktopIconClsid
        : ExtractClsidText(item.parsingName);
    return clsid == kDesktopIconClsidThisPC ||
        clsid == kDesktopIconClsidUserFiles ||
        clsid == kDesktopIconClsidNetwork ||
        clsid == kDesktopIconClsidControlPanel ||
        clsid == kDesktopIconClsidRecycleBin;
}

/**
 * @brief 对指定的文件夹路径显示 Shell 右键菜单。
 *        解析路径的 PIDL，绑定到 IShellFolder，通过 CreateViewObject
 *        获取 IContextMenu 接口后弹出系统右键菜单。
 * @param folderPath  目标文件夹的路径。
 * @param screenPoint 菜单弹出的屏幕坐标。
 */
void DesktopApp::ShowShellContextMenuForPath(const std::wstring& folderPath, POINT screenPoint)
{
    const HWND menuOwner = ShellDialogOwnerHwnd();
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(folderPath.c_str(), nullptr, &pidl, 0, nullptr)))
        return;

    IShellFolder* parentFolder = nullptr;
    PCUITEMID_CHILD child = nullptr;
    if (FAILED(SHBindToParent(pidl, IID_IShellFolder,
        reinterpret_cast<void**>(&parentFolder), &child)))
    {
        ILFree(pidl);
        return;
    }

    IShellFolder* folder = nullptr;
    HRESULT bindHr = parentFolder->BindToObject(child, nullptr, IID_IShellFolder, reinterpret_cast<void**>(&folder));
    parentFolder->Release();
    if (FAILED(bindHr) || folder == nullptr)
    {
        ILFree(pidl);
        return;
    }

    snowdesktop::ShellContextMenuSite menuSite;
    menuSite.Initialize(folder, menuOwner);
    HWND shellOwner = menuSite.HostWindow()
        ? menuSite.HostWindow() : menuOwner;
    ComPtr<IContextMenu> contextMenu;
    HRESULT hr = folder->CreateViewObject(shellOwner, IID_IContextMenu, reinterpret_cast<void**>(contextMenu.GetAddressOf()));
    if (SUCCEEDED(hr) && contextMenu)
        menuSite.Attach(contextMenu.Get());
    folder->Release();
    if (FAILED(hr) || !contextMenu)
    {
        ILFree(pidl);
        return;
    }

    HMENU menu = CreatePopupMenu();
    if (!menu) { ILFree(pidl); return; }

    constexpr UINT kFirstCmd = 1;
    constexpr UINT kLastCmd = 0x7FFF;
    if (FAILED(contextMenu->QueryContextMenu(menu, 0,
            kFirstCmd, kLastCmd,
            CMF_NORMAL | CMF_EXPLORE | CMF_CANRENAME |
                CMF_SYNCCASCADEMENU)))
    {
        DestroyMenu(menu);
        RestoreDesktopWindowLayer();
        ILFree(pidl);
        return;
    }

    contextMenu.As(&activeContextMenu2_);
    contextMenu.As(&activeContextMenu3_);

    SetForegroundWindow(menuOwner);
    ShellPopupMenuLayerGuard shellMenuLayer(*this);
    UINT command = TrackShellPopupMenuWithDesktopPump(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
        screenPoint, menuOwner);

    activeContextMenu2_.Reset();
    activeContextMenu3_.Reset();

    if (command != 0)
    {
        CMINVOKECOMMANDINFOEX invoke{};
        invoke.cbSize = sizeof(invoke);
        invoke.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
        invoke.hwnd = ShellDialogOwnerHwnd();
        invoke.lpVerb = MAKEINTRESOURCEA(command - kFirstCmd);
        invoke.lpVerbW = MAKEINTRESOURCEW(command - kFirstCmd);
        std::string invocationDirectoryA;
        snowdesktop::SetShellInvocationDirectory(
            invoke, folderPath, invocationDirectoryA);
        invoke.nShow = SW_SHOWNORMAL;
        invoke.ptInvoke = screenPoint;
        InvokeShellMenuCommand(contextMenu.Get(), invoke, &menuSite);
        RequestShellRefresh();
    }

    DestroyMenu(menu);
    RestoreDesktopWindowLayer();
    if (command == 0)
        RestoreInteractionInputFocus();
    ILFree(pidl);
}

void DesktopApp::
ShowShellItemContextMenuForPath(
    const std::wstring& itemPath,
    POINT screenPoint)
{
    const HWND menuOwner = ShellDialogOwnerHwnd();
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(
            itemPath.c_str(), nullptr,
            &pidl, 0, nullptr)) ||
        !pidl)
        return;

    IShellFolder* parentFolder = nullptr;
    PCUITEMID_CHILD child = nullptr;
    if (FAILED(SHBindToParent(
            pidl, IID_IShellFolder,
            reinterpret_cast<void**>(
                &parentFolder),
            &child)) ||
        !parentFolder)
    {
        ILFree(pidl);
        return;
    }

    snowdesktop::ShellContextMenuSite menuSite;
    menuSite.Initialize(parentFolder, menuOwner);
    HWND shellOwner = menuSite.HostWindow()
        ? menuSite.HostWindow() : menuOwner;
    ComPtr<IContextMenu> contextMenu;
    const HRESULT hr =
        parentFolder->GetUIObjectOf(
            shellOwner, 1, &child,
            IID_IContextMenu, nullptr,
            reinterpret_cast<void**>(
                contextMenu.
                    GetAddressOf()));
    if (SUCCEEDED(hr) && contextMenu)
        menuSite.Attach(contextMenu.Get());
    parentFolder->Release();
    if (FAILED(hr) || !contextMenu)
    {
        ILFree(pidl);
        return;
    }

    HMENU menu = CreatePopupMenu();
    if (!menu)
    {
        ILFree(pidl);
        return;
    }
    constexpr UINT kFirstCmd = 1;
    constexpr UINT kLastCmd = 0x7FFF;
    if (FAILED(
            contextMenu->QueryContextMenu(
                menu, 0, kFirstCmd,
                kLastCmd,
                CMF_NORMAL |
                    CMF_EXPLORE |
                    CMF_CANRENAME |
                    CMF_SYNCCASCADEMENU)))
    {
        DestroyMenu(menu);
        ILFree(pidl);
        return;
    }

    contextMenu.As(
        &activeContextMenu2_);
    contextMenu.As(
        &activeContextMenu3_);
    SetForegroundWindow(menuOwner);
    ShellPopupMenuLayerGuard shellMenuLayer(*this);
    const UINT command =
        TrackShellPopupMenuWithDesktopPump(
            menu,
            TPM_RETURNCMD |
                TPM_RIGHTBUTTON,
            screenPoint,
            menuOwner);
    activeContextMenu2_.Reset();
    activeContextMenu3_.Reset();

    if (command >= kFirstCmd &&
        command <= kLastCmd)
    {
        const UINT commandOffset =
            command - kFirstCmd;
        if (IsShellDeleteCommand(
                contextMenu.Get(), commandOffset))
        {
            DestroyMenu(menu);
            RestoreDesktopWindowLayer();
            ILFree(pidl);
            std::vector<snowdesktop::ShellFileOperationStep> steps;
            steps.push_back({
                FO_DELETE,
                { itemPath },
                {},
                static_cast<FILEOP_FLAGS>(
                    FOF_ALLOWUNDO |
                    FOF_NOCONFIRMATION) });
            QueueShellFileOperation(
                std::move(steps),
                [this](bool succeeded) {
                    if (!succeeded)
                        return;
                    RequestShellRefresh();

                });
            return;
        }
        const std::wstring invocationDirectory =
            snowdesktop::ShellInvocationDirectoryForItem(itemPath);
        CMINVOKECOMMANDINFOEX invoke{};
        invoke.cbSize = sizeof(invoke);
        invoke.fMask =
            CMIC_MASK_UNICODE |
            CMIC_MASK_PTINVOKE;
        invoke.hwnd =
            ShellDialogOwnerHwnd();
        invoke.lpVerb =
            MAKEINTRESOURCEA(
                commandOffset);
        invoke.lpVerbW =
            MAKEINTRESOURCEW(
                commandOffset);
        std::string invocationDirectoryA;
        snowdesktop::SetShellInvocationDirectory(
            invoke, invocationDirectory, invocationDirectoryA);
        invoke.nShow = SW_SHOWNORMAL;
        invoke.ptInvoke = screenPoint;
        InvokeShellMenuCommand(contextMenu.Get(), invoke, &menuSite);
        for (size_t i = 0;
            i < widgets_.size(); ++i)
        {
            if (widgets_[i].type ==
                DesktopWidgetType::
                    FolderMapping)
                RefreshFolderMappingWidget(
                    i);
        }
        RequestShellRefresh();

    }

    DestroyMenu(menu);
    RestoreDesktopWindowLayer();
    if (command == 0)
        RestoreInteractionInputFocus();
    ILFree(pidl);
}
