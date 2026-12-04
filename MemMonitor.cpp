#include <windows.h>
#include <psapi.h>
#include <stdio.h>

#pragma comment(lib, "psapi.lib")

HWND hwnd;
HFONT hFont;
bool isDragging = false;
POINT dragStart;

// 获取内存占用并更新窗口标题（用于显示文本）
void UpdateMemoryText() {
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    GlobalMemoryStatusEx(&status);
    
    int percent = (int)((float)(status.ullTotalPhys - status.ullAvailPhys) / status.ullTotalPhys * 100);
    wchar_t text[64];
    wsprintf(text, L"内存: %d%%", percent);
    
    // 更新窗口文本，并在 WM_PAINT 中绘制出来
    SetWindowText(hwnd, text);
    InvalidateRect(hwnd, NULL, TRUE); // 触发重绘
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        // 设置 1 秒刷新定时器
        SetTimer(hWnd, 1, 1000, NULL); 
        // 创建字体
        hFont = CreateFont(18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, GB2312_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"微软雅黑");
        break;

    case WM_TIMER:
        UpdateMemoryText();
        break;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        
        // 设置绘制样式：绿色字体，透明背景
        SetTextColor(hdc, RGB(0, 255, 0)); 
        SetBkMode(hdc, TRANSPARENT);
        SelectObject(hdc, hFont);
        
        wchar_t text[64];
        GetWindowText(hWnd, text, 64);
        // 在窗口中央绘制文本
        DrawText(hdc, text, -1, &ps.rcPaint, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        
        EndPaint(hWnd, &ps);
        break;
    }

    // --- 鼠标拖动逻辑 ---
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

    case WM_DESTROY:
        PostQuitMessage(0);
        break;
    }
    return DefWindowProc(hWnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int) {
    WNDCLASS wc = { 0 };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"MemMonitorClass";
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH); // 黑色背景
    RegisterClass(&wc);

    // 【核心设置】：无标题行、无边框、不在任务栏显示、置顶、分层（用于透明）
    // WS_EX_TOOLWINDOW: 不在任务栏显示
    // WS_EX_TOPMOST: 永远置顶
    // WS_EX_LAYERED: 支持透明度
    // WS_POPUP: 弹出式窗口，彻底去除标题行和边框
    hwnd = CreateWindowEx(
        WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, 
        L"MemMonitorClass", 
        L"内存: 0%", 
        WS_POPUP, 
        GetSystemMetrics(SM_CXSCREEN) - 150, 50, // 初始位置：屏幕右上角
        120, 30,                                 // 宽高
        NULL, NULL, hInstance, NULL
    );

    // 设置窗口透明度 (200/255 约等于 78% 不透明)
    SetLayeredWindowAttributes(hwnd, 0, 200, LWA_ALPHA); 
    
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return 0;
}
