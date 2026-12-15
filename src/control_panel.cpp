#include "control_panel.h"
#include "yaml_store.h"
#include "shell_utils.h"
#include "image_processor.h"
#include "dialogs.h"

#include <windowsx.h>
#include <shellapi.h>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace fs = std::filesystem;

namespace mydesk {

namespace {

template <typename T>
void SafeRelease(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

bool PtInRectF(const D2D1_RECT_F& rc, float x, float y) {
    return x >= rc.left && x <= rc.right && y >= rc.top && y <= rc.bottom;
}

constexpr float kSidebarWDip = 184.0f;

} // namespace

ControlPanelWindow::ControlPanelWindow() = default;

ControlPanelWindow::~ControlPanelWindow() {
    CloseAndFreeMemory();
}

void ControlPanelWindow::Open(HINSTANCE hInstance,
                              ID2D1Factory* d2dFactory,
                              IDWriteFactory* dwriteFactory,
                              IWICImagingFactory* wicFactory,
                              AppConfig* config,
                              ThemePack* activeTheme,
                              std::function<void(bool reloadTheme)> onDockSync) {
    if (IsOpen()) {
        ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
        return;
    }

    hInstance_ = hInstance;
    d2dFactory_ = d2dFactory;
    dwriteFactory_ = dwriteFactory;
    wicFactory_ = wicFactory;
    config_ = config;
    activeTheme_ = activeTheme;
    onDockSync_ = std::move(onDockSync);

    palette_ = Win11Theme::BuildPalette(config_ ? config_->themeMode : ThemeMode::System);
    ReloadThemeList();

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = StaticWndProc;
        wc.hInstance = hInstance_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(101));
        if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wc.lpszClassName = L"MydeskWin11ControlPanelClass";
        RegisterClassExW(&wc);
        registered = true;
    }

    UINT sysDpi = GetDpiForSystem();
    auto sc = [sysDpi](int v) { return MulDiv(v, static_cast<int>(sysDpi), 96); };
    int winW = sc(820);
    int winH = sc(580);

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = (work.left + work.right - winW) / 2;
    int y = (work.top + work.bottom - winH) / 2;

    hwnd_ = CreateWindowExW(
        WS_EX_ACCEPTFILES,
        L"MydeskWin11ControlPanelClass",
        L"Mydesk 控制面板",
        WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX,
        x, y, winW, winH,
        nullptr, nullptr, hInstance_, this);
    if (!hwnd_) return;

    dpi_ = GetDpiForWindow(hwnd_);
    dpiScale_ = static_cast<float>(dpi_) / 96.0f;

    Win11Theme::ApplyWindowBackdrop(hwnd_, palette_.isDark, false, false);
    Win11Theme::ApplyWindowCorner(hwnd_, true);

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    SetForegroundWindow(hwnd_);
}

void ControlPanelWindow::CloseAndFreeMemory() {
    if (hwnd_ && IsWindow(hwnd_)) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
    hwnd_ = nullptr;
    DiscardRenderResources();
    SafeRelease(fmtTitle_);
    SafeRelease(fmtSub_);
    SafeRelease(fmtBody_);
    SafeRelease(fmtBodyCenter_);
    SafeRelease(fmtSmall_);
    SafeRelease(fmtIcon_);
    themes_.clear();
    themes_.shrink_to_fit();
    hitZones_.clear();
    hitZones_.shrink_to_fit();
    ShellUtils::TrimWorkingSet();
}

void ControlPanelWindow::ReloadThemeList() {
    themes_ = YamlStore::LoadAllThemes();
    ClearPreviewCache();
}

void ControlPanelWindow::ClearPreviewCache() {
    for (auto& kv : previewCache_) SafeRelease(kv.second);
    previewCache_.clear();
}

void ControlPanelWindow::DiscardRenderResources() {
    ClearPreviewCache();
    SafeRelease(brush_);
    SafeRelease(rt_);
}

bool ControlPanelWindow::EnsureRenderResources() {
    if (!hwnd_ || !d2dFactory_ || !dwriteFactory_) return false;

    if (!fmtTitle_) {
        dwriteFactory_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         18.0f, L"zh-CN", &fmtTitle_);
        if (fmtTitle_) fmtTitle_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (!fmtSub_) {
        dwriteFactory_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         13.5f, L"zh-CN", &fmtSub_);
        if (fmtSub_) fmtSub_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (!fmtBody_) {
        dwriteFactory_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         12.5f, L"zh-CN", &fmtBody_);
        if (fmtBody_) {
            fmtBody_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            fmtBody_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    if (!fmtBodyCenter_) {
        dwriteFactory_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         12.0f, L"zh-CN", &fmtBodyCenter_);
        if (fmtBodyCenter_) {
            fmtBodyCenter_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fmtBodyCenter_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            fmtBodyCenter_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    if (!fmtSmall_) {
        dwriteFactory_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         11.0f, L"zh-CN", &fmtSmall_);
        if (fmtSmall_) {
            fmtSmall_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            fmtSmall_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    }
    if (!fmtIcon_) {
        dwriteFactory_->CreateTextFormat(L"Segoe Fluent Icons", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         15.0f, L"en-US", &fmtIcon_);
        if (fmtIcon_) {
            fmtIcon_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fmtIcon_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
    }

    if (rt_ && brush_) return true;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    UINT w = std::max<UINT>(1, static_cast<UINT>(rc.right - rc.left));
    UINT h = std::max<UINT>(1, static_cast<UINT>(rc.bottom - rc.top));

    D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(dpi_), static_cast<float>(dpi_));
    D2D1_HWND_RENDER_TARGET_PROPERTIES hrtp = D2D1::HwndRenderTargetProperties(
        hwnd_, D2D1::SizeU(w, h), D2D1_PRESENT_OPTIONS_NONE);

    if (FAILED(d2dFactory_->CreateHwndRenderTarget(rtp, hrtp, &rt_)) || !rt_) return false;
    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    rt_->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush_);
    return brush_ != nullptr;
}

ID2D1Bitmap* ControlPanelWindow::GetPreviewIcon(const ShortcutItem& item, const ThemePack& theme) {
    std::wstring src = YamlStore::ResolveIconSource(item, theme);
    std::wstring cacheKey = theme.id + L"|" + item.id + L"|" + src;
    auto it = previewCache_.find(cacheKey);
    if (it != previewCache_.end()) return it->second;

    ID2D1Bitmap* bmp = ShellUtils::LoadIconBitmapFromSource(rt_, wicFactory_, src, item.iconIndex, item.isUrl, 64);
    previewCache_[cacheKey] = bmp;
    return bmp;
}

void ControlPanelWindow::ShowToast(const std::wstring& msg) {
    toastText_ = msg;
    toastExpireTick_ = GetTickCount64() + 2600;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void ControlPanelWindow::DrawRounded(const D2D1_RECT_F& rc, float r, const D2D1_COLOR_F& fill,
                                     const D2D1_COLOR_F* border, float bw) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, r, r);
    brush_->SetColor(fill);
    rt_->FillRoundedRectangle(rr, brush_);
    if (border) {
        brush_->SetColor(*border);
        rt_->DrawRoundedRectangle(rr, brush_, bw);
    }
}

