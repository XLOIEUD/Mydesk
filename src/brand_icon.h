#pragma once

#include <windows.h>
#include <d2d1.h>
#include <wincodec.h>
#include <string>

namespace mydesk {

class BrandIcon {
public:
    // Checks Windows taskbar theme (SystemUsesLightTheme): true = dark taskbar (use light ink!)
    static bool IsTaskbarDark();

    // Renders our exact G2-squircle minimalist Mydesk vector icon into a crisp 32-bit alpha HICON
    // at any physical pixel size (e.g. 16, 20, 24, 32, 48, 256).
    static HICON CreateVectorHIcon(ID2D1Factory* d2dFactory, int sizePx, bool lightInk);

    // Generates a multi-resolution Windows 11 PNG-in-ICO file (16, 24, 32, 48, 64, 256px)
    static bool WriteMultiSizeIco(ID2D1Factory* d2dFactory, IWICImagingFactory* wic, const std::wstring& icoPath);
};

} // namespace mydesk
