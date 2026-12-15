#include "brand_icon.h"

namespace mydesk {

namespace {

void DrawMydeskVectorGlyph(ID2D1Factory* factory, ID2D1RenderTarget* rt, float sizePx, bool lightInk) {
    float s = sizePx / 256.0f;
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));

    // Apply exact SVG transform: translate(128,128) * skewX(-10deg) * translate(-128,-128) * scale(s,s)
    // In Direct2D row-vector math, skewX(-10deg) adds tan(-10deg)*y to x => _21 = tan(-10deg)
    constexpr float kTanNeg10 = -0.17632698f;
    D2D1_MATRIX_3X2_F skewMat = D2D1::Matrix3x2F(
        1.0f, 0.0f,
        kTanNeg10, 1.0f,
        0.0f, 0.0f);
    D2D1_MATRIX_3X2_F baseTf =
        D2D1::Matrix3x2F::Translation(-128.0f, -128.0f) *
        skewMat *
        D2D1::Matrix3x2F::Translation(128.0f, 128.0f) *
        D2D1::Matrix3x2F::Scale(s, s);

    // Colors: Light taskbar (deep charcoal hero + mid gray + soft light gradient)
    //         Dark taskbar  (crisp off-white hero + cool silver + slate gradient)
    D2D1_COLOR_F backTop = lightInk
        ? D2D1::ColorF(75.0f / 255.0f, 80.0f / 255.0f, 92.0f / 255.0f, 1.0f)
        : D2D1::ColorF(236.0f / 255.0f, 238.0f / 255.0f, 242.0f / 255.0f, 1.0f);
    D2D1_COLOR_F backBot = lightInk
        ? D2D1::ColorF(53.0f / 255.0f, 57.0f / 255.0f, 66.0f / 255.0f, 1.0f)
        : D2D1::ColorF(212.0f / 255.0f, 215.0f / 255.0f, 222.0f / 255.0f, 1.0f);
    D2D1_COLOR_F midCol = lightInk
        ? D2D1::ColorF(155.0f / 255.0f, 161.0f / 255.0f, 174.0f / 255.0f, 1.0f)
        : D2D1::ColorF(115.0f / 255.0f, 117.0f / 255.0f, 121.0f / 255.0f, 1.0f);
    D2D1_COLOR_F heroCol = lightInk
        ? D2D1::ColorF(243.0f / 255.0f, 244.0f / 255.0f, 246.0f / 255.0f, 1.0f)
        : D2D1::ColorF(30.0f / 255.0f, 32.0f / 255.0f, 34.0f / 255.0f, 1.0f);