void ControlPanelWindow::DrawToggleSwitch(const D2D1_RECT_F& rc, bool on) {
    float h = rc.bottom - rc.top;
    float r = h * 0.5f;
    D2D1_COLOR_F bg = on ? palette_.accent : palette_.surfaceHover;
    DrawRounded(rc, r, bg, on ? nullptr : &palette_.borderSubtle);

    float knobR = r - 3.0f;
    float cx = on ? (rc.right - r) : (rc.left + r);
    float cy = (rc.top + rc.bottom) * 0.5f;
    brush_->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.96f));
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), knobR, knobR), brush_);
}

void ControlPanelWindow::DrawSlider(const D2D1_RECT_F& trackRc, float normVal) {
    normVal = std::clamp(normVal, 0.0f, 1.0f);
    float cy = (trackRc.top + trackRc.bottom) * 0.5f;
    D2D1_RECT_F bar = D2D1::RectF(trackRc.left, cy - 2.5f, trackRc.right, cy + 2.5f);
    DrawRounded(bar, 2.5f, palette_.surfaceHover);

    float fillX = trackRc.left + (trackRc.right - trackRc.left) * normVal;
    D2D1_RECT_F activeBar = D2D1::RectF(trackRc.left, cy - 2.5f, std::max(trackRc.left + 5.0f, fillX), cy + 2.5f);
    DrawRounded(activeBar, 2.5f, palette_.accent);

    brush_->SetColor(D2D1::ColorF(1, 1, 1, 1));
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fillX, cy), 8.0f, 8.0f), brush_);
    brush_->SetColor(palette_.accent);
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fillX, cy), 4.5f, 4.5f), brush_);
}

void ControlPanelWindow::Render() {
    if (!EnsureRenderResources() || !config_ || !activeTheme_) return;

    rt_->BeginDraw();
    D2D1_SIZE_F sz = rt_->GetSize();
    hitZones_.clear();

    D2D1_COLOR_F baseBg = palette_.isDark
        ? D2D1::ColorF(0.11f, 0.115f, 0.135f, 0.96f)
        : D2D1::ColorF(0.955f, 0.96f, 0.975f, 0.96f);
    rt_->Clear(baseBg);

    RenderSidebar(kSidebarWDip, sz.height);

    D2D1_RECT_F mainArea = D2D1::RectF(kSidebarWDip + 20.0f, 18.0f, sz.width - 20.0f, sz.height - 18.0f);
    if (activeTab_ == Tab::Themes) RenderThemesTab(mainArea);
    else if (activeTab_ == Tab::Icons) RenderIconsTab(mainArea);
    else RenderSettingsTab(mainArea);

    // Toast notification pill
    if (!toastText_.empty() && GetTickCount64() < toastExpireTick_) {
        float tw = std::min(sz.width - 60.0f, static_cast<float>(toastText_.size()) * 13.0f + 44.0f);
        D2D1_RECT_F trc = D2D1::RectF(kSidebarWDip + (sz.width - kSidebarWDip - tw) * 0.5f,
                                      sz.height - 46.0f,
                                      kSidebarWDip + (sz.width - kSidebarWDip + tw) * 0.5f,
                                      sz.height - 14.0f);
        D2D1_COLOR_F tbg = palette_.isDark ? D2D1::ColorF(0.16f, 0.17f, 0.21f, 0.97f)
                                           : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.98f);
        DrawRounded(trc, 16.0f, tbg, &palette_.accent, 1.2f);
        brush_->SetColor(palette_.textPrimary);
        rt_->DrawTextW(toastText_.c_str(), static_cast<UINT32>(toastText_.size()), fmtBodyCenter_, trc, brush_);
    }

    HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        DiscardRenderResources();
    }
}

