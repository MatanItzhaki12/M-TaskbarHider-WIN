#include "IdentifyOverlay.h"

#include <algorithm>
#include <string>

namespace {

constexpr wchar_t kClassName[] = L"MTaskbarHider.Identify";
constexpr UINT_PTR kCloseTimer = 1;
constexpr UINT kVisibleMs = 2500;

struct OverlayData {
    std::wstring number;
    std::wstring caption;
};

void Paint(HWND hwnd, const OverlayData& data) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int h = rc.bottom - rc.top;

    HBRUSH background = CreateSolidBrush(RGB(32, 32, 36));
    FillRect(dc, &rc, background);
    DeleteObject(background);

    HBRUSH accent = CreateSolidBrush(RGB(45, 127, 249));
    RECT bar = {rc.left, rc.bottom - std::max(4, h / 40), rc.right, rc.bottom};
    FillRect(dc, &bar, accent);
    DeleteObject(accent);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));

    HFONT big = CreateFontW(-h * 55 / 100, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH, L"Segoe UI");
    HFONT old = static_cast<HFONT>(SelectObject(dc, big));
    RECT top = {rc.left, rc.top, rc.right, rc.top + h * 72 / 100};
    DrawTextW(dc, data.number.c_str(), -1, &top, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    HFONT small = CreateFontW(-h * 9 / 100, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH, L"Segoe UI");
    SelectObject(dc, small);
    SetTextColor(dc, RGB(200, 204, 212));
    RECT bottom = {rc.left + 8, rc.top + h * 70 / 100, rc.right - 8, rc.bottom - h / 20};
    DrawTextW(dc, data.caption.c_str(), -1, &bottom,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    SelectObject(dc, old);
    DeleteObject(big);
    DeleteObject(small);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK OverlayProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* data = reinterpret_cast<OverlayData*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (message) {
        case WM_NCCREATE:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                              reinterpret_cast<LONG_PTR>(
                                  reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams));
            break;
        case WM_PAINT:
            if (data) {
                Paint(hwnd, *data);
                return 0;
            }
            break;
        case WM_TIMER:
        case WM_LBUTTONDOWN:
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            delete data;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

}  // namespace

namespace IdentifyOverlay {

void Show(HINSTANCE instance, const std::vector<MonitorInfo>& monitors) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = OverlayProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        registered = RegisterClassExW(&wc) != 0;
    }

    for (const auto& m : monitors) {
        const int mw = m.bounds.right - m.bounds.left;
        const int mh = m.bounds.bottom - m.bounds.top;
        const int h = std::max(160, mh / 3);
        const int w = std::min(mw - 40, h * 5 / 4);
        const int x = m.bounds.left + (mw - w) / 2;
        const int y = m.bounds.top + (mh - h) / 2;

        auto* data = new OverlayData{std::to_wstring(m.number),
                                     m.friendlyName + (m.primary ? L" · main" : L"")};
        HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE,
                                    kClassName, L"", WS_POPUP, x, y, w, h, nullptr, nullptr,
                                    instance, data);
        if (!hwnd) {
            delete data;
            continue;
        }
        SetLayeredWindowAttributes(hwnd, 0, 235, LWA_ALPHA);
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        SetTimer(hwnd, kCloseTimer, kVisibleMs, nullptr);
    }
}

}  // namespace IdentifyOverlay
