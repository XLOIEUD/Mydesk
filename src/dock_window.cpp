#include "dock_window.h"
#include "yaml_store.h"
#include "dialogs.h"
#include "brand_icon.h"

#include <windowsx.h>
#include <filesystem>
#include <algorithm>
#include <cmath>

namespace fs = std::filesystem;

namespace mydesk {

namespace {

constexpr UINT kMsgTrayIcon = WM_APP + 101;
constexpr UINT_PTR kTimerAnim = 1;
constexpr UINT_PTR kTimerEdgePoll = 2;
constexpr int kHotkeyToggleId = 0x4D44;

constexpr float kIconGapDip       = 10.0f;
constexpr float kSeparatorSpanDip = 14.0f;
constexpr float kEdgeMarginDip    = 6.0f;
constexpr float kSidePaddingDip   = 74.0f;
constexpr float kPi               = 3.14159265358979323846f;

// Menu command IDs
constexpr UINT kCmdItemOpen       = 2001;
constexpr UINT kCmdItemAdmin      = 2002;
constexpr UINT kCmdItemLocation   = 2003;
constexpr UINT kCmdItemRename     = 2004;
constexpr UINT kCmdItemToggleSep  = 2005;
constexpr UINT kCmdItemDelete     = 2006;
constexpr UINT kCmdEmptyBin       = 2007;
constexpr UINT kCmdEmptyBinSilent = 2008;
constexpr UINT kCmdChangeIcon     = 2009;
constexpr UINT kCmdResetIcon      = 2010;

constexpr UINT kCmdControlPanel   = 3000;
constexpr UINT kCmdAddUrl         = 3001;
constexpr UINT kCmdImportDesktop  = 3002;
constexpr UINT kCmdEdgeTop        = 3003;
constexpr UINT kCmdEdgeBottom     = 3004;
constexpr UINT kCmdAutoHide       = 3005;
constexpr UINT kCmdAutoStart      = 3006;
constexpr UINT kCmdExit           = 3007;
constexpr UINT kCmdOpenDataFolder = 3008;
constexpr UINT kCmdThemeBase      = 3200;

template <typename T>
void SafeRelease(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

bool PtInRectF(const D2D1_RECT_F& rc, float x, float y) {
    return x >= rc.left && x <= rc.right && y >= rc.top && y <= rc.bottom;
}

} // namespace

DockWindow::DockWindow() {
    QueryPerformanceFrequency(&perfFreq_);
    QueryPerformanceCounter(&lastFrameTime_);
}

DockWindow::~DockWindow() {
    controlPanel_.CloseAndFreeMemory();
    RemoveTrayIcon();
    ClearIconCache();
    DiscardLayeredSurface();
    SafeRelease(fontTooltip_);
    SafeRelease(fontIcon_);
    SafeRelease(dwriteFactory_);
    SafeRelease(wicFactory_);
    SafeRelease(d2dFactory_);
}

bool DockWindow::InitDeviceIndependentResources() {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory_))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&dwriteFactory_)))) return false;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IWICImagingFactory, reinterpret_cast<void**>(&wicFactory_)))) return false;

    dwriteFactory_->CreateTextFormat(
        L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        13.0f, L"zh-CN", &fontTooltip_);
    if (fontTooltip_) {
        fontTooltip_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fontTooltip_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fontTooltip_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    dwriteFactory_->CreateTextFormat(
        L"Segoe Fluent Icons", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        22.0f, L"en-US", &fontIcon_);
    if (fontIcon_) {
        fontIcon_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fontIcon_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    return true;
}

bool DockWindow::Create(HINSTANCE hInstance) {
    hInstance_ = hInstance;
    if (!InitDeviceIndependentResources()) return false;

    // Bootstrap MydeskData/config.yaml + themes/default on first launch
    YamlStore::EnsureBootstrapped();
    config_ = YamlStore::LoadConfig();
    activeTheme_ = YamlStore::LoadTheme(config_.activeTheme);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = 0;
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(101));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpszClassName = L"MydeskWin11FluentDockClass";
    if (!RegisterClassExW(&wc)) return false;

    hwnd_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_ACCEPTFILES,
        wc.lpszClassName,
        L"Mydesk Win11 Dock",
        WS_POPUP,
        0, 0, 260, 148,
        nullptr, nullptr, hInstance_, this);
    if (!hwnd_) return false;

    dpi_ = GetDpiForWindow(hwnd_);
    dpiScale_ = static_cast<float>(dpi_) / 96.0f;

    palette_ = Win11Theme::BuildPalette(config_.themeMode);
    AddTrayIcon();
    RegisterHotKey(hwnd_, kHotkeyToggleId, MOD_ALT | MOD_NOREPEAT, VK_SPACE);
    SetTimer(hwnd_, kTimerEdgePoll, 55, nullptr);

    slideProgress_ = 1.0f;
    targetSlide_ = 1.0f;
    ComputeWindowGeometry();
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    RenderFrame();
    ShellUtils::TrimWorkingSet();
    return true;
}

bool DockWindow::EnsureLayeredSurface(int widthPx, int heightPx) {
    widthPx = std::max(1, widthPx);
    heightPx = std::max(1, heightPx);
    if (dcTarget_ && memDC_ && dibBitmap_ && surfaceW_ == widthPx && surfaceH_ == heightPx) return true;

    DiscardLayeredSurface();

    HDC screenDC = GetDC(nullptr);
    memDC_ = CreateCompatibleDC(screenDC);
    ReleaseDC(nullptr, screenDC);
    if (!memDC_) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = widthPx;
    bmi.bmiHeader.biHeight = -heightPx;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    dibBitmap_ = CreateDIBSection(memDC_, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dibBitmap_) { DiscardLayeredSurface(); return false; }
    oldBitmap_ = static_cast<HBITMAP>(SelectObject(memDC_, dibBitmap_));

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(dpi_), static_cast<float>(dpi_));

    if (FAILED(d2dFactory_->CreateDCRenderTarget(&rtProps, &dcTarget_)) || !dcTarget_) {
        DiscardLayeredSurface();
        return false;
    }

    dcTarget_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    dcTarget_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    dcTarget_->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush_);

    surfaceW_ = widthPx;
    surfaceH_ = heightPx;
    return brush_ != nullptr;
}

