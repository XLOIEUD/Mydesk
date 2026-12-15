#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>

namespace mydesk {

enum class DockEdge : int {
    Top = 0,
    Bottom = 1
};

enum class ThemeMode : int {
    System = 0,
    Dark = 1,
    Light = 2
};

struct ShortcutItem {
    std::wstring id;
    std::wstring key;          // Stable human-readable identifier, e.g. "codex", "edge", "qq"
    std::wstring name;         // Display tooltip title, e.g. "Codex", "Edge"
    std::wstring targetPath;   // exe, lnk, folder, shell:..., or https:// URL
    std::wstring arguments;
    std::wstring workingDir;
    std::wstring nativeIconPath; // Default native icon source (from .lnk or targetPath)
    int iconIndex = 0;
    std::wstring customIcon;   // Optional per-item manual override icon path (relative to MydeskData or absolute)
    bool isUrl = false;
    bool isFolder = false;
    bool separatorBefore = false;
};

struct ThemePack {
    std::wstring id;           // Folder name under MydeskData/themes/, e.g. "default", "anime"
    std::wstring displayName;  // e.g. "原版原生主题", "二次元 AI 娘主题"
    bool useNativeIcons = false;
    std::unordered_map<std::wstring, std::wstring> iconMap; // key -> full path to processed 256x256 png
};

struct AppConfig {
    std::wstring activeTheme = L"anime";
    DockEdge dockEdge = DockEdge::Top;
    ThemeMode themeMode = ThemeMode::System;
    bool autoHide = true;
    bool doubleClickLaunch = true;
    float baseIconDip = 46.0f;     // 36 ~ 64
    float maxHoverScale = 1.55f;   // 1.00 ~ 2.00
    float waveRadiusDip = 115.0f;  // 60 ~ 200
    std::vector<ShortcutItem> items;
};

} // namespace mydesk
