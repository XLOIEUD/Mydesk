#pragma once

#include <windows.h>
#include <wincodec.h>
#include <string>

namespace mydesk {

class ImageProcessor {
public:
    // Processes any arbitrary-size image (.png/.jpg/.webp/.bmp/.ico) into an optimized,
    // anti-aliased 256x256 display icon PNG:
    //   1. Picks highest-res frame (for multi-frame .ico)
    //   2. Content-aware center-square crop (trims excess transparent margins or crops 1:1 center)
    //   3. High-quality Fant area-integrating supersampled downscale to targetSize (default 256x256)
    //   4. Subtle 3x3 unsharp mask on RGB to keep fine anime line-art crisp at 46-72px
    //   5. Auto-detects opaque square corners and applies a smooth SDF rounded-squircle alpha mask
    //   6. Saves compact 32-bit BGRA PNG to dstPngPath
    static bool ProcessToDisplayIconPng(IWICImagingFactory* wic,
                                        const std::wstring& srcImagePath,
                                        const std::wstring& dstPngPath,
                                        UINT targetSize = 256,
                                        bool autoRoundOpaqueSquare = true);
};

} // namespace mydesk
