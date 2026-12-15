#include <windows.h>
#include <objbase.h>
#include <commctrl.h>
#include "dock_window.h"

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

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