void ControlPanelWindow::RenderSidebar(float w, float h) {
    D2D1_COLOR_F sideBg = palette_.isDark
        ? D2D1::ColorF(0.085f, 0.09f, 0.105f, 0.90f)
        : D2D1::ColorF(0.92f, 0.93f, 0.95f, 0.90f);
    rt_->FillRectangle(D2D1::RectF(0, 0, w, h), (brush_->SetColor(sideBg), brush_));

    brush_->SetColor(palette_.borderSubtle);
    rt_->DrawLine(D2D1::Point2F(w, 0), D2D1::Point2F(w, h), brush_, 1.0f);

    // Title
    brush_->SetColor(palette_.textPrimary);
    rt_->DrawTextW(L"Mydesk 控制台", 9, fmtTitle_, D2D1::RectF(18, 16, w - 12, 46), brush_);
    brush_->SetColor(palette_.textMuted);
    rt_->DrawTextW(L"Win11 原生极速引擎", 11, fmtSmall_, D2D1::RectF(18, 44, w - 12, 64), brush_);

    struct NavItem { Tab tab; const wchar_t* glyph; const wchar_t* label; };
    NavItem navs[] = {
        { Tab::Themes,   L"\uE790", L"主题与预设" },
        { Tab::Icons,    L"\uEB9F", L"图标精细换装" },
        { Tab::Settings, L"\uE713", L"动效与行为" },
    };

    float ny = 82.0f;
    for (int i = 0; i < 3; ++i) {
        D2D1_RECT_F rc = D2D1::RectF(10.0f, ny, w - 10.0f, ny + 40.0f);
        bool active = (activeTab_ == navs[i].tab);
        bool hov = (hovered_.kind == HitKind::NavTab && hovered_.index == i);

        if (active) {
            DrawRounded(rc, 7.0f, palette_.surfaceActiveTab, &palette_.borderSubtle);
            DrawRounded(D2D1::RectF(rc.left + 2.0f, rc.top + 10.0f, rc.left + 5.5f, rc.bottom - 10.0f), 1.8f, palette_.accent);
        } else if (hov) {
            DrawRounded(rc, 7.0f, palette_.surfaceHover);
        }

        brush_->SetColor(active ? palette_.accent : palette_.textSecondary);
        rt_->DrawTextW(navs[i].glyph, 1, fmtIcon_, D2D1::RectF(rc.left + 8, rc.top, rc.left + 36, rc.bottom), brush_);

        brush_->SetColor(active ? palette_.textPrimary : palette_.textSecondary);
        rt_->DrawTextW(navs[i].label, static_cast<UINT32>(wcslen(navs[i].label)),
                       fmtSub_, D2D1::RectF(rc.left + 40, rc.top, rc.right - 8, rc.bottom), brush_);

        hitZones_.push_back({ HitKind::NavTab, i, rc });
        ny += 46.0f;
    }

    // Bottom button: Open MydeskData folder
    D2D1_RECT_F dataBtn = D2D1::RectF(12.0f, h - 52.0f, w - 12.0f, h - 14.0f);
    bool dbHov = (hovered_.kind == HitKind::OpenDataDirBtn);
    DrawRounded(dataBtn, 7.0f, dbHov ? palette_.surfaceHover : palette_.surfaceCard, &palette_.borderSubtle);
    brush_->SetColor(palette_.textPrimary);
    rt_->DrawTextW(L"打开数据目录 (YAML)", 12, fmtBodyCenter_, dataBtn, brush_);
    hitZones_.push_back({ HitKind::OpenDataDirBtn, 0, dataBtn });
}

