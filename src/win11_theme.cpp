#include "win11_theme.h"
#include <dwmapi.h>
#include <algorithm>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif

#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif

namespace mydesk {

namespace {

// DWM_WINDOW_CORNER_PREFERENCE values
constexpr DWORD kDwmwcpDefault = 0;
constexpr DWORD kDwmwcpDoNotRound = 1;
constexpr DWORD kDwmwcpRound = 2;
constexpr DWORD kDwmwcpRoundSmall = 3;

// DWM_SYSTEMBACKDROP_TYPE values (Win11 22H2+)
constexpr DWORD kDwmsbtAuto = 0;
constexpr DWORD kDwmsbtNone = 1;
constexpr DWORD kDwmsbtMainWindow = 2;      // Mica
constexpr DWORD kDwmsbtTransientWindow = 3; // Acrylic
constexpr DWORD kDwmsbtTabbedWindow = 4;    // Mica Alt

D2D1_COLOR_F Rgba(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

} // namespace

bool Win11Theme::IsSystemDarkTheme() {
    DWORD value = 0;
    DWORD size = sizeof(value);
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        if (RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr,
                             reinterpret_cast<LPBYTE>(&value), &size) == ERROR_SUCCESS) {
            RegCloseKey(hKey);
            return value == 0;
        }
        RegCloseKey(hKey);
    }
    return true;
}

COLORREF Win11Theme::GetSystemAccentColor() {
    DWORD color = 0;
    DWORD size = sizeof(color);
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\DWM",
            0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        if (RegQueryValueExW(hKey, L"AccentColor", nullptr, nullptr,
                             reinterpret_cast<LPBYTE>(&color), &size) == ERROR_SUCCESS) {
            RegCloseKey(hKey);
            // AccentColor in registry is ABGR
            return RGB(color & 0xFF, (color >> 8) & 0xFF, (color >> 16) & 0xFF);
        }
        RegCloseKey(hKey);
    }
    return RGB(0, 120, 212); // Win11 Fluent Blue fallback
}

FluentPalette Win11Theme::BuildPalette(ThemeMode mode) {
    bool isDark = true;
    if (mode == ThemeMode::System) {
        isDark = IsSystemDarkTheme();
    } else {
        isDark = (mode == ThemeMode::Dark);
    }

    COLORREF acc = GetSystemAccentColor();
    float ar = GetRValue(acc) / 255.0f;
    float ag = GetGValue(acc) / 255.0f;
    float ab = GetBValue(acc) / 255.0f;

    FluentPalette p{};
    p.isDark = isDark;

    if (isDark) {
        // Lighten accent slightly for dark mode readability (Win11 AccentLight2 style)
        p.accent = D2D1::ColorF(
            std::min(1.0f, ar * 0.65f + 0.35f),
            std::min(1.0f, ag * 0.65f + 0.35f),
            std::min(1.0f, ab * 0.65f + 0.35f),
            1.0f);
        p.accentHover = D2D1::ColorF(
            std::min(1.0f, ar * 0.55f + 0.45f),
            std::min(1.0f, ag * 0.55f + 0.45f),
            std::min(1.0f, ab * 0.55f + 0.45f),
            1.0f);
        // Translucent dark tint over Win11 Acrylic backdrop
        p.backdropTint     = Rgba(24, 24, 28, 0.72f);
        p.surfaceCard      = Rgba(255, 255, 255, 0.045f);
        p.surfaceHover     = Rgba(255, 255, 255, 0.095f);
        p.surfacePressed   = Rgba(255, 255, 255, 0.06f);
        p.surfaceActiveTab = Rgba(255, 255, 255, 0.11f);
        p.borderSubtle     = Rgba(255, 255, 255, 0.09f);
        p.borderSpecular   = Rgba(255, 255, 255, 0.16f);
        p.textPrimary      = Rgba(248, 249, 252, 0.96f);
        p.textSecondary    = Rgba(205, 210, 220, 0.80f);
        p.textMuted        = Rgba(165, 170, 182, 0.60f);
        p.dangerHover      = Rgba(232, 65, 65, 0.28f);
        p.handleGlow       = D2D1::ColorF(p.accent.r, p.accent.g, p.accent.b, 0.88f);
        p.dropOverlay      = D2D1::ColorF(p.accent.r, p.accent.g, p.accent.b, 0.18f);
        p.dwmBorderColor   = RGB(68, 68, 76);
    } else {
        p.accent = D2D1::ColorF(ar, ag, ab, 1.0f);
        p.accentHover = D2D1::ColorF(ar * 0.88f, ag * 0.88f, ab * 0.88f, 1.0f);
        p.backdropTint     = Rgba(246, 248, 252, 0.76f);
        p.surfaceCard      = Rgba(255, 255, 255, 0.55f);
        p.surfaceHover     = Rgba(0, 0, 0, 0.055f);
        p.surfacePressed   = Rgba(0, 0, 0, 0.09f);
        p.surfaceActiveTab = Rgba(255, 255, 255, 0.82f);
        p.borderSubtle     = Rgba(0, 0, 0, 0.08f);
        p.borderSpecular   = Rgba(255, 255, 255, 0.85f);
        p.textPrimary      = Rgba(24, 26, 32, 0.95f);
        p.textSecondary    = Rgba(72, 78, 90, 0.82f);
        p.textMuted        = Rgba(110, 118, 132, 0.68f);
        p.dangerHover      = Rgba(216, 48, 48, 0.16f);
        p.handleGlow       = D2D1::ColorF(p.accent.r, p.accent.g, p.accent.b, 0.90f);
        p.dropOverlay      = D2D1::ColorF(p.accent.r, p.accent.g, p.accent.b, 0.14f);
        p.dwmBorderColor   = RGB(212, 216, 224);
    }
    return p;
}

void Win11Theme::ApplyWindowBackdrop(HWND hwnd, bool isDark, bool useAcrylic, bool pureTransparent) {
    BOOL darkVal = isDark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkVal, sizeof(darkVal));

    // Extend DWM glass frame across entire client area so Direct2D per-pixel alpha shines through
    MARGINS margins = { -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    if (pureTransparent) {
        DWORD backdrop = kDwmsbtNone;
        DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
        ApplyWindowCorner(hwnd, false);
        ClearWindowBorder(hwnd);
        return;
    }

    DWORD backdrop = useAcrylic ? kDwmsbtTransientWindow : kDwmsbtMainWindow;
    HRESULT hr = DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    if (FAILED(hr) && useAcrylic) {
        backdrop = kDwmsbtMainWindow;
        DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    }
}

void Win11Theme::ApplyWindowCorner(HWND hwnd, bool rounded) {
    DWORD pref = rounded ? kDwmwcpRound : kDwmwcpDoNotRound;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref));
}

void Win11Theme::ApplyWindowBorder(HWND hwnd, COLORREF borderColor) {
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));
}

void Win11Theme::ClearWindowBorder(HWND hwnd) {
    COLORREF none = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &none, sizeof(none));
}

} // namespace mydesk