void DockWindow::DiscardLayeredSurface() {
    ClearIconCache();
    SafeRelease(brush_);
    SafeRelease(dcTarget_);
    if (memDC_) {
        if (oldBitmap_) { SelectObject(memDC_, oldBitmap_); oldBitmap_ = nullptr; }
        if (dibBitmap_) { DeleteObject(dibBitmap_); dibBitmap_ = nullptr; }
        DeleteDC(memDC_);
        memDC_ = nullptr;
    }
    surfaceW_ = 0;
    surfaceH_ = 0;
}

void DockWindow::ClearIconCache() {
    for (auto& kv : iconCache_) SafeRelease(kv.second);
    iconCache_.clear();
}

void DockWindow::ReloadActiveThemePack() {
    activeTheme_ = YamlStore::LoadTheme(config_.activeTheme);
    ClearIconCache();
}

ID2D1Bitmap* DockWindow::GetOrLoadIcon(const ShortcutItem& item) {
    auto it = iconCache_.find(item.id);
    if (it != iconCache_.end()) return it->second;

    if (!dcTarget_ || !wicFactory_) return nullptr;
    std::wstring resolved = YamlStore::ResolveIconSource(item, activeTheme_);
    ID2D1Bitmap* bmp = ShellUtils::LoadIconBitmapFromSource(
        dcTarget_, wicFactory_, resolved, item.iconIndex, item.isUrl, 128);
    iconCache_[item.id] = bmp;
    return bmp;
}

void DockWindow::RefreshTheme() {
    palette_ = Win11Theme::BuildPalette(config_.themeMode);
    UpdateTrayIcon();
    if (hwnd_) RenderFrame();
}

void DockWindow::ComputeWindowGeometry() {
    POINT pt{ 0, 0 };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi)) monitorRect_ = mi.rcMonitor;
    else monitorRect_ = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };

    const auto& items = config_.items;
    if (animStates_.size() != items.size()) {
        animStates_.assign(items.size(), IconAnimState{});
    }

    int count = static_cast<int>(items.size());
    int sepCount = 0;
    for (int i = 1; i < count; ++i) {
        if (items[i].separatorBefore) ++sepCount;
    }

    float baseSz = config_.baseIconDip;
    float maxZoom = config_.maxHoverScale;
    float baseRowDip = count * baseSz + std::max(0, count - 1) * kIconGapDip + sepCount * kSeparatorSpanDip;
    float extraZoomDip = std::min(count, 5) * (baseSz * (maxZoom - 1.0f));
    float desiredWDip = std::max(260.0f, baseRowDip + extraZoomDip + kSidePaddingDip * 2.0f);
    float desiredHDip = kEdgeMarginDip + baseSz * maxZoom + 60.0f; // extra headroom for bounce + tooltip

    int monW = monitorRect_.right - monitorRect_.left;
    winW_ = std::min(monW, static_cast<int>(std::round(desiredWDip * dpiScale_)));
    winH_ = static_cast<int>(std::round(desiredHDip * dpiScale_));
    winX_ = monitorRect_.left + (monW - winW_) / 2;
    winY_ = (config_.dockEdge == DockEdge::Bottom) ? (monitorRect_.bottom - winH_) : monitorRect_.top;

    EnsureLayeredSurface(winW_, winH_);
}

void DockWindow::StartAnimLoop() {
    if (!animRunning_ && hwnd_) {
        animRunning_ = true;
        QueryPerformanceCounter(&lastFrameTime_);
        SetTimer(hwnd_, kTimerAnim, 8, nullptr); // ~120Hz tick
    }
}

void DockWindow::StopAnimLoopIfSettled() {
    if (!animRunning_) return;

    bool settled = std::fabs(slideProgress_ - targetSlide_) < 0.0015f;
    float targetTipAlpha = (hoveredIndex_ >= 0 && slideProgress_ > 0.7f && draggingIndex_ < 0) ? 1.0f : 0.0f;
    if (std::fabs(tooltipAlpha_ - targetTipAlpha) > 0.003f) settled = false;

    for (const auto& st : animStates_) {
        if (std::fabs(st.scale - st.targetScale) > 0.0015f ||
            std::fabs(st.scaleVel) > 0.008f ||
            std::fabs(st.bounceOffset) > 0.15f ||
            std::fabs(st.bounceVel) > 1.0f) {
            settled = false;
            break;
        }
    }

    if (settled) {
        slideProgress_ = targetSlide_;
        tooltipAlpha_ = targetTipAlpha;
        for (auto& st : animStates_) {
            st.scale = st.targetScale;
            st.scaleVel = 0.0f;
            st.bounceOffset = 0.0f;
            st.bounceVel = 0.0f;
        }
        animRunning_ = false;
        KillTimer(hwnd_, kTimerAnim);
        RenderFrame();
        if (!controlPanel_.IsOpen() && (slideProgress_ <= 0.001f || !pointerInside_)) {
            ShellUtils::TrimWorkingSet();
        }
    }
}

