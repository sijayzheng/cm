#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#pragma comment(lib, "psapi.lib")
HWND hwnd;
HFONT hFont;
bool isDragging = false;
POINT dragStart;
void UpdateMemoryText() {
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    GlobalMemoryStatusEx(&status);
    int percent = (int)((float)(status.ullTotalPhys - status.ullAvailPhys) / status.ullTotalPhys * 100);
    wchar_t text[64];
    wsprintf(text, L"%d%%", percent);
    SetWindowText(hwnd, text);
    InvalidateRect(hwnd, NULL, TRUE); 
}
LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        SetTimer(hWnd, 1, 1000, NULL); 
        hFont = CreateFont(18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, GB2312_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"微软雅黑");
        break;
    case WM_TIMER:
        UpdateMemoryText();
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        SetTextColor(hdc, RGB( 0,255, 0)); 
        SetBkMode(hdc, TRANSPARENT);
        SelectObject(hdc, hFont);
        wchar_t text[64];
        GetWindowText(hWnd, text, 64);
        DrawText(hdc, text, -1, &ps.rcPaint, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(hWnd, &ps);
        break;
    }
    case WM_LBUTTONDOWN:
        isDragging = true;
        GetCursorPos(&dragStart);
        SetCapture(hWnd);
        break;
    case WM_MOUSEMOVE:
        if (isDragging) {
            POINT pt; GetCursorPos(&pt);
            int dx = pt.x - dragStart.x, dy = pt.y - dragStart.y;
            RECT rect; GetWindowRect(hWnd, &rect);
            MoveWindow(hWnd, rect.left + dx, rect.top + dy, rect.right - rect.left, rect.bottom - rect.top, TRUE);
            dragStart = pt;
        }
        break;
    case WM_LBUTTONUP:
        isDragging = false;
        ReleaseCapture();
        break;

    // 【新增】右键单击退出
    case WM_RBUTTONDOWN:
        PostMessage(hWnd, WM_CLOSE, 0, 0);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hWnd, msg, wParam, lParam);
}
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int) {
    WNDCLASS wc = { 0 };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"MemMonitorClass";
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH); 
    RegisterClass(&wc);
    hwnd = CreateWindowEx(
        WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, 
        L"MemMonitorClass", 
        L"0%", 
        WS_POPUP, 
        GetSystemMetrics(SM_CXSCREEN) - 150, 50, 
        120, 30,                                 
        NULL, NULL, hInstance, NULL
    );
    SetLayeredWindowAttributes(hwnd, RGB(0, 0, 0), 255, LWA_COLORKEY);
    ShowWindow(hwnd, SW_SHOW);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    UpdateWindow(hwnd);
    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return 0;
}
