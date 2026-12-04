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
const wchar_t* INSTANCE_MUTEX_NAME = L"Local\\MemMonitor.SingleInstance";

NOTIFYICONDATAW trayIcon = {};
HICON currentIcon = NULL;
bool trayIconAdded = false;
int lastDisplayedPercent = -1;

struct MemoryIconCache {
    int width;
    int height;
    HDC colorDc;
    HDC maskDc;
    HBITMAP colorBitmap;
    HBITMAP maskBitmap;
    HBITMAP originalColorBitmap;
    HBITMAP originalMaskBitmap;
    HFONT font;
    HFONT originalColorFont;
    HFONT originalMaskFont;
};

MemoryIconCache memoryIconCache = {};

void ReleaseMemoryIconCache(MemoryIconCache& cache) {
    if (cache.colorDc) {
        if (cache.originalColorFont) SelectObject(cache.colorDc, cache.originalColorFont);
        if (cache.originalColorBitmap) SelectObject(cache.colorDc, cache.originalColorBitmap);
        DeleteDC(cache.colorDc);
    }
    if (cache.maskDc) {
        if (cache.originalMaskFont) SelectObject(cache.maskDc, cache.originalMaskFont);
        if (cache.originalMaskBitmap) SelectObject(cache.maskDc, cache.originalMaskBitmap);
        DeleteDC(cache.maskDc);
    }
    if (cache.font) DeleteObject(cache.font);
    if (cache.colorBitmap) DeleteObject(cache.colorBitmap);
    if (cache.maskBitmap) DeleteObject(cache.maskBitmap);
    cache = {};
}

HFONT CreateFallbackFont(HDC dc, int height) {
    const wchar_t* fontNames[] = {
        L"JetBrains Mono",
        L"Consolas",
        L"Courier New"
    };

    for (size_t i = 0; i < sizeof(fontNames) / sizeof(fontNames[0]); ++i) {
        HFONT font = CreateFontW(-height + 3, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, fontNames[i]);
        if (!font) {
            continue;
        }

        HGDIOBJ previousFont = SelectObject(dc, font);
        if (previousFont && previousFont != HGDI_ERROR) {
            wchar_t actualFace[LF_FACESIZE] = {};
            const int faceLength = GetTextFaceW(dc, LF_FACESIZE, actualFace);
            SelectObject(dc, previousFont);
            if (faceLength > 0 && lstrcmpiW(actualFace, fontNames[i]) == 0) {
                return font;
            }
        }
        DeleteObject(font);
    }

    return NULL;
}

bool EnsureMemoryIconCache(int width, int height) {
    if (memoryIconCache.width == width && memoryIconCache.height == height &&
        memoryIconCache.colorDc && memoryIconCache.maskDc &&
        memoryIconCache.colorBitmap && memoryIconCache.maskBitmap && memoryIconCache.font) {
        return true;
    }

    HDC screenDc = GetDC(NULL);
    if (!screenDc) {
        return false;
    }

    MemoryIconCache newCache = {};
    newCache.width = width;
    newCache.height = height;
    newCache.colorDc = CreateCompatibleDC(screenDc);
    newCache.maskDc = CreateCompatibleDC(screenDc);
    newCache.colorBitmap = CreateCompatibleBitmap(screenDc, width, height);
    newCache.maskBitmap = CreateBitmap(width, height, 1, 1, NULL);
    if (newCache.colorDc) {
        newCache.font = CreateFallbackFont(newCache.colorDc, height);
    }
    ReleaseDC(NULL, screenDc);

    if (!newCache.colorDc || !newCache.maskDc || !newCache.colorBitmap ||
        !newCache.maskBitmap || !newCache.font) {
        ReleaseMemoryIconCache(newCache);
        return false;
    }

    HGDIOBJ originalColorBitmap = SelectObject(newCache.colorDc, newCache.colorBitmap);
    if (!originalColorBitmap || originalColorBitmap == HGDI_ERROR) {
        ReleaseMemoryIconCache(newCache);
        return false;
    }
    newCache.originalColorBitmap = (HBITMAP)originalColorBitmap;

    HGDIOBJ originalMaskBitmap = SelectObject(newCache.maskDc, newCache.maskBitmap);
    if (!originalMaskBitmap || originalMaskBitmap == HGDI_ERROR) {
        ReleaseMemoryIconCache(newCache);
        return false;
    }
    newCache.originalMaskBitmap = (HBITMAP)originalMaskBitmap;

    HGDIOBJ originalColorFont = SelectObject(newCache.colorDc, newCache.font);
    if (!originalColorFont || originalColorFont == HGDI_ERROR) {
        ReleaseMemoryIconCache(newCache);
        return false;
    }
    newCache.originalColorFont = (HFONT)originalColorFont;

    HGDIOBJ originalMaskFont = SelectObject(newCache.maskDc, newCache.font);
    if (!originalMaskFont || originalMaskFont == HGDI_ERROR) {
        ReleaseMemoryIconCache(newCache);
        return false;
    }
    newCache.originalMaskFont = (HFONT)originalMaskFont;

    ReleaseMemoryIconCache(memoryIconCache);
    memoryIconCache = newCache;
    return true;
}