void DockWindow::UpdateAnimation() {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    float dt = static_cast<float>(now.QuadPart - lastFrameTime_.QuadPart) /
               static_cast<float>(perfFreq_.QuadPart);
    lastFrameTime_ = now;
    dt = std::clamp(dt, 0.001f, 0.032f);

    slideProgress_ += (targetSlide_ - slideProgress_) * (1.0f - std::exp(-dt * 17.0f));

    const auto& items = config_.items;
    if (animStates_.size() != items.size()) {
        animStates_.assign(items.size(), IconAnimState{});
    }

    // Second-order spring-damper parameters (omega = 26 rad/s, zeta = 0.85 near-critical damping)
    constexpr float kOmega = 26.0f;
    constexpr float kZeta  = 0.85f;
    constexpr float kBounceOmega = 22.0f;
    constexpr float kBounceZeta  = 0.58f;

    bool activeHover = pointerInside_ && (slideProgress_ > 0.6f) && (draggingIndex_ < 0);
    float waveR = config_.waveRadiusDip;
    float maxZoom = config_.maxHoverScale;

    for (size_t i = 0; i < animStates_.size(); ++i) {
        auto& st = animStates_[i];
        float target = 1.0f;
        if (activeHover) {
            float cx = (st.drawRect.left + st.drawRect.right) * 0.5f;
            if (cx <= 0.1f) cx = (winW_ / dpiScale_) * 0.5f;
            float dist = std::fabs(cursorDipX_ - cx);
            if (dist < waveR) {
                float wave = 0.5f * (1.0f + std::cos(kPi * dist / waveR));
                target = 1.0f + (maxZoom - 1.0f) * wave;
            }
            if (static_cast<int>(i) == pressedIndex_) {
                target *= 0.91f;
            }
        }
        st.targetScale = target;

        // Semi-implicit Euler spring integration for scale
        float accel = (target - st.scale) * (kOmega * kOmega) - (2.0f * kZeta * kOmega) * st.scaleVel;
        st.scaleVel += accel * dt;
        st.scale = std::clamp(st.scale + st.scaleVel * dt, 0.75f, 2.4f);

        // Launch hop spring integration
        if (std::fabs(st.bounceOffset) > 0.01f || std::fabs(st.bounceVel) > 0.01f) {
            float bAcc = (-st.bounceOffset) * (kBounceOmega * kBounceOmega) -
                         (2.0f * kBounceZeta * kBounceOmega) * st.bounceVel;
            st.bounceVel += bAcc * dt;
            st.bounceOffset += st.bounceVel * dt;
            if (st.bounceOffset < 0.0f) {
                st.bounceOffset = 0.0f;
                st.bounceVel = -st.bounceVel * 0.35f; // crisp floor rebound
            }
        }
    }

    float targetTipAlpha = (hoveredIndex_ >= 0 && slideProgress_ > 0.7f && draggingIndex_ < 0) ? 1.0f : 0.0f;
    tooltipAlpha_ += (targetTipAlpha - tooltipAlpha_) * (1.0f - std::exp(-dt * 19.0f));
    if (hoveredIndex_ >= 0 && hoveredIndex_ < static_cast<int>(animStates_.size())) {
        lastTooltipIndex_ = hoveredIndex_;
    }

    RenderFrame();
    StopAnimLoopIfSettled();
}

void DockWindow::DrawWin11Tooltip(float anchorX, float anchorY, const std::wstring& text, float alpha, bool below) {
    if (alpha <= 0.01f || text.empty() || !fontTooltip_) return;

    IDWriteTextLayout* layout = nullptr;
    dwriteFactory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                     fontTooltip_, 320.0f, 32.0f, &layout);
    float textW = 48.0f;
    if (layout) {
        DWRITE_TEXT_METRICS tm{};
        if (SUCCEEDED(layout->GetMetrics(&tm))) textW = tm.widthIncludingTrailingWhitespace;
        layout->Release();
    }

    float pillW = std::max(54.0f, textW + 24.0f);
    float pillH = 26.0f;
    float arrowW = 10.0f;
    float arrowH = 5.5f;
    float radius = 6.0f;

    float canvasW = static_cast<float>(winW_) / dpiScale_;
    float pillLeft = std::clamp(anchorX - pillW * 0.5f, 4.0f, canvasW - pillW - 4.0f);
    float pillRight = pillLeft + pillW;
    float arrowCx = std::clamp(anchorX, pillLeft + radius + arrowW * 0.5f, pillRight - radius - arrowW * 0.5f);

    float pillTop = below ? (anchorY + arrowH) : (anchorY - arrowH - pillH);
    float pillBottom = pillTop + pillH;
    D2D1_RECT_F pillRc = D2D1::RectF(pillLeft, pillTop, pillRight, pillBottom);

    ID2D1PathGeometry* triGeo = nullptr;
    if (SUCCEEDED(d2dFactory_->CreatePathGeometry(&triGeo)) && triGeo) {
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(triGeo->Open(&sink)) && sink) {
            if (below) {
                sink->BeginFigure(D2D1::Point2F(arrowCx, anchorY), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(D2D1::Point2F(arrowCx + arrowW * 0.5f, pillTop + 0.8f));
                sink->AddLine(D2D1::Point2F(arrowCx - arrowW * 0.5f, pillTop + 0.8f));
            } else {
                sink->BeginFigure(D2D1::Point2F(arrowCx, anchorY), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(D2D1::Point2F(arrowCx + arrowW * 0.5f, pillBottom - 0.8f));
                sink->AddLine(D2D1::Point2F(arrowCx - arrowW * 0.5f, pillBottom - 0.8f));
            }
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            sink->Release();
        }
    }

    D2D1_RECT_F shadowRc = D2D1::RectF(pillLeft, pillTop + 2.0f, pillRight, pillBottom + 2.5f);
    brush_->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.28f * alpha));
    dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(shadowRc, radius, radius), brush_);

    D2D1_COLOR_F bgCol = palette_.isDark
        ? D2D1::ColorF(0.14f, 0.14f, 0.17f, 0.90f * alpha)
        : D2D1::ColorF(0.98f, 0.98f, 0.99f, 0.94f * alpha);
    D2D1_COLOR_F borderCol = palette_.isDark
        ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.16f * alpha)
        : D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.12f * alpha);
    D2D1_COLOR_F textCol = palette_.isDark
        ? D2D1::ColorF(0.98f, 0.98f, 1.0f, 0.98f * alpha)
        : D2D1::ColorF(0.10f, 0.11f, 0.14f, 0.96f * alpha);

    brush_->SetColor(bgCol);
    dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(pillRc, radius, radius), brush_);
    if (triGeo) dcTarget_->FillGeometry(triGeo, brush_);

    brush_->SetColor(borderCol);
    dcTarget_->DrawRoundedRectangle(D2D1::RoundedRect(pillRc, radius, radius), brush_, 1.0f);

    brush_->SetColor(textCol);
    dcTarget_->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fontTooltip_, pillRc, brush_);

    if (triGeo) triGeo->Release();
}

