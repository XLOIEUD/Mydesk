#include "dialogs.h"
#include "win11_theme.h"

namespace mydesk {

namespace {

struct InputDialogState {
    bool accepted = false;
    bool twoFields = false;
    bool darkTheme = true;
    std::wstring prompt1;
    std::wstring prompt2;
    std::wstring value1;
    std::wstring value2;
    HWND edit1 = nullptr;
    HWND edit2 = nullptr;
    HFONT font = nullptr;
    HBRUSH bgBrush = nullptr;
    HBRUSH editBrush = nullptr;
};

constexpr int kIdEdit1 = 101;
constexpr int kIdEdit2 = 102;
constexpr int kIdOk = 103;
constexpr int kIdCancel = 104;

LRESULT CALLBACK InputDialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<InputDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_CREATE: {
            if (!st) return -1;
            UINT dpi = GetDpiForWindow(hwnd);
            auto sc = [dpi](int v) { return MulDiv(v, static_cast<int>(dpi), 96); };

            st->font = CreateFontW(
                -sc(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");

            st->bgBrush = CreateSolidBrush(st->darkTheme ? RGB(32, 32, 36) : RGB(246, 246, 250));
            st->editBrush = CreateSolidBrush(st->darkTheme ? RGB(45, 45, 52) : RGB(255, 255, 255));

            int y = sc(16);
            int pad = sc(18);
            int w = sc(344);

            HWND lbl1 = CreateWindowExW(0, L"STATIC", st->prompt1.c_str(),
                                        WS_CHILD | WS_VISIBLE, pad, y, w, sc(20),
                                        hwnd, nullptr, nullptr, nullptr);
            SendMessageW(lbl1, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), TRUE);
            y += sc(24);

            st->edit1 = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st->value1.c_str(),
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                        pad, y, w, sc(28), hwnd,
                                        reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdEdit1)),
                                        nullptr, nullptr);
            SendMessageW(st->edit1, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), TRUE);
            y += sc(40);

            if (st->twoFields) {
                HWND lbl2 = CreateWindowExW(0, L"STATIC", st->prompt2.c_str(),
                                            WS_CHILD | WS_VISIBLE, pad, y, w, sc(20),
                                            hwnd, nullptr, nullptr, nullptr);
                SendMessageW(lbl2, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), TRUE);
                y += sc(24);

                st->edit2 = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st->value2.c_str(),
                                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                            pad, y, w, sc(28), hwnd,
                                            reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdEdit2)),
                                            nullptr, nullptr);
                SendMessageW(st->edit2, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), TRUE);
                y += sc(40);
            }

            HWND btnOk = CreateWindowExW(0, L"BUTTON", L"确定",
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                         pad + w - sc(176), y, sc(82), sc(30), hwnd,
                                         reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdOk)),
                                         nullptr, nullptr);
            SendMessageW(btnOk, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), TRUE);

            HWND btnCancel = CreateWindowExW(0, L"BUTTON", L"取消",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                             pad + w - sc(84), y, sc(84), sc(30), hwnd,
                                             reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdCancel)),
                                             nullptr, nullptr);
            SendMessageW(btnCancel, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), TRUE);

            SetFocus(st->edit1);
            SendMessageW(st->edit1, EM_SETSEL, 0, -1);
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            if (!st) break;
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, st->darkTheme ? RGB(240, 242, 248) : RGB(24, 24, 30));
            SetBkMode(hdc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(st->bgBrush);
        }
        case WM_CTLCOLOREDIT: {
            if (!st) break;
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, st->darkTheme ? RGB(245, 245, 250) : RGB(20, 20, 24));
            SetBkColor(hdc, st->darkTheme ? RGB(45, 45, 52) : RGB(255, 255, 255));
            return reinterpret_cast<LRESULT>(st->editBrush);
        }
        case WM_ERASEBKGND: {
            if (!st) break;
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(reinterpret_cast<HDC>(wParam), &rc, st->bgBrush);
            return 1;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == kIdOk && st) {
                wchar_t buf[1024] = {};
                GetWindowTextW(st->edit1, buf, 1024);
                st->value1 = buf;
                if (st->twoFields && st->edit2) {
                    buf[0] = L'\0';
                    GetWindowTextW(st->edit2, buf, 1024);
                    st->value2 = buf;
                }
                st->accepted = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == kIdCancel) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (st) {
                if (st->font) DeleteObject(st->font);
                if (st->bgBrush) DeleteObject(st->bgBrush);
                if (st->editBrush) DeleteObject(st->editBrush);
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool RunDialog(HWND parent, const std::wstring& title, InputDialogState& st) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = InputDialogProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"MydeskInputDialogClass";
        RegisterClassExW(&wc);
        registered = true;
    }

    UINT dpi = parent ? GetDpiForWindow(parent) : 96;
    auto sc = [dpi](int v) { return MulDiv(v, static_cast<int>(dpi), 96); };

    int width = sc(396);
    int height = sc(st.twoFields ? 236 : 172);

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    int x = (workArea.left + workArea.right - width) / 2;
    int y = (workArea.top + workArea.bottom - height) / 2;

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        L"MydeskInputDialogClass", title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, width, height, parent, nullptr, GetModuleHandleW(nullptr), &st);
    if (!dlg) return false;

    Win11Theme::ApplyWindowBackdrop(dlg, st.darkTheme, false);
    Win11Theme::ApplyWindowCorner(dlg, true);

    if (parent) EnableWindow(parent, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG msg{};
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_RETURN) {
                SendMessageW(dlg, WM_COMMAND, kIdOk, 0);
                continue;
            }
            if (msg.wParam == VK_ESCAPE) {
                SendMessageW(dlg, WM_COMMAND, kIdCancel, 0);
                continue;
            }
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (parent) {
        EnableWindow(parent, TRUE);
        SetForegroundWindow(parent);
    }
    return st.accepted;
}

} // namespace

bool ShowInputDialog(HWND parent,
                     const std::wstring& title,
                     const std::wstring& prompt,
                     std::wstring& inOutValue,
                     bool darkTheme) {
    InputDialogState st;
    st.twoFields = false;
    st.darkTheme = darkTheme;
    st.prompt1 = prompt;
    st.value1 = inOutValue;
    if (RunDialog(parent, title, st)) {
        inOutValue = st.value1;
        return true;
    }
    return false;
}

bool ShowUrlDialog(HWND parent,
                   std::wstring& outName,
                   std::wstring& outUrl,
                   bool darkTheme) {
    InputDialogState st;
    st.twoFields = true;
    st.darkTheme = darkTheme;
    st.prompt1 = L"名称（例如：哔哩哔哩）：";
    st.prompt2 = L"网址（例如：https://www.bilibili.com）：";
    st.value1 = outName;
    st.value2 = outUrl.empty() ? L"https://" : outUrl;
    if (RunDialog(parent, L"添加网址快捷方式", st)) {
        outName = st.value1;
        outUrl = st.value2;
        return !outUrl.empty();
    }
    return false;
}

} // namespace mydesk