void ControlPanelWindow::RenderThemesTab(const D2D1_RECT_F& area) {
    float y = area.top;
    brush_->SetColor(palette_.textPrimary);
    rt_->DrawTextW(L"一键切换主题", 6, fmtTitle_, D2D1::RectF(area.left, y, area.left + 240, y + 32), brush_);

    // Top right action buttons: + 新建主题
    D2D1_RECT_F newBtn = D2D1::RectF(area.right - 116.0f, y, area.right, y + 32.0f);
    DrawRounded(newBtn, 6.0f, (hovered_.kind == HitKind::NewThemeBtn) ? palette_.surfaceHover : palette_.surfaceCard, &palette_.borderSubtle);
    brush_->SetColor(palette_.textPrimary);
    rt_->DrawTextW(L"+ 新建主题", 6, fmtBodyCenter_, newBtn, brush_);
    hitZones_.push_back({ HitKind::NewThemeBtn, 0, newBtn });

    y += 40.0f;
    brush_->SetColor(palette_.textSecondary);
    const wchar_t* desc = L"点击下方任意主题卡片即可毫秒级切换 Dock 整套图标；每个主题对应 MydeskData/themes/ 下的一个直观文件夹。";
    rt_->DrawTextW(desc, static_cast<UINT32>(wcslen(desc)), fmtSmall_, D2D1::RectF(area.left, y, area.right, y + 20), brush_);
    y += 30.0f;

    // Theme Cards (2 columns)
    float gap = 14.0f;
    float cardW = (area.right - area.left - gap) * 0.5f;
    float cardH = 114.0f;

    for (int i = 0; i < static_cast<int>(themes_.size()); ++i) {
        int r = i / 2;
        int c = i % 2;
        float cx = area.left + c * (cardW + gap);
        float cy = y + r * (cardH + gap);
        D2D1_RECT_F rc = D2D1::RectF(cx, cy, cx + cardW, cy + cardH);

        bool isActive = (themes_[i].id == config_->activeTheme);
        bool hov = (hovered_.kind == HitKind::ThemeCard && hovered_.index == i);

        DrawRounded(rc, 10.0f,
                    hov ? palette_.surfaceHover : palette_.surfaceCard,
                    isActive ? &palette_.accent : &palette_.borderSubtle,
                    isActive ? 2.0f : 1.0f);

        std::wstring header = themes_[i].displayName + L"  [" + themes_[i].id + L"]";
        brush_->SetColor(palette_.textPrimary);
        rt_->DrawTextW(header.c_str(), static_cast<UINT32>(header.size()),
                       fmtSub_, D2D1::RectF(cx + 14, cy + 10, cx + cardW - 84, cy + 36), brush_);

        if (isActive) {
            D2D1_RECT_F badge = D2D1::RectF(cx + cardW - 76, cy + 12, cx + cardW - 12, cy + 34);
            DrawRounded(badge, 11.0f, palette_.accent);
            brush_->SetColor(D2D1::ColorF(1, 1, 1, 1));
            rt_->DrawTextW(L"当前使用", 4, fmtBodyCenter_, badge, brush_);
        }

        // Draw 6 mini preview icons from current Dock items rendered under this theme!
        int previewCount = std::min<int>(6, static_cast<int>(config_->items.size()));
        for (int p = 0; p < previewCount; ++p) {
            float px = cx + 14.0f + p * 42.0f;
            float py = cy + 52.0f;
            D2D1_RECT_F irc = D2D1::RectF(px, py, px + 36.0f, py + 36.0f);
            ID2D1Bitmap* bmp = GetPreviewIcon(config_->items[p], themes_[i]);
            if (bmp) {
                rt_->DrawBitmap(bmp, irc, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            }
        }

        hitZones_.push_back({ HitKind::ThemeCard, i, rc });
    }

    int themeRows = (static_cast<int>(themes_.size()) + 1) / 2;
    y += std::max(1, themeRows) * (cardH + gap) + 22.0f;

    // Preset Export / Import Card
    D2D1_RECT_F presetCard = D2D1::RectF(area.left, y, area.right, y + 116.0f);
    DrawRounded(presetCard, 10.0f, palette_.surfaceCard, &palette_.borderSubtle);

    brush_->SetColor(palette_.textPrimary);
    rt_->DrawTextW(L"预设包备份与迁移（零门槛文件夹模式）", 18, fmtSub_,
                   D2D1::RectF(presetCard.left + 16, presetCard.top + 12, presetCard.right - 16, presetCard.top + 38), brush_);
    brush_->SetColor(palette_.textSecondary);
    const wchar_t* pdesc = L"导出的预设是一个普通文件夹，里面包含 preset.yaml 排布清单与 icons/ 全部图标图片，直接打包即可备份或分享。";
    rt_->DrawTextW(pdesc, static_cast<UINT32>(wcslen(pdesc)), fmtSmall_,
                   D2D1::RectF(presetCard.left + 16, presetCard.top + 38, presetCard.right - 16, presetCard.top + 58), brush_);

    D2D1_RECT_F expBtn = D2D1::RectF(presetCard.left + 16, presetCard.top + 68, presetCard.left + 196, presetCard.top + 102);
    D2D1_RECT_F impBtn = D2D1::RectF(presetCard.left + 210, presetCard.top + 68, presetCard.left + 390, presetCard.top + 102);

    DrawRounded(expBtn, 6.0f, (hovered_.kind == HitKind::ExportPresetBtn) ? palette_.accentHover : palette_.accent);
    brush_->SetColor(D2D1::ColorF(1, 1, 1, 1));
    rt_->DrawTextW(L"导出当前预设包...", 9, fmtBodyCenter_, expBtn, brush_);
    hitZones_.push_back({ HitKind::ExportPresetBtn, 0, expBtn });

    DrawRounded(impBtn, 6.0f, (hovered_.kind == HitKind::ImportPresetBtn) ? palette_.surfaceHover : palette_.surfaceActiveTab, &palette_.borderSubtle);
    brush_->SetColor(palette_.textPrimary);
    rt_->DrawTextW(L"导入外部预设包...", 9, fmtBodyCenter_, impBtn, brush_);
    hitZones_.push_back({ HitKind::ImportPresetBtn, 0, impBtn });

    maxScrollY_ = 0.0f;
    scrollY_ = 0.0f;
}

void ControlPanelWindow::RenderIconsTab(const D2D1_RECT_F& area) {
    float y = area.top;
    std::wstring title = L"图标精细管理  (当前主题：" + activeTheme_->displayName + L")";
    brush_->SetColor(palette_.textPrimary);
    rt_->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()), fmtTitle_,
                   D2D1::RectF(area.left, y, area.right - 120, y + 32), brush_);

    D2D1_RECT_F addBtn = D2D1::RectF(area.right - 112.0f, y, area.right, y + 32.0f);
    DrawRounded(addBtn, 6.0f, (hovered_.kind == HitKind::AddAppBtn) ? palette_.accentHover : palette_.accent);
    brush_->SetColor(D2D1::ColorF(1, 1, 1, 1));
    rt_->DrawTextW(L"+ 添加软件", 6, fmtBodyCenter_, addBtn, brush_);
    hitZones_.push_back({ HitKind::AddAppBtn, 0, addBtn });

    y += 38.0f;
    brush_->SetColor(palette_.textSecondary);
    const wchar_t* tip = L"支持点「换图标」选图，或直接把任意 2K/4K 大图从文件夹拖到下方对应软件行上（自动智能居中裁切 + 256px 超采样 + 圆角处理）！";
    rt_->DrawTextW(tip, static_cast<UINT32>(wcslen(tip)), fmtSmall_, D2D1::RectF(area.left, y, area.right, y + 20), brush_);
    y += 28.0f;

    D2D1_RECT_F listClip = D2D1::RectF(area.left, y, area.right, area.bottom);
    float listH = listClip.bottom - listClip.top;
    const float rowH = 52.0f;
    const float rowGap = 6.0f;

    int n = static_cast<int>(config_->items.size());
    float totalH = n * rowH + std::max(0, n - 1) * rowGap + 8.0f;
    maxScrollY_ = std::max(0.0f, totalH - listH);
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScrollY_);

    rt_->PushAxisAlignedClip(listClip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    for (int i = 0; i < n; ++i) {
        float ry = listClip.top + i * (rowH + rowGap) - scrollY_;
        if (ry + rowH < listClip.top - 4.0f || ry > listClip.bottom + 4.0f) continue;

        const auto& it = config_->items[i];
        D2D1_RECT_F rowRc = D2D1::RectF(listClip.left, ry, listClip.right - 8.0f, ry + rowH);
        DrawRounded(rowRc, 8.0f, palette_.surfaceCard, &palette_.borderSubtle);

        // Clip-aware row body hit zone (for drag-and-drop targeting!)
        D2D1_RECT_F clippedRow = D2D1::RectF(rowRc.left, std::max(rowRc.top, listClip.top),
                                             rowRc.right, std::min(rowRc.bottom, listClip.bottom));
        if (clippedRow.bottom > clippedRow.top) {
            hitZones_.push_back({ HitKind::RowBody, i, clippedRow });
        }

        // Icon preview
        D2D1_RECT_F irc = D2D1::RectF(rowRc.left + 10.0f, ry + 7.0f, rowRc.left + 48.0f, ry + 45.0f);
        ID2D1Bitmap* bmp = GetPreviewIcon(it, *activeTheme_);
        if (bmp) {
            rt_->DrawBitmap(bmp, irc, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }

        // App Name & Key
        std::wstring label = it.name + L"   [" + it.key + L"]";
        brush_->SetColor(palette_.textPrimary);
        rt_->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), fmtSub_,
                       D2D1::RectF(rowRc.left + 58.0f, ry + 4.0f, rowRc.right - 310.0f, ry + 28.0f), brush_);

        std::wstring sub = YamlStore::ResolveIconSource(it, *activeTheme_);
        std::wstring subShort = fs::path(sub).filename().wstring();
        if (subShort.empty()) subShort = sub;
        brush_->SetColor(palette_.textMuted);
        rt_->DrawTextW(subShort.c_str(), static_cast<UINT32>(subShort.size()), fmtSmall_,
                       D2D1::RectF(rowRc.left + 58.0f, ry + 27.0f, rowRc.right - 310.0f, ry + 47.0f), brush_);

        // Inline action pills on right
        float bx = rowRc.right - 10.0f;
        float by = ry + 11.0f;
        float bh = 30.0f;

        auto addMiniBtn = [&](HitKind kind, float bw, const wchar_t* txt, bool active = false, bool danger = false) {
            bx -= bw;
            D2D1_RECT_F brc = D2D1::RectF(bx, by, bx + bw, by + bh);
            bool hov = (hovered_.kind == kind && hovered_.index == i);
            D2D1_COLOR_F bg = active ? palette_.accent : (hov ? (danger ? palette_.dangerHover : palette_.surfaceHover) : palette_.surfaceActiveTab);
            DrawRounded(brc, 5.0f, bg, active ? nullptr : &palette_.borderSubtle);
            brush_->SetColor(active ? D2D1::ColorF(1, 1, 1, 1) : palette_.textPrimary);
            rt_->DrawTextW(txt, static_cast<UINT32>(wcslen(txt)), fmtBodyCenter_, brc, brush_);

            D2D1_RECT_F cb = D2D1::RectF(brc.left, std::max(brc.top, listClip.top),
                                         brc.right, std::min(brc.bottom, listClip.bottom));
            if (cb.bottom > cb.top) hitZones_.push_back({ kind, i, cb });
            bx -= 5.0f;
        };

        addMiniBtn(HitKind::RowDelete,     30.0f, L"删", false, true);
        addMiniBtn(HitKind::RowRename,     44.0f, L"改名");
        addMiniBtn(HitKind::RowMoveRight,  28.0f, L"↓");
        addMiniBtn(HitKind::RowMoveLeft,   28.0f, L"↑");
        if (i > 0) {
            addMiniBtn(HitKind::RowToggleSep, 54.0f, L"分隔线", it.separatorBefore);
        }
        addMiniBtn(HitKind::RowResetIcon,  44.0f, L"原版");
        addMiniBtn(HitKind::RowChangeIcon, 56.0f, L"换图标", true);
    }

    // Scrollbar
    if (maxScrollY_ > 1.0f) {
        float thumbH = std::max(28.0f, listH * (listH / totalH));
        float thumbY = listClip.top + (scrollY_ / maxScrollY_) * (listH - thumbH);
        DrawRounded(D2D1::RectF(listClip.right - 4.0f, thumbY, listClip.right - 1.0f, thumbY + thumbH), 1.5f, palette_.textMuted);
    }

    rt_->PopAxisAlignedClip();
}