void DockWindow::RenderFrame() {
    if (!hwnd_ || !EnsureLayeredSurface(winW_, winH_)) return;

    RECT bindRc{ 0, 0, surfaceW_, surfaceH_ };
    if (FAILED(dcTarget_->BindDC(memDC_, &bindRc))) return;

    dcTarget_->BeginDraw();
    dcTarget_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    float canvasW = static_cast<float>(surfaceW_) / dpiScale_;
    float canvasH = static_cast<float>(surfaceH_) / dpiScale_;
    bool isBottom = (config_.dockEdge == DockEdge::Bottom);
    float baseSz = config_.baseIconDip;

    const auto& items = config_.items;
    if (animStates_.size() != items.size()) {
        animStates_.assign(items.size(), IconAnimState{});
    }

    if (!(slideProgress_ <= 0.02f && config_.autoHide)) {
        float totalW = 0.0f;
        int anchorIdx = -1;
        float anchorCenterOffset = 0.0f;

        for (size_t i = 0; i < items.size(); ++i) {
            if (i > 0) {
                totalW += kIconGapDip;
                if (items[i].separatorBefore) totalW += kSeparatorSpanDip;
            }
            float w = baseSz * animStates_[i].scale;
            if (items[i].key == L"edge" || items[i].name == L"Edge") {
                anchorIdx = static_cast<int>(i);
                anchorCenterOffset = totalW + w * 0.5f;
            }
            totalW += w;
        }

        float slideOffset = (1.0f - slideProgress_) * (baseSz + 26.0f);
        float startX = (anchorIdx >= 0) ? (canvasW * 0.5f - anchorCenterOffset) : ((canvasW - totalW) * 0.5f);
        float curX = startX;

        for (size_t i = 0; i < items.size(); ++i) {
            if (i > 0) {
                if (items[i].separatorBefore) {
                    float sepX = curX + (kIconGapDip + kSeparatorSpanDip) * 0.5f;
                    float sepTop = isBottom ? (canvasH - kEdgeMarginDip - baseSz + 8.0f + slideOffset)
                                            : (kEdgeMarginDip + 8.0f - slideOffset);
                    float sepBot = sepTop + baseSz - 16.0f;
                    brush_->SetColor(D2D1::ColorF(0.55f, 0.58f, 0.65f, 0.55f * slideProgress_));
                    dcTarget_->DrawLine(D2D1::Point2F(sepX, sepTop), D2D1::Point2F(sepX, sepBot), brush_, 1.2f);
                    curX += kSeparatorSpanDip;
                }
                curX += kIconGapDip;
            }

            float sz = baseSz * animStates_[i].scale;
            float hop = animStates_[i].bounceOffset;
            float top = isBottom ? (canvasH - kEdgeMarginDip - sz - hop + slideOffset)
                                 : (kEdgeMarginDip + hop - slideOffset);
            D2D1_RECT_F iconRc = D2D1::RectF(curX, top, curX + sz, top + sz);
            animStates_[i].drawRect = iconRc;

            // Invisible 1/255 alpha hit-shield prevents hollow icon cutouts from triggering WM_MOUSELEAVE jitter
            animStates_[i].hitRect = D2D1::RectF(curX - kIconGapDip * 0.5f, top - 2.0f,
                                                 curX + sz + kIconGapDip * 0.5f, top + sz + 2.0f);
            if (slideProgress_ > 0.1f) {
                brush_->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f / 255.0f));
                dcTarget_->FillRectangle(animStates_[i].hitRect, brush_);
            }

            float itemOpacity = (static_cast<int>(i) == draggingIndex_) ? (0.28f * slideProgress_) : slideProgress_;
            ID2D1Bitmap* bmp = GetOrLoadIcon(items[i]);
            if (bmp) {
                dcTarget_->DrawBitmap(bmp, iconRc, itemOpacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            } else {
                brush_->SetColor(D2D1::ColorF(palette_.accent.r, palette_.accent.g, palette_.accent.b, 0.85f * itemOpacity));
                dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(iconRc, sz * 0.22f, sz * 0.22f), brush_);
                if (fontIcon_) {
                    brush_->SetColor(D2D1::ColorF(1, 1, 1, itemOpacity));
                    const wchar_t* g = items[i].isUrl ? L"\uE774" : (items[i].isFolder ? L"\uE8B7" : L"\uE737");
                    dcTarget_->DrawTextW(g, static_cast<UINT32>(wcslen(g)), fontIcon_, iconRc, brush_);
                }
            }

            curX += sz;
        }

        // Insertion indicator & floating ghost during drag-reorder
        if (draggingIndex_ >= 0 && draggingIndex_ < static_cast<int>(items.size())) {
            float insX = startX - kIconGapDip * 0.5f;
            if (dropInsertIndex_ >= static_cast<int>(items.size())) {
                insX = startX + totalW + kIconGapDip * 0.5f;
            } else if (dropInsertIndex_ > 0 && dropInsertIndex_ < static_cast<int>(animStates_.size())) {
                insX = (animStates_[dropInsertIndex_ - 1].drawRect.right + animStates_[dropInsertIndex_].drawRect.left) * 0.5f;
            }
            float barTop = isBottom ? (canvasH - kEdgeMarginDip - baseSz - 2.0f) : (kEdgeMarginDip - 2.0f);
            D2D1_RECT_F insBar = D2D1::RectF(insX - 1.5f, barTop, insX + 1.5f, barTop + baseSz + 4.0f);
            brush_->SetColor(palette_.accent);
            dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(insBar, 1.5f, 1.5f), brush_);

            float ghostSz = baseSz * 1.18f;
            float gx = std::clamp(cursorDipX_ - ghostSz * 0.5f, 4.0f, canvasW - ghostSz - 4.0f);
            float gy = isBottom ? (canvasH - kEdgeMarginDip - ghostSz - 6.0f) : (kEdgeMarginDip + 6.0f);
            D2D1_RECT_F ghostRc = D2D1::RectF(gx, gy, gx + ghostSz, gy + ghostSz);
            ID2D1Bitmap* gbmp = GetOrLoadIcon(items[draggingIndex_]);
            if (gbmp) dcTarget_->DrawBitmap(gbmp, ghostRc, 0.92f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);

            if (dropCreateNewGroup_) {
                float tipY = isBottom ? (ghostRc.top - 7.0f) : (ghostRc.bottom + 7.0f);
                DrawWin11Tooltip(gx + ghostSz * 0.5f, tipY, L"松手独立成组", 0.95f, !isBottom);
            }
        }

        // Win11 Fluent Tooltip
        int tipIdx = (hoveredIndex_ >= 0) ? hoveredIndex_ : lastTooltipIndex_;
        if (tooltipAlpha_ > 0.01f && tipIdx >= 0 && tipIdx < static_cast<int>(items.size())) {
            const auto& rc = animStates_[tipIdx].drawRect;
            float targetX = (rc.left + rc.right) * 0.5f;
            if (tooltipX_ <= 0.1f) tooltipX_ = targetX;
            else tooltipX_ += (targetX - tooltipX_) * 0.36f;

            float anchorY = isBottom ? (rc.top - 7.0f) : (rc.bottom + 7.0f);
            DrawWin11Tooltip(tooltipX_, anchorY, items[tipIdx].name, tooltipAlpha_ * slideProgress_, !isBottom);
        }
    }

    if (dcTarget_->EndDraw() == D2DERR_RECREATE_TARGET) {
        DiscardLayeredSurface();
        return;
    }

    POINT ptDst{ winX_, winY_ };
    SIZE szWnd{ surfaceW_, surfaceH_ };
    POINT ptSrc{ 0, 0 };
    BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(hwnd_, nullptr, &ptDst, &szWnd, memDC_, &ptSrc, 0, &blend, ULW_ALPHA);
}