HICON CreateMemoryIcon(int percent) {
    const int width = GetSystemMetrics(SM_CXSMICON);
    const int height = GetSystemMetrics(SM_CYSMICON);
    if (!EnsureMemoryIconCache(width, height)) {
        return NULL;
    }

    MemoryIconCache& cache = memoryIconCache;
    PatBlt(cache.colorDc, 0, 0, width, height, BLACKNESS);
    PatBlt(cache.maskDc, 0, 0, width, height, WHITENESS);
    SetBkMode(cache.colorDc, TRANSPARENT);
    SetBkMode(cache.maskDc, TRANSPARENT);
    SetTextColor(cache.colorDc, percent >= 90 ? RGB(255, 80, 80) :
        (percent >= 70 ? RGB(255, 220, 80) : RGB(80, 255, 120)));
    SetTextColor(cache.maskDc, RGB(0, 0, 0));
    wchar_t text[8];
    wsprintfW(text, L"%d", percent);
    RECT iconRect = { 0, 0, width, height };
    DrawTextW(cache.colorDc, text, -1, &iconRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DrawTextW(cache.maskDc, text, -1, &iconRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(cache.colorDc, cache.originalColorBitmap);
    SelectObject(cache.maskDc, cache.originalMaskBitmap);

    ICONINFO iconInfo = {};
    iconInfo.fIcon = TRUE;
    iconInfo.hbmMask = cache.maskBitmap;
    iconInfo.hbmColor = cache.colorBitmap;
    HICON icon = CreateIconIndirect(&iconInfo);

    SelectObject(cache.colorDc, cache.colorBitmap);
    SelectObject(cache.maskDc, cache.maskBitmap);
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
    if (percent == lastDisplayedPercent) {
        return true;
    }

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
    lastDisplayedPercent = percent;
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
            ReleaseMemoryIconCache(memoryIconCache);
            MessageBoxW(hWnd, L"cannot create tray menu", L"MemMonitor", MB_OK | MB_ICONERROR);
            return -1;
        }
        if (!SetTimer(hWnd, ID_MEMORY_TIMER, 1000, NULL)) {
            Shell_NotifyIconW(NIM_DELETE, &trayIcon);
            trayIconAdded = false;
            DestroyIcon(currentIcon);
            currentIcon = NULL;
            ReleaseMemoryIconCache(memoryIconCache);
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
        ReleaseMemoryIconCache(memoryIconCache);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int) {
    SetLastError(ERROR_SUCCESS);
    HANDLE instanceMutex = CreateMutexW(NULL, FALSE, INSTANCE_MUTEX_NAME);
    if (!instanceMutex) {
        MessageBoxW(NULL, L"无法创建单实例锁。", L"MemMonitor", MB_OK | MB_ICONERROR);
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(instanceMutex);
        return 0;
    }

    WNDCLASSW windowClass = {};
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = hInstance;
    windowClass.lpszClassName = WINDOW_CLASS_NAME;
    if (!RegisterClassW(&windowClass)) {
        MessageBoxW(NULL, L"cannot create tray menu", L"MemMonitor", MB_OK | MB_ICONERROR);
        CloseHandle(instanceMutex);
        return 1;
    }

    HWND hWnd = CreateWindowExW(0, WINDOW_CLASS_NAME, L"MemMonitor", 0,
        0, 0, 0, 0, HWND_MESSAGE, NULL, hInstance, NULL);
    if (!hWnd) {
        MessageBoxW(NULL, L"cannot create tray menu", L"MemMonitor", MB_OK | MB_ICONERROR);
        CloseHandle(instanceMutex);
        return 1;
    }

    MSG msg;
    int result;
    while ((result = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CloseHandle(instanceMutex);
    return result == -1 ? 1 : 0;
}
