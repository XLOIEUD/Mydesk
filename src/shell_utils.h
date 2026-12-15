#pragma once

#include <windows.h>
#include <d2d1.h>
#include <wincodec.h>
#include <string>
#include <vector>
#include "types.h"

namespace mydesk {

class ShellUtils {
public:
    static std::wstring GetExeDirectory();
    static std::wstring GetDataDirectory();

    // Launches target via Explorer's IShellDispatch2 so child processes (QQ, WeChat, etc.)
    // are parented to explorer.exe rather than Mydesk.exe in Task Manager.
    static bool LaunchViaExplorer(const std::wstring& target,
                                  const std::wstring& args = L"",
                                  const std::wstring& workDir = L"",
                                  bool asAdmin = false);

    static bool LaunchShortcut(const ShortcutItem& item, bool asAdmin = false);
    static void OpenFileLocation(const std::wstring& path);
    static void EmptyRecycleBin(HWND parentHwnd, bool silent = false);

    // Parses a file (.exe, .lnk, .url, folder) into a ShortcutItem.
    static ShortcutItem CreateItemFromPath(const std::wstring& path, const std::wstring& keyHint = L"");
    static ShortcutItem CreateUrlItem(const std::wstring& name, const std::wstring& url);

    // Loads a crisp 32-bit premultiplied BGRA Direct2D bitmap from an explicit resolved icon path
    // (either a 256x256 PNG/ICO or a Windows binary/shell item).
    static ID2D1Bitmap* LoadIconBitmapFromSource(ID2D1RenderTarget* rt,
                                                 IWICImagingFactory* wic,
                                                 const std::wstring& resolvedSource,
                                                 int iconIndex,
                                                 bool isUrl,
                                                 int sizePx = 128);

    static std::vector<ShortcutItem> ImportDesktopShortcuts();
    static std::wstring BrowseForFolder(HWND parentHwnd, const std::wstring& title, const std::wstring& initialDir = L"");
    static std::wstring BrowseForFile(HWND parentHwnd, const std::wstring& title);
    static std::wstring BrowseForIconFile(HWND parentHwnd, const std::wstring& title, const std::wstring& initialDir = L"");

    static bool IsAutoStartEnabled();
    static void SetAutoStartEnabled(bool enable);
    static void TrimWorkingSet();

    static std::wstring GenerateId();
    static std::wstring SanitizeKey(const std::wstring& raw);
};

} // namespace mydesk