int DockWindow::HitTestIcon(float xDip, float yDip) const {
    for (int i = 0; i < static_cast<int>(animStates_.size()); ++i) {
        if (PtInRectF(animStates_[i].hitRect, xDip, yDip)) return i;
    }
    return -1;
}

void DockWindow::HandleIconClick(int idx) {
    if (idx < 0 || idx >= static_cast<int>(config_.items.size())) return;
    if (config_.clickDebounce) {
        constexpr ULONGLONG kBurstCooldownMs = 850;
        ULONGLONG now = GetTickCount64();
        if (idx == lastClickItemIndex_ && (now - lastClickTick_) < kBurstCooldownMs) {
            // Part of the same rapid 2x/3x click burst: extend cooldown and ignore duplicate launch
            lastClickTick_ = now;
            return;
        }
        lastClickItemIndex_ = idx;
        lastClickTick_ = now;
    }
    TriggerLaunchAt(idx);
}

void DockWindow::TriggerLaunchAt(int idx) {
    if (idx < 0 || idx >= static_cast<int>(config_.items.size())) return;
    // Playful macOS-style spring hop feedback!
    if (idx < static_cast<int>(animStates_.size())) {
        animStates_[idx].bounceVel = 240.0f;
        StartAnimLoop();
    }
    ShellUtils::LaunchShortcut(config_.items[idx], false);
}

void DockWindow::OpenControlPanel() {
    controlPanel_.Open(
        hInstance_, d2dFactory_, dwriteFactory_, wicFactory_,
        &config_, &activeTheme_,
        [this](bool reloadTheme) {
            if (reloadTheme) ReloadActiveThemePack();
            if (!config_.autoHide) ShowDock();
            Relayout();
        });
}

void DockWindow::AppendSharedDockMenuItems(HMENU menu, std::vector<ThemePack>& outThemes) {
    AppendMenuW(menu, MF_STRING, kCmdControlPanel, L"Mydesk 控制面板...");

    outThemes = YamlStore::LoadAllThemes();
    if (!outThemes.empty()) {
        HMENU themeSub = CreatePopupMenu();
        for (size_t i = 0; i < outThemes.size(); ++i) {
            UINT fl = MF_STRING | (outThemes[i].id == config_.activeTheme ? MF_CHECKED : 0);
            AppendMenuW(themeSub, fl, kCmdThemeBase + static_cast<UINT>(i), outThemes[i].displayName.c_str());
        }
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(themeSub), L"一键切换主题");
    }

    AppendMenuW(menu, MF_STRING, kCmdOpenDataFolder, L"打开配置与图标目录 (YAML)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdAddUrl, L"添加网址快捷方式...");
    AppendMenuW(menu, MF_STRING, kCmdImportDesktop, L"导入桌面图标");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (config_.dockEdge == DockEdge::Top ? MF_CHECKED : 0), kCmdEdgeTop, L"停靠在顶部");
    AppendMenuW(menu, MF_STRING | (config_.dockEdge == DockEdge::Bottom ? MF_CHECKED : 0), kCmdEdgeBottom, L"停靠在底部");
    AppendMenuW(menu, MF_STRING | (config_.autoHide ? MF_CHECKED : 0), kCmdAutoHide, L"贴边自动隐藏");
    AppendMenuW(menu, MF_STRING | (ShellUtils::IsAutoStartEnabled() ? MF_CHECKED : 0), kCmdAutoStart, L"开机自动启动");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdExit, L"退出 Mydesk");
}