    // 1. Layer 1: Background subtle gradient depth card (x=64..192, y=44..212, rx=28)
    rt->SetTransform(baseTf);
    D2D1_GRADIENT_STOP stops[2] = {
        { 0.0f, backTop },
        { 1.0f, backBot }
    };
    ID2D1GradientStopCollection* stopCol = nullptr;
    ID2D1LinearGradientBrush* gradBrush = nullptr;
    if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, &stopCol)) && stopCol) {
        rt->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties({ 128.0f, 44.0f }, { 128.0f, 212.0f }),
            stopCol, &gradBrush);
        stopCol->Release();
    }
    if (gradBrush) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(64.0f, 44.0f, 192.0f, 212.0f), 28.0f, 28.0f), gradBrush);
        gradBrush->Release();
    }

    ID2D1SolidColorBrush* solidBrush = nullptr;
    rt->CreateSolidColorBrush(midCol, &solidBrush);
    if (!solidBrush) return;

    // 2. Layer 2: Bottom-right medium gray card (exact 180-deg symmetry of TL card)
    ID2D1PathGeometry* geoBR = nullptr;
    if (SUCCEEDED(factory->CreatePathGeometry(&geoBR)) && geoBR) {
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(geoBR->Open(&sink)) && sink) {
            sink->BeginFigure({ -43.0f, -59.0f }, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine({ 37.0f, -59.0f });
            sink->AddBezier(D2D1::BezierSegment({ 53.0f, -59.0f }, { 63.0f, -49.0f }, { 63.0f, -33.0f }));
            sink->AddLine({ 63.0f, 17.0f });
            sink->AddBezier(D2D1::BezierSegment({ 63.0f, 42.0f }, { 46.0f, 59.0f }, { 21.0f, 59.0f }));
            sink->AddLine({ -37.0f, 59.0f });
            sink->AddBezier(D2D1::BezierSegment({ -53.0f, 59.0f }, { -63.0f, 49.0f }, { -63.0f, 33.0f }));
            sink->AddLine({ -63.0f, -39.0f });
            sink->AddBezier(D2D1::BezierSegment({ -63.0f, -51.0f }, { -55.0f, -59.0f }, { -43.0f, -59.0f }));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            sink->Release();
        }
        rt->SetTransform(D2D1::Matrix3x2F::Translation(160.0f, 174.0f) * baseTf);
        solidBrush->SetColor(midCol);
        rt->FillGeometry(geoBR, solidBrush);
        geoBR->Release();
    }

    // 3. Layer 3: Top-left deep charcoal hero card
    ID2D1PathGeometry* geoTL = nullptr;
    if (SUCCEEDED(factory->CreatePathGeometry(&geoTL)) && geoTL) {
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(geoTL->Open(&sink)) && sink) {
            sink->BeginFigure({ -21.0f, -59.0f }, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine({ 37.0f, -59.0f });
            sink->AddBezier(D2D1::BezierSegment({ 53.0f, -59.0f }, { 63.0f, -49.0f }, { 63.0f, -33.0f }));
            sink->AddLine({ 63.0f, 39.0f });
            sink->AddBezier(D2D1::BezierSegment({ 63.0f, 51.0f }, { 55.0f, 59.0f }, { 43.0f, 59.0f }));
            sink->AddLine({ -37.0f, 59.0f });
            sink->AddBezier(D2D1::BezierSegment({ -53.0f, 59.0f }, { -63.0f, 49.0f }, { -63.0f, 33.0f }));
            sink->AddLine({ -63.0f, -17.0f });
            sink->AddBezier(D2D1::BezierSegment({ -63.0f, -42.0f }, { -46.0f, -59.0f }, { -21.0f, -59.0f }));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            sink->Release();
        }
        rt->SetTransform(D2D1::Matrix3x2F::Translation(96.0f, 82.0f) * baseTf);
        solidBrush->SetColor(heroCol);
        rt->FillGeometry(geoTL, solidBrush);
        geoTL->Release();
    }

    solidBrush->Release();
}

HBITMAP RenderToDibBitmap(ID2D1Factory* factory, int sizePx, bool lightInk) {
    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);
    ReleaseDC(nullptr, screenDC);
    if (!memDC) return nullptr;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = sizePx;
    bmi.bmiHeader.biHeight = -sizePx; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hBmp || !bits) {
        if (hBmp) DeleteObject(hBmp);
        DeleteDC(memDC);
        return nullptr;
    }
    HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDC, hBmp));

    D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);

    ID2D1DCRenderTarget* rt = nullptr;
    bool ok = false;
    if (SUCCEEDED(factory->CreateDCRenderTarget(&rtp, &rt)) && rt) {
        RECT rc{ 0, 0, sizePx, sizePx };
        if (SUCCEEDED(rt->BindDC(memDC, &rc))) {
            rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            rt->BeginDraw();
            DrawMydeskVectorGlyph(factory, rt, static_cast<float>(sizePx), lightInk);
            ok = SUCCEEDED(rt->EndDraw());
        }
        rt->Release();
    }

    SelectObject(memDC, oldBmp);
    DeleteDC(memDC);

    if (!ok) {
        DeleteObject(hBmp);
        return nullptr;
    }
    return hBmp;
}

} // namespace

bool BrandIcon::IsTaskbarDark() {
    DWORD val = 0;
    DWORD sz = sizeof(val);
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        if (RegQueryValueExW(hKey, L"SystemUsesLightTheme", nullptr, nullptr,
                             reinterpret_cast<LPBYTE>(&val), &sz) == ERROR_SUCCESS) {
            RegCloseKey(hKey);
            return val == 0;
        }
        RegCloseKey(hKey);
    }
    return false;
}

HICON BrandIcon::CreateVectorHIcon(ID2D1Factory* d2dFactory, int sizePx, bool lightInk) {
    if (!d2dFactory || sizePx < 16) return nullptr;

    HBITMAP hColor = RenderToDibBitmap(d2dFactory, sizePx, lightInk);
    if (!hColor) return nullptr;

    HBITMAP hMask = CreateBitmap(sizePx, sizePx, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HICON hIcon = CreateIconIndirect(&ii);

    DeleteObject(hColor);
    if (hMask) DeleteObject(hMask);
    return hIcon;
}

} // namespace mydesk
