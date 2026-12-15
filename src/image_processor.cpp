#include "image_processor.h"

#include <filesystem>
#include <vector>
#include <algorithm>
#include <cmath>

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

// Signed distance to a rounded box centered at origin with half-size `halfExt` and corner radius `r`
inline float SdRoundedBox(float px, float py, float halfExt, float r) {
    float qx = std::fabs(px) - (halfExt - r);
    float qy = std::fabs(py) - (halfExt - r);
    float outX = std::max(qx, 0.0f);
    float outY = std::max(qy, 0.0f);
    float outside = std::sqrt(outX * outX + outY * outY);
    float inside = std::min(std::max(qx, qy), 0.0f);
    return outside + inside - r;
}

} // namespace

bool ImageProcessor::ProcessToDisplayIconPng(IWICImagingFactory* wic,
                                             const std::wstring& srcImagePath,
                                             const std::wstring& dstPngPath,
                                             UINT targetSize,
                                             bool autoRoundOpaqueSquare) {
    if (!wic || srcImagePath.empty() || dstPngPath.empty() || targetSize < 16) {
        return false;
    }

    std::error_code ec;
    if (!fs::exists(srcImagePath, ec)) return false;
    fs::create_directories(fs::path(dstPngPath).parent_path(), ec);

    // 1. Decode highest-resolution frame into straight 32bpp BGRA
    IWICBitmapDecoder* decoder = nullptr;
    if (FAILED(wic->CreateDecoderFromFilename(
            srcImagePath.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnLoad, &decoder)) || !decoder) {
        return false;
    }

    UINT frameCount = 0;
    decoder->GetFrameCount(&frameCount);
    if (frameCount == 0) {
        SafeRelease(decoder);
        return false;
    }

    UINT bestIdx = 0;
    uint64_t bestArea = 0;
    for (UINT i = 0; i < frameCount; ++i) {
        IWICBitmapFrameDecode* f = nullptr;
        if (SUCCEEDED(decoder->GetFrame(i, &f)) && f) {
            UINT w = 0, h = 0;
            if (SUCCEEDED(f->GetSize(&w, &h)) && static_cast<uint64_t>(w) * h > bestArea) {
                bestArea = static_cast<uint64_t>(w) * h;
                bestIdx = i;
            }
            f->Release();
        }
    }

    IWICBitmapFrameDecode* frame = nullptr;
    if (FAILED(decoder->GetFrame(bestIdx, &frame)) || !frame) {
        SafeRelease(decoder);
        return false;
    }

    IWICFormatConverter* convIn = nullptr;
    if (FAILED(wic->CreateFormatConverter(&convIn)) || !convIn) {
        SafeRelease(frame);
        SafeRelease(decoder);
        return false;
    }

    if (FAILED(convIn->Initialize(frame, GUID_WICPixelFormat32bppBGRA,
                                  WICBitmapDitherTypeNone, nullptr, 0.0,
                                  WICBitmapPaletteTypeCustom))) {
        SafeRelease(convIn);
        SafeRelease(frame);
        SafeRelease(decoder);
        return false;
    }

    UINT srcW = 0, srcH = 0;
    convIn->GetSize(&srcW, &srcH);
    if (srcW == 0 || srcH == 0) {
        SafeRelease(convIn);
        SafeRelease(frame);
        SafeRelease(decoder);
        return false;
    }

    // 2. Determine optimal square crop region
    // Read source pixels to inspect alpha bounding box vs full-bleed image
    std::vector<uint8_t> srcPixels(static_cast<size_t>(srcW) * srcH * 4);
    if (FAILED(convIn->CopyPixels(nullptr, srcW * 4, static_cast<UINT>(srcPixels.size()), srcPixels.data()))) {
        SafeRelease(convIn);
        SafeRelease(frame);
        SafeRelease(decoder);
        return false;
    }
    SafeRelease(convIn);
    SafeRelease(frame);
    SafeRelease(decoder);

    UINT minX = srcW, minY = srcH, maxX = 0, maxY = 0;
    for (UINT y = 0; y < srcH; ++y) {
        const uint8_t* row = srcPixels.data() + static_cast<size_t>(y) * srcW * 4;
        for (UINT x = 0; x < srcW; ++x) {
            if (row[x * 4 + 3] > 12) { // non-transparent pixel
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            }
        }
    }

    WICRect cropRc{};
    if (minX <= maxX && minY <= maxY) {
        UINT bw = maxX - minX + 1;
        UINT bh = maxY - minY + 1;
        // If transparent margins eat >14% of the image, tighten around non-transparent content;
        // otherwise perform clean center-square crop on full frame.
        if (bw < srcW * 86 / 100 || bh < srcH * 86 / 100) {
            UINT side = std::max(bw, bh);
            // Add tiny 3% breathing padding if space permits
            UINT pad = side * 3 / 100;
            side = std::min({ side + pad * 2, srcW, srcH });
            int cx = static_cast<int>(minX + bw / 2);
            int cy = static_cast<int>(minY + bh / 2);
            int left = std::clamp(cx - static_cast<int>(side / 2), 0, static_cast<int>(srcW - side));
            int top  = std::clamp(cy - static_cast<int>(side / 2), 0, static_cast<int>(srcH - side));
            cropRc = { left, top, static_cast<INT>(side), static_cast<INT>(side) };
        } else {
            UINT side = std::min(srcW, srcH);
            cropRc = {
                static_cast<INT>((srcW - side) / 2),
                static_cast<INT>((srcH - side) / 2),
                static_cast<INT>(side),
                static_cast<INT>(side)
            };
        }
    } else {
        UINT side = std::min(srcW, srcH);
        cropRc = { 0, 0, static_cast<INT>(side), static_cast<INT>(side) };
    }

    // Wrap source buffer in an IWICBitmap so WIC Clipper + Fant Scaler operate natively
    IWICBitmap* memBmp = nullptr;
    if (FAILED(wic->CreateBitmapFromMemory(
            srcW, srcH, GUID_WICPixelFormat32bppBGRA,
            srcW * 4, static_cast<UINT>(srcPixels.size()),
            srcPixels.data(), &memBmp)) || !memBmp) {
        return false;
    }

    IWICBitmapClipper* clipper = nullptr;
    if (FAILED(wic->CreateBitmapClipper(&clipper)) || !clipper ||
        FAILED(clipper->Initialize(memBmp, &cropRc))) {
        SafeRelease(clipper);
        SafeRelease(memBmp);
        return false;
    }

    // 3. Fant area-integrating downsampling (or HighQualityCubic if upscaling)
    IWICBitmapScaler* scaler = nullptr;
    WICBitmapInterpolationMode interp =
        (static_cast<UINT>(cropRc.Width) >= targetSize)
            ? WICBitmapInterpolationModeFant
            : WICBitmapInterpolationModeCubic;

    if (FAILED(wic->CreateBitmapScaler(&scaler)) || !scaler ||
        FAILED(scaler->Initialize(clipper, targetSize, targetSize, interp))) {
        SafeRelease(scaler);
        SafeRelease(clipper);
        SafeRelease(memBmp);
        return false;
    }

    std::vector<uint8_t> dstPixels(static_cast<size_t>(targetSize) * targetSize * 4, 0);
    HRESULT hr = scaler->CopyPixels(nullptr, targetSize * 4,
                                    static_cast<UINT>(dstPixels.size()), dstPixels.data());
    SafeRelease(scaler);
    SafeRelease(clipper);
    SafeRelease(memBmp);
    if (FAILED(hr)) return false;

    // releases large source buffer immediately
    srcPixels.clear();
    srcPixels.shrink_to_fit();

    // 4. Subtle detail-preserving Unsharp Mask (amount = 0.16) when downsampled from large artwork
    if (static_cast<UINT>(cropRc.Width) >= targetSize * 2) {
        std::vector<uint8_t> orig = dstPixels;
        const float amount = 0.16f;
        int sz = static_cast<int>(targetSize);
        for (int y = 1; y < sz - 1; ++y) {
            for (int x = 1; x < sz - 1; ++x) {
                size_t idx = (static_cast<size_t>(y) * sz + x) * 4;
                if (orig[idx + 3] < 16) continue;
                for (int c = 0; c < 3; ++c) {
                    int center = orig[idx + c];
                    int blur = (
                        orig[((y - 1) * sz + x) * 4 + c] +
                        orig[((y + 1) * sz + x) * 4 + c] +
                        orig[(y * sz + (x - 1)) * 4 + c] +
                        orig[(y * sz + (x + 1)) * 4 + c] +
                        center * 4) / 8;
                    int sharp = static_cast<int>(std::round(center + (center - blur) * amount));
                    dstPixels[idx + c] = static_cast<uint8_t>(std::clamp(sharp, 0, 255));
                }
            }
        }
    }

    // 5. Auto-detect opaque full-bleed square & apply smooth SDF rounded-icon mask
    if (autoRoundOpaqueSquare) {
        int sz = static_cast<int>(targetSize);
        auto cornerOpaque = [&](int cx, int cy) {
            int sum = 0;
            for (int dy = 0; dy < 4; ++dy) {
                for (int dx = 0; dx < 4; ++dx) {
                    sum += dstPixels[(static_cast<size_t>(cy + dy) * sz + (cx + dx)) * 4 + 3];
                }
            }
            return (sum / 16) >= 242;
        };

        bool isFullOpaqueSquare =
            cornerOpaque(0, 0) &&
            cornerOpaque(sz - 4, 0) &&
            cornerOpaque(0, sz - 4) &&
            cornerOpaque(sz - 4, sz - 4);

        if (isFullOpaqueSquare) {
            float half = targetSize * 0.5f;
            float inset = 2.0f; // tiny 2px transparent safety margin prevents edge-bleed during linear zoom
            float boxHalf = half - inset;
            float radius = boxHalf * 0.44f; // ~22% corner radius (macOS / Win11 icon proportion)

            for (int y = 0; y < sz; ++y) {
                float py = (y + 0.5f) - half;
                for (int x = 0; x < sz; ++x) {
                    float px = (x + 0.5f) - half;
                    float sd = SdRoundedBox(px, py, boxHalf, radius);
                    float mask = std::clamp(0.5f - sd, 0.0f, 1.0f);
                    if (mask < 1.0f) {
                        size_t idx = (static_cast<size_t>(y) * sz + x) * 4;
                        dstPixels[idx + 3] = static_cast<uint8_t>(std::round(dstPixels[idx + 3] * mask));
                    }
                }
            }
        }
    }

    // 6. Encode 256x256 BGRA PNG via WIC
    IWICStream* stream = nullptr;
    if (FAILED(wic->CreateStream(&stream)) || !stream) return false;
    if (FAILED(stream->InitializeFromFilename(dstPngPath.c_str(), GENERIC_WRITE))) {
        SafeRelease(stream);
        return false;
    }

    IWICBitmapEncoder* encoder = nullptr;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) || !encoder) {
        SafeRelease(stream);
        return false;
    }
    if (FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache))) {
        SafeRelease(encoder);
        SafeRelease(stream);
        return false;
    }

    IWICBitmapFrameEncode* frameOut = nullptr;
    IPropertyBag2* props = nullptr;
    if (FAILED(encoder->CreateNewFrame(&frameOut, &props)) || !frameOut) {
        SafeRelease(props);
        SafeRelease(encoder);
        SafeRelease(stream);
        return false;
    }
    if (FAILED(frameOut->Initialize(props))) {
        SafeRelease(props);
        SafeRelease(frameOut);
        SafeRelease(encoder);
        SafeRelease(stream);
        return false;
    }
    SafeRelease(props);

    frameOut->SetSize(targetSize, targetSize);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    frameOut->SetPixelFormat(&fmt);

    hr = frameOut->WritePixels(targetSize, targetSize * 4,
                               static_cast<UINT>(dstPixels.size()), dstPixels.data());
    if (SUCCEEDED(hr)) hr = frameOut->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();

    SafeRelease(frameOut);
    SafeRelease(encoder);
    SafeRelease(stream);
    return SUCCEEDED(hr);
}

} // namespace mydesk