bool DockWindow::HandleSharedDockMenuCommand(UINT cmd, const std::vector<ThemePack>& themes) {
    if (cmd >= kCmdThemeBase && cmd < kCmdThemeBase + themes.size()) {
        config_.activeTheme = themes[cmd - kCmdThemeBase].id;
        SaveConfig();
        ReloadActiveThemePack();
        RenderFrame();
        return true;
    }
    switch (cmd) {
        case kCmdControlPanel:
            OpenControlPanel();
            return true;
        case kCmdOpenDataFolder:
            ShellUtils::LaunchViaExplorer(L"explorer.exe", ShellUtils::GetDataDirectory());
            return true;
        case kCmdAddUrl: {
            std::wstring name, url;
            contextMenuOpen_ = true;
            if (ShowUrlDialog(hwnd_, name, url, palette_.isDark) && !url.empty()) {
                config_.items.push_back(ShellUtils::CreateUrlItem(name, url));
                SaveConfig();
                Relayout();
            }
            contextMenuOpen_ = false;
            return true;
        }
        case kCmdImportDesktop: {
            auto imported = ShellUtils::ImportDesktopShortcuts();
            for (auto& it : imported) config_.items.push_back(std::move(it));
            if (!imported.empty()) { SaveConfig(); Relayout(); }
            return true;
        }
        case kCmdEdgeTop:
            config_.dockEdge = DockEdge::Top; SaveConfig(); Relayout(); return true;
        case kCmdEdgeBottom:
            config_.dockEdge = DockEdge::Bottom; SaveConfig(); Relayout(); return true;
        case kCmdAutoHide:
            config_.autoHide = !config_.autoHide;
            if (!config_.autoHide) ShowDock();
            SaveConfig();
            return true;
        case kCmdAutoStart:
            ShellUtils::SetAutoStartEnabled(!ShellUtils::IsAutoStartEnabled());
            return true;
        case kCmdExit:
            DestroyWindow(hwnd_);
            return true;
    }
    return false;
}

void DockWindow::ShowItemContextMenu(int itemIndex, POINT screenPt) {
    auto& items = config_.items;
    if (itemIndex < 0 || itemIndex >= static_cast<int>(items.size())) return;

    bool isRecycleBin = (items[itemIndex].targetPath == L"shell:RecycleBinFolder");

    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kCmdItemOpen, isRecycleBin ? L"打开回收站" : L"打开");
    if (isRecycleBin) {
        AppendMenuW(menu, MF_STRING, kCmdEmptyBin, L"清空回收站");
        AppendMenuW(menu, MF_STRING, kCmdEmptyBinSilent, L"静默快速清空回收站");
    }
    if (!isRecycleBin && !items[itemIndex].isUrl && !items[itemIndex].isFolder) {
        AppendMenuW(menu, MF_STRING, kCmdItemAdmin, L"以管理员身份运行");
    }
    if (!isRecycleBin && !items[itemIndex].isUrl && items[itemIndex].targetPath.rfind(L"shell:", 0) != 0) {
        AppendMenuW(menu, MF_STRING, kCmdItemLocation, L"打开文件所在位置");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdChangeIcon, L"更换此软件图标...");
    AppendMenuW(menu, MF_STRING, kCmdResetIcon, L"恢复系统原版图标");
    AppendMenuW(menu, MF_STRING, kCmdItemRename, L"重命名...");
    if (itemIndex > 0) {
        AppendMenuW(menu, MF_STRING | (items[itemIndex].separatorBefore ? MF_CHECKED : 0),
                    kCmdItemToggleSep, L"在左侧显示分隔线");
    }
    AppendMenuW(menu, MF_STRING, kCmdItemDelete, L"从 Dock 移除");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    std::vector<ThemePack> themes;
    AppendSharedDockMenuItems(menu, themes);

    contextMenuOpen_ = true;
    SetForegroundWindow(hwnd_);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    contextMenuOpen_ = false;

    if (HandleSharedDockMenuCommand(cmd, themes)) return;

    switch (cmd) {
        case kCmdItemOpen:
            TriggerLaunchAt(itemIndex);
            break;
        case kCmdEmptyBin:
        case kCmdEmptyBinSilent: {
            contextMenuOpen_ = true;
            ShellUtils::EmptyRecycleBin(hwnd_, cmd == kCmdEmptyBinSilent);
            contextMenuOpen_ = false;
            auto it = iconCache_.find(items[itemIndex].id);
            if (it != iconCache_.end()) { SafeRelease(it->second); iconCache_.erase(it); }
            RenderFrame();
            break;
        }
        case kCmdItemAdmin:
            ShellUtils::LaunchShortcut(items[itemIndex], true);
            break;
        case kCmdItemLocation:
            ShellUtils::OpenFileLocation(items[itemIndex].targetPath);
            break;
        case kCmdChangeIcon: {
            contextMenuOpen_ = true;
            std::wstring initDir = (fs::path(YamlStore::GetThemesRootDir()) / activeTheme_.id / L"icons").wstring();
            std::wstring iconFile = ShellUtils::BrowseForIconFile(
                hwnd_, L"为「" + items[itemIndex].name + L"」选择新图标（大图自动算法优化为 256x256）", initDir);
            contextMenuOpen_ = false;
            if (!iconFile.empty()) {
                if (YamlStore::AssignProcessedIcon(wicFactory_, config_, activeTheme_, itemIndex, iconFile)) {
                    ClearIconCache();
                    RenderFrame();
                }
            }
            break;
        }
        case kCmdResetIcon: {
            items[itemIndex].customIcon.clear();
            if (!activeTheme_.useNativeIcons) {
                auto mit = activeTheme_.iconMap.find(items[itemIndex].key);
                if (mit != activeTheme_.iconMap.end()) {
                    std::error_code ec;
                    fs::remove(mit->second, ec);
                    activeTheme_.iconMap.erase(mit);
                    YamlStore::SaveTheme(activeTheme_);
                }
            }
            SaveConfig();
            ClearIconCache();
            RenderFrame();
            break;
        }
        case kCmdItemRename: {
            std::wstring name = items[itemIndex].name;
            contextMenuOpen_ = true;
            if (ShowInputDialog(hwnd_, L"重命名", L"请输入显示名称：", name, palette_.isDark) && !name.empty()) {
                items[itemIndex].name = name;
                SaveConfig();
                RenderFrame();
            }
            contextMenuOpen_ = false;
            break;
        }
        case kCmdItemToggleSep:
            items[itemIndex].separatorBefore = !items[itemIndex].separatorBefore;
            SaveConfig();
            Relayout();
            break;
        case kCmdItemDelete: {
            auto id = items[itemIndex].id;
            auto it = iconCache_.find(id);
            if (it != iconCache_.end()) { SafeRelease(it->second); iconCache_.erase(it); }
            items.erase(items.begin() + itemIndex);
            if (!items.empty()) items[0].separatorBefore = false;
            hoveredIndex_ = -1;
            lastTooltipIndex_ = -1;
            SaveConfig();
            Relayout();
            break;
        }
    }
}