void ControlPanelWindow::RenderSettingsTab(const D2D1_RECT_F& area) {
    maxScrollY_ = 0.0f;
    scrollY_ = 0.0f;

    float y = area.top;
    brush_->SetColor(palette_.textPrimary);
    rt_->DrawTextW(L"弹簧物理动效与行为调节", 11, fmtTitle_, D2D1::RectF(area.left, y, area.right, y + 32), brush_);
    y += 42.0f;

    auto drawSliderRow = [&](const wchar_t* label, const std::wstring& valStr,
                             float norm, HitKind kind, D2D1_RECT_F& outTrack) {
        D2D1_RECT_F card = D2D1::RectF(area.left, y, area.right, y + 58.0f);
        DrawRounded(card, 9.0f, palette_.surfaceCard, &palette_.borderSubtle);

        brush_->SetColor(palette_.textPrimary);
        rt_->DrawTextW(label, static_cast<UINT32>(wcslen(label)), fmtSub_,
                       D2D1::RectF(card.left + 16, card.top, card.left + 220, card.bottom), brush_);

        brush_->SetColor(palette_.accent);
        rt_->DrawTextW(valStr.c_str(), static_cast<UINT32>(valStr.size()), fmtSub_,
                       D2D1::RectF(card.right - 84, card.top, card.right - 12, card.bottom), brush_);

        outTrack = D2D1::RectF(card.left + 230.0f, card.top + 14.0f, card.right - 102.0f, card.bottom - 14.0f);
        DrawSlider(outTrack, norm);
        hitZones_.push_back({ kind, 0, outTrack });
        y += 66.0f;
    };

    wchar_t buf[64] = {};
    swprintf_s(buf, L"%.0f px", config_->baseIconDip);
    drawSliderRow(L"图标基础尺寸", buf, (config_->baseIconDip - 36.0f) / (64.0f - 36.0f),
                  HitKind::SliderBaseSize, sliderBaseRc_);

    swprintf_s(buf, L"%.2f x", config_->maxHoverScale);
    drawSliderRow(L"鼠标悬停鱼眼放大倍率", buf, (config_->maxHoverScale - 1.0f) / (2.0f - 1.0f),
                  HitKind::SliderHoverScale, sliderZoomRc_);

    swprintf_s(buf, L"%.0f px", config_->waveRadiusDip);
    drawSliderRow(L"相邻图标波浪联动范围", buf, (config_->waveRadiusDip - 60.0f) / (200.0f - 60.0f),
                  HitKind::SliderWaveRadius, sliderWaveRc_);

    auto drawSwitchRow = [&](const wchar_t* label, bool on, HitKind kind) {
        D2D1_RECT_F card = D2D1::RectF(area.left, y, area.right, y + 48.0f);
        DrawRounded(card, 9.0f, palette_.surfaceCard, &palette_.borderSubtle);
        brush_->SetColor(palette_.textPrimary);
        rt_->DrawTextW(label, static_cast<UINT32>(wcslen(label)), fmtSub_,
                       D2D1::RectF(card.left + 16, card.top, card.right - 80, card.bottom), brush_);

        D2D1_RECT_F swRc = D2D1::RectF(card.right - 60.0f, card.top + 12.0f, card.right - 16.0f, card.bottom - 12.0f);
        DrawToggleSwitch(swRc, on);
        hitZones_.push_back({ kind, 0, card });
        y += 55.0f;
    };

    drawSwitchRow(L"停靠在屏幕底部（关闭 = 停靠在屏幕顶部）", config_->dockEdge == DockEdge::Bottom, HitKind::ToggleEdge);
    drawSwitchRow(L"贴边自动隐藏（鼠标移到屏幕边缘瞬间滑出）", config_->autoHide, HitKind::ToggleAutoHide);
    drawSwitchRow(L"左键双击启动软件（关闭 = 单击直接启动）", config_->doubleClickLaunch, HitKind::ToggleDoubleClick);
    drawSwitchRow(L"开机自动启动 Mydesk", ShellUtils::IsAutoStartEnabled(), HitKind::ToggleAutoStart);

    D2D1_RECT_F rstBtn = D2D1::RectF(area.left, y + 6.0f, area.left + 200.0f, y + 40.0f);
    DrawRounded(rstBtn, 6.0f, (hovered_.kind == HitKind::ResetPhysicsBtn) ? palette_.surfaceHover : palette_.surfaceCard, &palette_.borderSubtle);
    brush_->SetColor(palette_.textPrimary);
    rt_->DrawTextW(L"恢复默认动效参数", 8, fmtBodyCenter_, rstBtn, brush_);
    hitZones_.push_back({ HitKind::ResetPhysicsBtn, 0, rstBtn });
}

