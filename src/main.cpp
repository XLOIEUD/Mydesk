#include <windows.h>
#include <objbase.h>
#include <commctrl.h>
#include <d2d1.h>
#include <wincodec.h>
#include <string>
#include "dock_window.h"
#include "brand_icon.h"

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR lpCmdLine, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    // Helper mode: `--gen-ico` writes multi-size assets\mydesk.ico and exits
    if (lpCmdLine && wcsstr(lpCmdLine, L"--gen-ico") != nullptr) {
        ID2D1Factory* d2d = nullptr;
        IWICImagingFactory* wic = nullptr;
        if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d)) &&
            SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_IWICImagingFactory, reinterpret_cast<void**>(&wic)))) {
            mydesk::BrandIcon::WriteMultiSizeIco(d2d, wic, L"assets\\mydesk.ico");
        }
        if (wic) wic->Release();
        if (d2d) d2d->Release();
        CoUninitialize();
        return 0;
    }

    // Single-instance guard
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\Mydesk_Win11_Fluent_SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"MydeskWin11FluentDockClass", nullptr);
        if (existing) {
            ShowWindow(existing, SW_SHOW);
            SetForegroundWindow(existing);
        }
        if (hMutex) CloseHandle(hMutex);
        CoUninitialize();
        return 0;
    }

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    {
        mydesk::DockWindow dock;
        if (!dock.Create(hInstance)) {
            MessageBoxW(nullptr, L"Mydesk Win11 初始化失败（Direct2D 创建失败）。",
                        L"Mydesk Win11", MB_OK | MB_ICONERROR);
            CoUninitialize();
            if (hMutex) CloseHandle(hMutex);
            return 1;
        }

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    CoUninitialize();
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
