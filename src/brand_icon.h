#pragma once

#include <windows.h>
#include <d2d1.h>

namespace mydesk {

class BrandIcon {
public:
    // Checks Windows taskbar theme (SystemUsesLightTheme): true = dark taskbar (use light ink!)
    static bool IsTaskbarDark();

    // Renders our exact G2-squircle minimalist Mydesk vector icon into a crisp 32-bit alpha HICON
    // at any physical pixel size (e.g. 16, 20, 24, 32, 48, 256).
    static HICON CreateVectorHIcon(ID2D1Factory* d2dFactory, int sizePx, bool lightInk);
};

} // namespace mydesk
