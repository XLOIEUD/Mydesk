#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <functional>
#include <string>
#include <vector>
#include <unordered_map>

#include "types.h"
#include "win11_theme.h"

namespace mydesk {

class ControlPanelWindow {
public:
    ControlPanelWindow();
    ~ControlPanelWindow();

    // Opens (or focuses) the on-demand Control Panel window.
    // When closed by the user, all D2D surfaces & preview bitmaps are destroyed
    // and working set is trimmed so background memory overhead returns to 0 bytes!
    void Open(HINSTANCE hInstance,
              ID2D1Factory* d2dFactory,
              IDWriteFactory* dwriteFactory,
              IWICImagingFactory* wicFactory,
              AppConfig* config,
              ThemePack* activeTheme,
              std::function<void(bool reloadTheme)> onDockSync);

    void CloseAndFreeMemory();
    bool IsOpen() const { return hwnd_ != nullptr && IsWindow(hwnd_); }

private:
    enum class Tab : int {
        Themes = 0,
        Icons = 1,
        Settings = 2
    };

    enum class HitKind {
        None,
        NavTab,
        OpenDataDirBtn,
        // Themes tab
        ThemeCard,
        NewThemeBtn,
        ExportPresetBtn,
        ImportPresetBtn,
        // Icons tab
        AddAppBtn,
        RowChangeIcon,
        RowResetIcon,
        RowToggleSep,
        RowMoveLeft,
        RowMoveRight,
        RowRename,
        RowDelete,
        RowBody,
        // Settings tab
        SliderBaseSize,
        SliderHoverScale,
        SliderWaveRadius,
        ToggleEdge,
        ToggleAutoHide,
        ToggleClickDebounce,
        ToggleAutoStart,
        ResetPhysicsBtn
    };

    struct HitZone {
        HitKind kind = HitKind::None;
        int index = -1;
        D2D1_RECT_F rect{};
    };

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    bool EnsureRenderResources();
    void DiscardRenderResources();
    void ClearPreviewCache();
    ID2D1Bitmap* GetPreviewIcon(const ShortcutItem& item, const ThemePack& theme);
    void ReloadThemeList();
    void ShowToast(const std::wstring& msg);

    void Render();
    void RenderSidebar(float w, float h);
    void RenderThemesTab(const D2D1_RECT_F& area);
    void RenderIconsTab(const D2D1_RECT_F& area);
    void RenderSettingsTab(const D2D1_RECT_F& area);

    void DrawRounded(const D2D1_RECT_F& rc, float r, const D2D1_COLOR_F& fill,
                     const D2D1_COLOR_F* border = nullptr, float bw = 1.0f);
    void DrawToggleSwitch(const D2D1_RECT_F& rc, bool on);
    void DrawSlider(const D2D1_RECT_F& trackRc, float normVal);

    HitZone HitTest(float x, float y) const;
    void OnLeftDown(float x, float y);
    void OnMouseMove(float x, float y, WPARAM wParam);
    void OnLeftUp(float x, float y);
    void OnDropFiles(HDROP hDrop);
    void UpdateSliderDrag(HitKind sliderKind, float x);

    // Actions
    void ActionSwitchTheme(const std::wstring& themeId);
    void ActionCreateNewTheme();
    void ActionExportPreset();
    void ActionImportPreset();
    void ActionChangeItemIcon(int idx, const std::wstring& droppedFile = L"");
    void ActionResetItemIcon(int idx);
    void ActionAddApp();

    HINSTANCE hInstance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    float dpiScale_ = 1.0f;

    // Shared factories (not owned)
    ID2D1Factory* d2dFactory_ = nullptr;
    IDWriteFactory* dwriteFactory_ = nullptr;
    IWICImagingFactory* wicFactory_ = nullptr;

    // Live pointers to Dock's config & activeTheme
    AppConfig* config_ = nullptr;
    ThemePack* activeTheme_ = nullptr;
    std::function<void(bool reloadTheme)> onDockSync_;

    // Owned D2D resources (100% freed on close!)
    ID2D1HwndRenderTarget* rt_ = nullptr;
    ID2D1SolidColorBrush* brush_ = nullptr;
    IDWriteTextFormat* fmtTitle_ = nullptr;
    IDWriteTextFormat* fmtSub_ = nullptr;
    IDWriteTextFormat* fmtBody_ = nullptr;
    IDWriteTextFormat* fmtBodyCenter_ = nullptr;
    IDWriteTextFormat* fmtSmall_ = nullptr;
    IDWriteTextFormat* fmtIcon_ = nullptr;
    std::unordered_map<std::wstring, ID2D1Bitmap*> previewCache_;

    FluentPalette palette_{};
    Tab activeTab_ = Tab::Themes;
    std::vector<ThemePack> themes_;
    float scrollY_ = 0.0f;
    float maxScrollY_ = 0.0f;

    std::vector<HitZone> hitZones_;
    HitZone hovered_{};
    HitZone pressed_{};
    HitKind draggingSlider_ = HitKind::None;
    D2D1_RECT_F sliderBaseRc_{};
    D2D1_RECT_F sliderZoomRc_{};
    D2D1_RECT_F sliderWaveRc_{};

    std::wstring toastText_;
    ULONGLONG toastExpireTick_ = 0;
};

} // namespace mydesk
