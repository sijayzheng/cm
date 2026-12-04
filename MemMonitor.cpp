#include <windows.h>
#include <shellapi.h>
#include <psapi.h>

#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "shell32.lib")

const UINT WM_TRAY_ICON = WM_APP + 1;
const UINT ID_TRAY_ICON = 1;
const UINT ID_EXIT = 1001;
const UINT_PTR ID_MEMORY_TIMER = 1;
const wchar_t* WINDOW_CLASS_NAME = L"MemMonitorClass";

NOTIFYICONDATAW trayIcon = {};
HICON currentIcon = NULL;
bool trayIconAdded = false;

HICON CreateMemoryIcon(int percent) {
    const int width = GetSystemMetrics(SM_CXSMICON);
    const int height = GetSystemMetrics(SM_CYSMICON);
    HDC screenDc = GetDC(NULL);
    if (!screenDc) {
        return NULL;
    }

    HDC memoryDc = CreateCompatibleDC(screenDc);
    HDC maskDc = CreateCompatibleDC(screenDc);
    HBITMAP colorBitmap = CreateCompatibleBitmap(screenDc, width, height);
    HBITMAP maskBitmap = CreateBitmap(width, height, 1, 1, NULL);
    if (!memoryDc || !maskDc || !colorBitmap || !maskBitmap) {
        if (memoryDc) DeleteDC(memoryDc);
        if (maskDc) DeleteDC(maskDc);
        if (colorBitmap) DeleteObject(colorBitmap);
        if (maskBitmap) DeleteObject(maskBitmap);
        ReleaseDC(NULL, screenDc);
        return NULL;
    }

    HBITMAP previousBitmap = (HBITMAP)SelectObject(memoryDc, colorBitmap);
    HBITMAP previousMask = (HBITMAP)SelectObject(maskDc, maskBitmap);
    PatBlt(memoryDc, 0, 0, width, height, BLACKNESS);
    PatBlt(maskDc, 0, 0, width, height, WHITENESS);
    RECT iconRect = { 0, 0, width, height };
    SetBkMode(memoryDc, TRANSPARENT);
    SetBkMode(maskDc, TRANSPARENT);
    SetTextColor(memoryDc, percent >= 90 ? RGB(255, 80, 80) :
        (percent >= 70 ? RGB(255, 220, 80) : RGB(80, 255, 120)));
    SetTextColor(maskDc, RGB(0, 0, 0));

    wchar_t text[8];
    wsprintfW(text, L"%d", percent);
    HFONT font = CreateFontW(-height, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"JetBrains Mono Regular");
    HFONT previousFont = font ? (HFONT)SelectObject(memoryDc, font) : NULL;
    HFONT previousMaskFont = font ? (HFONT)SelectObject(maskDc, font) : NULL;
    DrawTextW(memoryDc, text, -1, &iconRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DrawTextW(maskDc, text, -1, &iconRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (previousFont) SelectObject(memoryDc, previousFont);
    if (previousMaskFont) SelectObject(maskDc, previousMaskFont);
    SelectObject(maskDc, previousMask);
    if (font) DeleteObject(font);
    SelectObject(memoryDc, previousBitmap);

    ICONINFO iconInfo = {};
    iconInfo.fIcon = TRUE;
    iconInfo.hbmMask = maskBitmap;
    iconInfo.hbmColor = colorBitmap;
    HICON icon = CreateIconIndirect(&iconInfo);

    DeleteDC(memoryDc);
    DeleteDC(maskDc);
    DeleteObject(colorBitmap);
    DeleteObject(maskBitmap);
    ReleaseDC(NULL, screenDc);
    return icon;
}

bool UpdateMemoryDisplay() {
    MEMORYSTATUSEX status = {};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status) || status.ullTotalPhys == 0) {
        return false;
    }

    const int percent = (int)(100.0 * (double)(status.ullTotalPhys - status.ullAvailPhys) /
        (double)status.ullTotalPhys);
    HICON newIcon = CreateMemoryIcon(percent);
    if (!newIcon) {
        return false;
    }

    trayIcon.hIcon = newIcon;
    wsprintfW(trayIcon.szTip, L"%d%%", percent);
    if (!Shell_NotifyIconW(trayIconAdded ? NIM_MODIFY : NIM_ADD, &trayIcon)) {
        DestroyIcon(newIcon);
        return false;
    }

    trayIconAdded = true;
    if (currentIcon) {
        DestroyIcon(currentIcon);
    }
    currentIcon = newIcon;
    return true;
}

void ShowTrayMenu(HWND hWnd) {
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        MessageBoxW(hWnd, L"cannot create tray menu", L"MemMonitor", MB_OK | MB_ICONERROR);
        return;
    }
    if (!AppendMenuW(menu, MF_STRING, ID_EXIT, L"exit")) {
        DestroyMenu(menu);
        MessageBoxW(hWnd, L"cannot create tray menu", L"MemMonitor", MB_OK | MB_ICONERROR);
        return;
    }

    POINT cursor;
    GetCursorPos(&cursor);
    SetForegroundWindow(hWnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, cursor.x, cursor.y, 0, hWnd, NULL);
    PostMessageW(hWnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        trayIcon.cbSize = sizeof(trayIcon);
        trayIcon.hWnd = hWnd;
        trayIcon.uID = ID_TRAY_ICON;
        trayIcon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        trayIcon.uCallbackMessage = WM_TRAY_ICON;
        if (!UpdateMemoryDisplay()) {
            MessageBoxW(hWnd, L"cannot create tray menu", L"MemMonitor", MB_OK | MB_ICONERROR);
            return -1;
        }
        if (!SetTimer(hWnd, ID_MEMORY_TIMER, 1000, NULL)) {
            Shell_NotifyIconW(NIM_DELETE, &trayIcon);
            trayIconAdded = false;
            DestroyIcon(currentIcon);
            currentIcon = NULL;
            MessageBoxW(hWnd, L"cannot create tray menu", L"MemMonitor", MB_OK | MB_ICONERROR);
            return -1;
        }
        return 0;
    case WM_TIMER:
        if (!UpdateMemoryDisplay()) {
            KillTimer(hWnd, ID_MEMORY_TIMER);
            MessageBoxW(hWnd, L"cannot create tray menu", L"MemMonitor", MB_OK | MB_ICONERROR);
            PostMessageW(hWnd, WM_CLOSE, 0, 0);
        }
        return 0;
    case WM_TRAY_ICON:
        if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
            ShowTrayMenu(hWnd);
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(wParam) == ID_EXIT) {
            DestroyWindow(hWnd);
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hWnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hWnd, ID_MEMORY_TIMER);
        if (trayIconAdded) {
            Shell_NotifyIconW(NIM_DELETE, &trayIcon);
        }
        if (currentIcon) {
            DestroyIcon(currentIcon);
            currentIcon = NULL;
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int) {
    WNDCLASSW windowClass = {};
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = hInstance;
    windowClass.lpszClassName = WINDOW_CLASS_NAME;
    if (!RegisterClassW(&windowClass)) {
        MessageBoxW(NULL, L"cannot create tray menu", L"MemMonitor", MB_OK | MB_ICONERROR);
        return 1;
    }

    HWND hWnd = CreateWindowExW(0, WINDOW_CLASS_NAME, L"MemMonitor", 0,
        0, 0, 0, 0, HWND_MESSAGE, NULL, hInstance, NULL);
    if (!hWnd) {
        MessageBoxW(NULL, L"cannot create tray menu", L"MemMonitor", MB_OK | MB_ICONERROR);
        return 1;
    }

    MSG msg;
    int result;
    while ((result = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return result == -1 ? 1 : 0;
}
