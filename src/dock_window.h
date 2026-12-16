#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <unordered_map>

#include "types.h"
#include "win11_theme.h"
#include "shell_utils.h"
#include "control_panel.h"

namespace mydesk {

class DockWindow {
public:
    DockWindow();
    ~DockWindow();

    bool Create(HINSTANCE hInstance);
    void ShowDock();
    void HideDock();
    void Toggle();

private:
    struct IconAnimState {
        float scale = 1.0f;
        float targetScale = 1.0f;
        float scaleVel = 0.0f;
        float bounceOffset = 0.0f;
        float bounceVel = 0.0f;
        D2D1_RECT_F drawRect{};
        D2D1_RECT_F hitRect{};
    };

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    // D2D / Layered DIB lifecycle
    bool InitDeviceIndependentResources();
    bool EnsureLayeredSurface(int widthPx, int heightPx);
    void DiscardLayeredSurface();
    void RefreshTheme();
    void ReloadActiveThemePack();
    ID2D1Bitmap* GetOrLoadIcon(const ShortcutItem& item);
    void ClearIconCache();

    // Layout, Spring Physics & Rendering
    void ComputeWindowGeometry();
    void UpdateAnimation();
    void RenderFrame();
    void DrawWin11Tooltip(float anchorX, float anchorY, const std::wstring& text, float alpha, bool below);

    // Interactions
    int HitTestIcon(float xDip, float yDip) const;
    void HandleIconClick(int idx);
    void TriggerLaunchAt(int idx);
    void OnRightClick(float xDip, float yDip);
    void OnDropFiles(HDROP hDrop);
    void CommitIconDrag();
    void OnEdgePollTick();
    void StartAnimLoop();
    void StopAnimLoopIfSettled();

    // Menus & Actions
    void OpenControlPanel();
    void ShowItemContextMenu(int itemIndex, POINT screenPt);
    void ShowDockMenu(POINT screenPt);
    void AppendSharedDockMenuItems(HMENU menu, std::vector<ThemePack>& outThemes);
    bool HandleSharedDockMenuCommand(UINT cmd, const std::vector<ThemePack>& themes);
    void SaveConfig();
    void Relayout();

    // System Tray
    void AddTrayIcon();
    void UpdateTrayIcon();
    void RemoveTrayIcon();

    HINSTANCE hInstance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    float dpiScale_ = 1.0f;

    // Direct2D DC RenderTarget + 32-bit premultiplied DIB for true per-pixel alpha
    ID2D1Factory* d2dFactory_ = nullptr;
    ID2D1DCRenderTarget* dcTarget_ = nullptr;
    ID2D1SolidColorBrush* brush_ = nullptr;
    IDWriteFactory* dwriteFactory_ = nullptr;
    IDWriteTextFormat* fontTooltip_ = nullptr;
    IDWriteTextFormat* fontIcon_ = nullptr;
    IWICImagingFactory* wicFactory_ = nullptr;
    std::unordered_map<std::wstring, ID2D1Bitmap*> iconCache_;

    HDC memDC_ = nullptr;
    HBITMAP dibBitmap_ = nullptr;
    HBITMAP oldBitmap_ = nullptr;
    int surfaceW_ = 0;
    int surfaceH_ = 0;

    // State, Config & Active Theme
    AppConfig config_;
    ThemePack activeTheme_;
    FluentPalette palette_{};
    NOTIFYICONDATAW nid_{};
    HICON trayIcon_ = nullptr;
    bool trayAdded_ = false;
    ControlPanelWindow controlPanel_;

    // Geometry (physical pixels)
    RECT monitorRect_{};
    int winX_ = 0;
    int winY_ = 0;
    int winW_ = 260;
    int winH_ = 148;

    // Spring-damper physics state
    std::vector<IconAnimState> animStates_;
    bool pointerInside_ = false;
    float cursorDipX_ = -1000.0f;
    float cursorDipY_ = -1000.0f;
    int hoveredIndex_ = -1;
    int pressedIndex_ = -1;
    int dragCandidateIndex_ = -1;
    int draggingIndex_ = -1;
    int dropInsertIndex_ = -1;
    bool dropCreateNewGroup_ = false;
    float dragStartDipX_ = 0.0f;
    float dragStartDipY_ = 0.0f;
    int lastTooltipIndex_ = -1;
    float tooltipAlpha_ = 0.0f;
    float tooltipX_ = 0.0f;
    float slideProgress_ = 1.0f;
    float targetSlide_ = 1.0f;
    bool animRunning_ = false;
    bool contextMenuOpen_ = false;
    ULONGLONG mouseLeaveTick_ = 0;
    int lastClickItemIndex_ = -1;
    ULONGLONG lastClickTick_ = 0;
    LARGE_INTEGER lastFrameTime_{};
    LARGE_INTEGER perfFreq_{};
};

} // namespace mydesk