void DockWindow::ShowDockMenu(POINT screenPt) {
    HMENU menu = CreatePopupMenu();
    std::vector<ThemePack> themes;
    AppendSharedDockMenuItems(menu, themes);

    contextMenuOpen_ = true;
    SetForegroundWindow(hwnd_);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    contextMenuOpen_ = false;

    HandleSharedDockMenuCommand(cmd, themes);
}

void DockWindow::OnRightClick(float xDip, float yDip) {
    POINT pt{ static_cast<LONG>(xDip * dpiScale_), static_cast<LONG>(yDip * dpiScale_) };
    ClientToScreen(hwnd_, &pt);
    int idx = HitTestIcon(xDip, yDip);
    if (idx >= 0) ShowItemContextMenu(idx, pt);
    else ShowDockMenu(pt);
}

void DockWindow::OnDropFiles(HDROP hDrop) {
    UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
    int added = 0;
    for (UINT i = 0; i < count; ++i) {
        wchar_t path[MAX_PATH * 2] = {};
        if (DragQueryFileW(hDrop, i, path, MAX_PATH * 2) > 0) {
            config_.items.push_back(ShellUtils::CreateItemFromPath(path));
            ++added;
        }
    }
    DragFinish(hDrop);
    if (added > 0) {
        SaveConfig();
        Relayout();
    }
}

void DockWindow::CommitIconDrag() {
    auto& items = config_.items;
    int from = draggingIndex_;
    int to = dropInsertIndex_;
    bool newGroup = dropCreateNewGroup_;

    draggingIndex_ = -1;
    dragCandidateIndex_ = -1;
    dropInsertIndex_ = -1;
    dropCreateNewGroup_ = false;

    int n = static_cast<int>(items.size());
    if (from < 0 || from >= n || to < 0 || to > n) { RenderFrame(); return; }

    bool oldHadSep = items[from].separatorBefore;
    if (oldHadSep && from + 1 < n && !items[from + 1].separatorBefore) {
        items[from + 1].separatorBefore = true;
    }

    ShortcutItem moved = std::move(items[from]);
    items.erase(items.begin() + from);
    if (to > from) --to;
    to = std::clamp(to, 0, static_cast<int>(items.size()));

    moved.separatorBefore = false;
    if (newGroup) {
        if (to == 0 && !items.empty()) items[0].separatorBefore = true;
        else if (to > 0) moved.separatorBefore = true;
    }

    items.insert(items.begin() + to, std::move(moved));
    if (!items.empty()) items[0].separatorBefore = false;

    SaveConfig();
    Relayout();
}

void DockWindow::SaveConfig() {
    YamlStore::SaveConfig(config_);
}

void DockWindow::Relayout() {
    lastClickItemIndex_ = -1;
    ComputeWindowGeometry();
    RenderFrame();
}

void DockWindow::ShowDock() {
    targetSlide_ = 1.0f;
    StartAnimLoop();
}

void DockWindow::HideDock() {
    if (!config_.autoHide || contextMenuOpen_ || controlPanel_.IsOpen()) return;
    targetSlide_ = 0.0f;
    hoveredIndex_ = -1;
    pointerInside_ = false;
    StartAnimLoop();
}

void DockWindow::Toggle() {
    if (targetSlide_ > 0.5f && config_.autoHide) HideDock();
    else { ShowDock(); SetForegroundWindow(hwnd_); }
}

void DockWindow::OnEdgePollTick() {
    if (!config_.autoHide || contextMenuOpen_ || draggingIndex_ >= 0 || controlPanel_.IsOpen()) return;
    POINT pt{};
    if (!GetCursorPos(&pt)) return;

    if (targetSlide_ > 0.5f) {
        if (!pointerInside_) {
            if (mouseLeaveTick_ == 0) mouseLeaveTick_ = GetTickCount64();
            else if (GetTickCount64() - mouseLeaveTick_ >= 450) {
                mouseLeaveTick_ = 0;
                HideDock();
            }
        } else {
            mouseLeaveTick_ = 0;
        }
        return;
    }

    int trigLeft = std::min<int>(winX_, monitorRect_.left + (monitorRect_.right - monitorRect_.left) / 6);
    int trigRight = std::max<int>(winX_ + winW_, monitorRect_.right - (monitorRect_.right - monitorRect_.left) / 6);
    int tol = 3;
    bool triggered = false;
    if (config_.dockEdge == DockEdge::Bottom) {
        triggered = (pt.y >= monitorRect_.bottom - tol - 1 && pt.x >= trigLeft && pt.x <= trigRight);
    } else {
        triggered = (pt.y <= monitorRect_.top + tol && pt.x >= trigLeft && pt.x <= trigRight);
    }
    if (triggered) ShowDock();
}

