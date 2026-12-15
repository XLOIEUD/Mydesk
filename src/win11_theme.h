#pragma once

#include <windows.h>
#include <d2d1.h>
#include "types.h"

namespace mydesk {

struct FluentPalette {
    bool isDark = true;
    D2D1_COLOR_F accent;
    D2D1_COLOR_F accentHover;
    D2D1_COLOR_F backdropTint;
    D2D1_COLOR_F surfaceCard;
    D2D1_COLOR_F surfaceHover;
    D2D1_COLOR_F surfacePressed;
    D2D1_COLOR_F surfaceActiveTab;
    D2D1_COLOR_F borderSubtle;
    D2D1_COLOR_F borderSpecular;
    D2D1_COLOR_F textPrimary;
    D2D1_COLOR_F textSecondary;
    D2D1_COLOR_F textMuted;
    D2D1_COLOR_F dangerHover;
    D2D1_COLOR_F handleGlow;
    D2D1_COLOR_F dropOverlay;
    COLORREF dwmBorderColor = 0;
};

class Win11Theme {
public:
    static bool IsSystemDarkTheme();
    static COLORREF GetSystemAccentColor();
    static FluentPalette BuildPalette(ThemeMode mode);
    static void ApplyWindowBackdrop(HWND hwnd, bool isDark, bool useAcrylic = true, bool pureTransparent = false);
    static void ApplyWindowCorner(HWND hwnd, bool rounded);
    static void ApplyWindowBorder(HWND hwnd, COLORREF borderColor);
    static void ClearWindowBorder(HWND hwnd);
};

} // namespace mydesk
