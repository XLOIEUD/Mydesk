#include "brand_icon.h"

#include <cstdint>
#include <vector>
#include <fstream>
#include <cstring>
#include <algorithm>

namespace mydesk {

namespace {

template <typename T>
void SafeRelease(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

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

bool RenderToBgraBuffer(ID2D1Factory* factory, int sizePx, bool lightInk,
                        std::vector<uint8_t>& outStraightBgra, HBITMAP* outDib = nullptr) {
    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);
    ReleaseDC(nullptr, screenDC);
    if (!memDC) return false;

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
        return false;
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

    if (ok) {
        size_t bytes = static_cast<size_t>(sizePx) * sizePx * 4;
        outStraightBgra.resize(bytes);
        const uint8_t* src = static_cast<const uint8_t*>(bits);
        // Un-premultiply for standard straight-alpha PNG/ICO encoding
        for (size_t i = 0; i < bytes; i += 4) {
            uint8_t a = src[i + 3];
            outStraightBgra[i + 3] = a;
            if (a == 0) {
                outStraightBgra[i + 0] = outStraightBgra[i + 1] = outStraightBgra[i + 2] = 0;
            } else if (a == 255) {
                outStraightBgra[i + 0] = src[i + 0];
                outStraightBgra[i + 1] = src[i + 1];
                outStraightBgra[i + 2] = src[i + 2];
            } else {
                outStraightBgra[i + 0] = static_cast<uint8_t>(std::min(255, (src[i + 0] * 255 + a / 2) / a));
                outStraightBgra[i + 1] = static_cast<uint8_t>(std::min(255, (src[i + 1] * 255 + a / 2) / a));
                outStraightBgra[i + 2] = static_cast<uint8_t>(std::min(255, (src[i + 2] * 255 + a / 2) / a));
            }
        }
    }

    SelectObject(memDC, oldBmp);
    DeleteDC(memDC);

    if (ok && outDib) {
        *outDib = hBmp;
    } else {
        DeleteObject(hBmp);
    }
    return ok;
}

bool EncodeBgraToPngBytes(IWICImagingFactory* wic, int sizePx,
                          std::vector<uint8_t>& straightBgra,
                          std::vector<uint8_t>& outPng) {
    IStream* memStream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &memStream)) || !memStream) return false;

    IWICBitmapEncoder* enc = nullptr;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) || !enc) {
        memStream->Release();
        return false;
    }

    bool ok = false;
    if (SUCCEEDED(enc->Initialize(memStream, WICBitmapEncoderNoCache))) {
        IWICBitmapFrameEncode* frame = nullptr;
        IPropertyBag2* props = nullptr;
        if (SUCCEEDED(enc->CreateNewFrame(&frame, &props)) && frame) {
            if (SUCCEEDED(frame->Initialize(props))) {
                frame->SetSize(static_cast<UINT>(sizePx), static_cast<UINT>(sizePx));
                WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
                frame->SetPixelFormat(&fmt);
                if (SUCCEEDED(frame->WritePixels(static_cast<UINT>(sizePx), static_cast<UINT>(sizePx * 4),
                                                 static_cast<UINT>(straightBgra.size()), straightBgra.data())) &&
                    SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit())) {
                    ok = true;
                }
            }
            SafeRelease(props);
            SafeRelease(frame);
        }
    }
    SafeRelease(enc);

    if (ok) {
        HGLOBAL hMem = nullptr;
        if (SUCCEEDED(GetHGlobalFromStream(memStream, &hMem)) && hMem) {
            SIZE_T sz = GlobalSize(hMem);
            void* ptr = GlobalLock(hMem);
            if (ptr && sz > 0) {
                outPng.resize(sz);
                std::memcpy(outPng.data(), ptr, sz);
                GlobalUnlock(hMem);
            } else {
                ok = false;
            }
        }
    }
    memStream->Release();
    return ok;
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

    std::vector<uint8_t> dummy;
    HBITMAP hColor = nullptr;
    if (!RenderToBgraBuffer(d2dFactory, sizePx, lightInk, dummy, &hColor) || !hColor) {
        return nullptr;
    }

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

bool BrandIcon::WriteMultiSizeIco(ID2D1Factory* d2dFactory, IWICImagingFactory* wic, const std::wstring& icoPath) {
    if (!d2dFactory || !wic) return false;

    const int sizes[] = { 16, 24, 32, 48, 64, 256 };
    constexpr uint16_t count = static_cast<uint16_t>(sizeof(sizes) / sizeof(sizes[0]));
    std::vector<std::vector<uint8_t>> pngFrames(count);

    for (uint16_t i = 0; i < count; ++i) {
        std::vector<uint8_t> bgra;
        if (!RenderToBgraBuffer(d2dFactory, sizes[i], false, bgra)) return false;
        if (!EncodeBgraToPngBytes(wic, sizes[i], bgra, pngFrames[i])) return false;
    }

    std::ofstream ofs(icoPath.c_str(), std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;

    // ICONDIR header (6 bytes)
    uint16_t hdr[3] = { 0, 1, count };
    ofs.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));

    uint32_t offset = 6 + count * 16;
    for (uint16_t i = 0; i < count; ++i) {
        uint8_t entry[16]{};
        entry[0] = (sizes[i] >= 256) ? 0 : static_cast<uint8_t>(sizes[i]);
        entry[1] = (sizes[i] >= 256) ? 0 : static_cast<uint8_t>(sizes[i]);
        entry[2] = 0;
        entry[3] = 0;
        uint16_t planes = 1;
        uint16_t bpp = 32;
        uint32_t imgSize = static_cast<uint32_t>(pngFrames[i].size());
        std::memcpy(entry + 4, &planes, 2);
        std::memcpy(entry + 6, &bpp, 2);
        std::memcpy(entry + 8, &imgSize, 4);
        std::memcpy(entry + 12, &offset, 4);
        ofs.write(reinterpret_cast<const char*>(entry), 16);
        offset += imgSize;
    }

    for (uint16_t i = 0; i < count; ++i) {
        ofs.write(reinterpret_cast<const char*>(pngFrames[i].data()), pngFrames[i].size());
    }
    return ofs.good();
}

} // namespace mydesk