void DockWindow::AddTrayIcon() {
    if (trayAdded_ || !hwnd_) return;
    int trayPx = GetSystemMetricsForDpi(SM_CXSMICON, dpi_);
    if (trayPx < 16) trayPx = 16;
    trayIcon_ = BrandIcon::CreateVectorHIcon(d2dFactory_, trayPx, BrandIcon::IsTaskbarDark());

    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = hwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = kMsgTrayIcon;
    nid_.hIcon = trayIcon_ ? trayIcon_ : LoadIconW(hInstance_, MAKEINTRESOURCEW(101));
    wcscpy_s(nid_.szTip, L"Mydesk Win11 (双击控制台 / 右键菜单)");
    Shell_NotifyIconW(NIM_ADD, &nid_);
    trayAdded_ = true;
}

void DockWindow::UpdateTrayIcon() {
    if (!trayAdded_ || !hwnd_ || !d2dFactory_) return;
    int trayPx = GetSystemMetricsForDpi(SM_CXSMICON, dpi_);
    if (trayPx < 16) trayPx = 16;
    HICON newIcon = BrandIcon::CreateVectorHIcon(d2dFactory_, trayPx, BrandIcon::IsTaskbarDark());
    if (!newIcon) return;

    nid_.uFlags = NIF_ICON;
    nid_.hIcon = newIcon;
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
    if (trayIcon_) DestroyIcon(trayIcon_);
    trayIcon_ = newIcon;
}

void DockWindow::RemoveTrayIcon() {
    if (trayAdded_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        trayAdded_ = false;
    }
    if (trayIcon_) {
        DestroyIcon(trayIcon_);
        trayIcon_ = nullptr;
    }
}

LRESULT CALLBACK DockWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    DockWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<DockWindow*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<DockWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT DockWindow::WndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_DPICHANGED: {
            dpi_ = HIWORD(wParam);
            dpiScale_ = static_cast<float>(dpi_) / 96.0f;
            DiscardLayeredSurface();
            ComputeWindowGeometry();
            RenderFrame();
            return 0;
        }
        case WM_SETTINGCHANGE:
        case WM_DWMCOLORIZATIONCOLORCHANGED:
            RefreshTheme();
            return 0;
        case WM_TIMER:
            if (wParam == kTimerAnim) UpdateAnimation();
            else if (wParam == kTimerEdgePoll) OnEdgePollTick();
            return 0;
        case WM_HOTKEY:
            if (wParam == kHotkeyToggleId) Toggle();
            return 0;
        case WM_MOUSEMOVE: {
            if (!pointerInside_) {
                pointerInside_ = true;
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
                TrackMouseEvent(&tme);
                if (config_.autoHide && targetSlide_ < 0.5f) ShowDock();
            }
            cursorDipX_ = static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_;
            cursorDipY_ = static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_;

            if (dragCandidateIndex_ >= 0 && (wParam & MK_LBUTTON)) {
                if (draggingIndex_ < 0 && std::fabs(cursorDipX_ - dragStartDipX_) > 8.0f) {
                    draggingIndex_ = dragCandidateIndex_;
                    pressedIndex_ = -1;
                    hoveredIndex_ = -1;
                }
                if (draggingIndex_ >= 0) {
                    int n = static_cast<int>(config_.items.size());
                    int ins = n;
                    for (int i = 0; i < n; ++i) {
                        float cx = (animStates_[i].drawRect.left + animStates_[i].drawRect.right) * 0.5f;
                        if (cursorDipX_ < cx) { ins = i; break; }
                    }
                    dropInsertIndex_ = ins;
                    dropCreateNewGroup_ = false;
                    if (n > 1) {
                        if (cursorDipX_ < animStates_.front().drawRect.left - 22.0f) {
                            dropInsertIndex_ = 0; dropCreateNewGroup_ = true;
                        } else if (cursorDipX_ > animStates_.back().drawRect.right + 22.0f) {
                            dropInsertIndex_ = n; dropCreateNewGroup_ = true;
                        }
                    }
                    RenderFrame();
                    return 0;
                }
            }

            hoveredIndex_ = HitTestIcon(cursorDipX_, cursorDipY_);
            StartAnimLoop();
            return 0;
        }
        case WM_MOUSELEAVE:
            if (draggingIndex_ >= 0) return 0;
            pointerInside_ = false;
            hoveredIndex_ = -1;
            pressedIndex_ = -1;
            StartAnimLoop();
            return 0;
        case WM_LBUTTONDOWN: {
            float x = static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_;
            float y = static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_;
            pressedIndex_ = HitTestIcon(x, y);
            dragCandidateIndex_ = pressedIndex_;
            dragStartDipX_ = x;
            dragStartDipY_ = y;
            SetCapture(hwnd_);
            StartAnimLoop();
            return 0;
        }
        case WM_LBUTTONUP: {
            ReleaseCapture();
            float x = static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_;
            float y = static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_;
            if (draggingIndex_ >= 0) {
                CommitIconDrag();
                hoveredIndex_ = HitTestIcon(x, y);
                StartAnimLoop();
                return 0;
            }
            int released = HitTestIcon(x, y);
            bool clicked = (released >= 0 && released == pressedIndex_);
            pressedIndex_ = -1;
            dragCandidateIndex_ = -1;
            StartAnimLoop();
            if (clicked) {
                HandleIconClick(released);
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            float x = static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale_;
            float y = static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale_;
            OnRightClick(x, y);
            return 0;
        }
        case WM_DROPFILES:
            OnDropFiles(reinterpret_cast<HDROP>(wParam));
            return 0;
        case kMsgTrayIcon:
            if (lParam == WM_LBUTTONUP) {
                ShowDock();
            } else if (lParam == WM_LBUTTONDBLCLK) {
                OpenControlPanel();
            } else if (lParam == WM_RBUTTONUP) {
                POINT pt{};
                GetCursorPos(&pt);
                ShowDockMenu(pt);
            }
            return 0;
        case WM_DESTROY:
            controlPanel_.CloseAndFreeMemory();
            UnregisterHotKey(hwnd_, kHotkeyToggleId);
            KillTimer(hwnd_, kTimerAnim);
            KillTimer(hwnd_, kTimerEdgePoll);
            RemoveTrayIcon();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace mydesk