ControlPanelWindow::HitZone ControlPanelWindow::HitTest(float x, float y) const {
    for (auto it = hitZones_.rbegin(); it != hitZones_.rend(); ++it) {
        if (PtInRectF(it->rect, x, y)) return *it;
    }
    return {};
}

void ControlPanelWindow::UpdateSliderDrag(HitKind sliderKind, float x) {
    if (!config_) return;
    if (sliderKind == HitKind::SliderBaseSize) {
        float t = std::clamp((x - sliderBaseRc_.left) / std::max(1.0f, sliderBaseRc_.right - sliderBaseRc_.left), 0.0f, 1.0f);
        config_->baseIconDip = std::round(36.0f + t * (64.0f - 36.0f));
    } else if (sliderKind == HitKind::SliderHoverScale) {
        float t = std::clamp((x - sliderZoomRc_.left) / std::max(1.0f, sliderZoomRc_.right - sliderZoomRc_.left), 0.0f, 1.0f);
        config_->maxHoverScale = std::round((1.0f + t * 1.0f) * 20.0f) / 20.0f;
    } else if (sliderKind == HitKind::SliderWaveRadius) {
        float t = std::clamp((x - sliderWaveRc_.left) / std::max(1.0f, sliderWaveRc_.right - sliderWaveRc_.left), 0.0f, 1.0f);
        config_->waveRadiusDip = std::round(60.0f + t * (200.0f - 60.0f));
    }
    if (onDockSync_) onDockSync_(false);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ControlPanelWindow::OnLeftDown(float x, float y) {
    pressed_ = HitTest(x, y);
    if (pressed_.kind == HitKind::SliderBaseSize ||
        pressed_.kind == HitKind::SliderHoverScale ||
        pressed_.kind == HitKind::SliderWaveRadius) {
        draggingSlider_ = pressed_.kind;
        SetCapture(hwnd_);
        UpdateSliderDrag(draggingSlider_, x);
    }
}

void ControlPanelWindow::OnMouseMove(float x, float y, WPARAM wParam) {
    if (draggingSlider_ != HitKind::None && (wParam & MK_LBUTTON)) {
        UpdateSliderDrag(draggingSlider_, x);
        return;
    }
    HitZone hz = HitTest(x, y);
    if (hz.kind != hovered_.kind || hz.index != hovered_.index) {
        hovered_ = hz;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void ControlPanelWindow::OnLeftUp(float x, float y) {
    if (draggingSlider_ != HitKind::None) {
        ReleaseCapture();
        draggingSlider_ = HitKind::None;
        YamlStore::SaveConfig(*config_);
        return;
    }

    HitZone rel = HitTest(x, y);
    bool match = (rel.kind == pressed_.kind && rel.index == pressed_.index);
    pressed_ = {};
    if (!match || !config_) return;

    switch (rel.kind) {
        case HitKind::NavTab:
            activeTab_ = static_cast<Tab>(rel.index);
            scrollY_ = 0.0f;
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case HitKind::OpenDataDirBtn:
            ShellUtils::LaunchViaExplorer(L"explorer.exe", ShellUtils::GetDataDirectory());
            break;
        case HitKind::ThemeCard:
            if (rel.index >= 0 && rel.index < static_cast<int>(themes_.size())) {
                ActionSwitchTheme(themes_[rel.index].id);
            }
            break;
        case HitKind::NewThemeBtn:
            ActionCreateNewTheme();
            break;
        case HitKind::ExportPresetBtn:
            ActionExportPreset();
            break;
        case HitKind::ImportPresetBtn:
            ActionImportPreset();
            break;
        case HitKind::AddAppBtn:
            ActionAddApp();
            break;
        case HitKind::RowChangeIcon:
            ActionChangeItemIcon(rel.index);
            break;
        case HitKind::RowResetIcon:
            ActionResetItemIcon(rel.index);
            break;
        case HitKind::RowToggleSep:
            if (rel.index > 0 && rel.index < static_cast<int>(config_->items.size())) {
                config_->items[rel.index].separatorBefore = !config_->items[rel.index].separatorBefore;
                YamlStore::SaveConfig(*config_);
                if (onDockSync_) onDockSync_(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case HitKind::RowMoveLeft:
            if (rel.index > 0 && rel.index < static_cast<int>(config_->items.size())) {
                std::swap(config_->items[rel.index], config_->items[rel.index - 1]);
                config_->items[0].separatorBefore = false;
                YamlStore::SaveConfig(*config_);
                if (onDockSync_) onDockSync_(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case HitKind::RowMoveRight:
            if (rel.index >= 0 && rel.index + 1 < static_cast<int>(config_->items.size())) {
                std::swap(config_->items[rel.index], config_->items[rel.index + 1]);
                config_->items[0].separatorBefore = false;
                YamlStore::SaveConfig(*config_);
                if (onDockSync_) onDockSync_(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case HitKind::RowRename:
            if (rel.index >= 0 && rel.index < static_cast<int>(config_->items.size())) {
                std::wstring nm = config_->items[rel.index].name;
                if (ShowInputDialog(hwnd_, L"重命名软件", L"请输入显示名称：", nm, palette_.isDark) && !nm.empty()) {
                    config_->items[rel.index].name = nm;
                    YamlStore::SaveConfig(*config_);
                    if (onDockSync_) onDockSync_(false);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
            }
            break;
        case HitKind::RowDelete:
            if (rel.index >= 0 && rel.index < static_cast<int>(config_->items.size())) {
                config_->items.erase(config_->items.begin() + rel.index);
                if (!config_->items.empty()) config_->items[0].separatorBefore = false;
                YamlStore::SaveConfig(*config_);
                if (onDockSync_) onDockSync_(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case HitKind::ToggleEdge:
            config_->dockEdge = (config_->dockEdge == DockEdge::Top) ? DockEdge::Bottom : DockEdge::Top;
            YamlStore::SaveConfig(*config_);
            if (onDockSync_) onDockSync_(false);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case HitKind::ToggleAutoHide:
            config_->autoHide = !config_->autoHide;
            YamlStore::SaveConfig(*config_);
            if (onDockSync_) onDockSync_(false);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case HitKind::ToggleDoubleClick:
            config_->doubleClickLaunch = !config_->doubleClickLaunch;
            YamlStore::SaveConfig(*config_);
            if (onDockSync_) onDockSync_(false);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case HitKind::ToggleAutoStart:
            ShellUtils::SetAutoStartEnabled(!ShellUtils::IsAutoStartEnabled());
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case HitKind::ResetPhysicsBtn:
            config_->baseIconDip = 46.0f;
            config_->maxHoverScale = 1.55f;
            config_->waveRadiusDip = 115.0f;
            YamlStore::SaveConfig(*config_);
            if (onDockSync_) onDockSync_(false);
            ShowToast(L"已恢复推荐动效参数 (46px / 1.55x / 115px)");
            break;
        default:
            break;
    }
}

void ControlPanelWindow::ActionSwitchTheme(const std::wstring& themeId) {
    if (!config_) return;
    config_->activeTheme = themeId;
    YamlStore::SaveConfig(*config_);
    if (onDockSync_) onDockSync_(true);
    ShowToast(L"已切换至主题：" + activeTheme_->displayName);
}

void ControlPanelWindow::ActionCreateNewTheme() {
    std::wstring display = L"我的自定义主题";
    if (!ShowInputDialog(hwnd_, L"新建主题", L"请输入新主题名称：", display, palette_.isDark) || display.empty()) {
        return;
    }
    std::wstring id = ShellUtils::SanitizeKey(display);
    if (id == L"default") id = L"custom_theme";

    ThemePack nt;
    nt.id = id;
    nt.displayName = display;
    nt.useNativeIcons = false;

    // Copy current active theme's icons as a convenient starting point
    std::error_code ec;
    fs::path dstDir = fs::path(YamlStore::GetThemesRootDir()) / nt.id / L"icons";
    fs::create_directories(dstDir, ec);
    if (activeTheme_ && !activeTheme_->useNativeIcons) {
        for (const auto& kv : activeTheme_->iconMap) {
            if (fs::exists(kv.second, ec)) {
                fs::path dst = dstDir / fs::path(kv.second).filename();
                fs::copy_file(kv.second, dst, fs::copy_options::overwrite_existing, ec);
                nt.iconMap[kv.first] = dst.wstring();
            }
        }
    }
    YamlStore::SaveTheme(nt);
    ReloadThemeList();
    ActionSwitchTheme(nt.id);
}

void ControlPanelWindow::ActionExportPreset() {
    std::wstring dstDir = ShellUtils::BrowseForFolder(
        hwnd_, L"选择导出预设包的保存目录", YamlStore::GetPresetsRootDir());
    if (dstDir.empty()) return;

    std::wstring outPath;
    if (YamlStore::ExportPreset(dstDir, *config_, *activeTheme_, outPath)) {
        ShowToast(L"预设已导出：" + fs::path(outPath).filename().wstring());
        ShellUtils::LaunchViaExplorer(L"explorer.exe", outPath);
    } else {
        ShowToast(L"导出失败，请检查目标目录权限");
    }
}

void ControlPanelWindow::ActionImportPreset() {
    std::wstring srcDir = ShellUtils::BrowseForFolder(
        hwnd_, L"选择要导入的预设文件夹（含 preset.yaml 或图标文件夹）", YamlStore::GetPresetsRootDir());
    if (srcDir.empty()) return;

    AppConfig importedCfg;
    if (YamlStore::ImportPreset(wicFactory_, srcDir, importedCfg)) {
        *config_ = std::move(importedCfg);
        ReloadThemeList();
        if (onDockSync_) onDockSync_(true);
        ShowToast(L"预设导入成功并已立即生效！");
    } else {
        ShowToast(L"导入失败，未找到有效的预设或图标");
    }
}

void ControlPanelWindow::ActionChangeItemIcon(int idx, const std::wstring& droppedFile) {
    if (!config_ || !activeTheme_ || idx < 0 || idx >= static_cast<int>(config_->items.size())) return;

    std::wstring file = droppedFile;
    if (file.empty()) {
        std::wstring initDir = (fs::path(YamlStore::GetThemesRootDir()) / activeTheme_->id / L"icons").wstring();
        file = ShellUtils::BrowseForIconFile(
            hwnd_, L"为「" + config_->items[idx].name + L"」选择新图标（大图将自动算法优化为 256x256）", initDir);
    }
    if (file.empty()) return;

    if (YamlStore::AssignProcessedIcon(wicFactory_, *config_, *activeTheme_, idx, file)) {
        ReloadThemeList();
        if (onDockSync_) onDockSync_(true);
        ShowToast(L"已智能优化并更新「" + config_->items[idx].name + L"」图标！");
    } else {
        ShowToast(L"图片处理失败，请确认图片格式有效");
    }
}

void ControlPanelWindow::ActionResetItemIcon(int idx) {
    if (!config_ || !activeTheme_ || idx < 0 || idx >= static_cast<int>(config_->items.size())) return;
    auto& it = config_->items[idx];
    it.customIcon.clear();
    if (!activeTheme_->useNativeIcons) {
        auto mapIt = activeTheme_->iconMap.find(it.key);
        if (mapIt != activeTheme_->iconMap.end()) {
            std::error_code ec;
            fs::remove(mapIt->second, ec);
            activeTheme_->iconMap.erase(mapIt);
            YamlStore::SaveTheme(*activeTheme_);
        }
    }
    YamlStore::SaveConfig(*config_);
    ReloadThemeList();
    if (onDockSync_) onDockSync_(true);
    ShowToast(L"已恢复「" + it.name + L"」为系统原版图标");
}

void ControlPanelWindow::ActionAddApp() {
    std::wstring file = ShellUtils::BrowseForFile(hwnd_, L"选择要添加到 Dock 的程序或快捷方式");
    if (file.empty()) return;
    config_->items.push_back(ShellUtils::CreateItemFromPath(file));
    YamlStore::SaveConfig(*config_);
    if (onDockSync_) onDockSync_(false);
    ShowToast(L"已添加到 Dock 栏末尾");
}

void ControlPanelWindow::OnDropFiles(HDROP hDrop) {
    POINT pt{};
    DragQueryPoint(hDrop, &pt);
    float x = static_cast<float>(pt.x) / dpiScale_;
    float y = static_cast<float>(pt.y) / dpiScale_;

    wchar_t path[MAX_PATH * 2] = {};
    UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
    if (count > 0 && DragQueryFileW(hDrop, 0, path, MAX_PATH * 2) > 0) {
        if (activeTab_ == Tab::Icons) {
            // Find which row was dropped onto!
            int targetRow = -1;
            for (const auto& hz : hitZones_) {
                if (hz.kind == HitKind::RowBody && PtInRectF(hz.rect, x, y)) {
                    targetRow = hz.index;
                    break;
                }
            }
            std::wstring ext = fs::path(path).extension().wstring();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
            bool isImg = (ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".webp" || ext == L".ico" || ext == L".bmp");
            if (targetRow >= 0 && isImg) {
                DragFinish(hDrop);
                ActionChangeItemIcon(targetRow, path);
                return;
            }
        }
        // Otherwise treat dropped .exe/.lnk as adding new apps
        for (UINT i = 0; i < count; ++i) {
            if (DragQueryFileW(hDrop, i, path, MAX_PATH * 2) > 0) {
                config_->items.push_back(ShellUtils::CreateItemFromPath(path));
            }
        }
        YamlStore::SaveConfig(*config_);
        if (onDockSync_) onDockSync_(false);
        ShowToast(L"已拖入添加 " + std::to_wstring(count) + L" 个项目");
    }
    DragFinish(hDrop);
}

LRESULT CALLBACK ControlPanelWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ControlPanelWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ControlPanelWindow*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<ControlPanelWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT ControlPanelWindow::WndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            Render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            if (rt_) rt_->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
            TrackMouseEvent(&tme);
            OnMouseMove(static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_,
                        static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_, wParam);
            return 0;
        }
        case WM_MOUSELEAVE:
            hovered_ = {};
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN:
            OnLeftDown(static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_,
                       static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP:
            OnLeftUp(static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_,
                     static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_MOUSEWHEEL:
            if (maxScrollY_ > 0.0f) {
                scrollY_ = std::clamp(scrollY_ - (GET_WHEEL_DELTA_WPARAM(wParam) / 120.0f) * 52.0f, 0.0f, maxScrollY_);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        case WM_DROPFILES:
            OnDropFiles(reinterpret_cast<HDROP>(wParam));
            return 0;
        case WM_CLOSE:
            CloseAndFreeMemory();
            return 0;
        case WM_DESTROY:
            hwnd_ = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace mydesk
