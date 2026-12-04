// ============================================================================
// MemMonitor - 内存占用托盘小工具（Windows 11 适配版）
//
// 【关于中文乱码 —— 必读】
// 本文件中的中文字符串全部使用 L"" 宽字符字面量。要保证显示正确，必须让
// 编译器用正确的「源字符集」解析源码。请任选以下一种方式：
//
//   方式 A（推荐）：将本文件保存为 "UTF-8 with BOM" 编码。
//                   Visual Studio / VSCode 均支持。
//   方式 B：在编译选项中加入 /utf-8（MSVC）或 -finput-charset=UTF-8。
//   方式 C：若源文件只能是 UTF-8 无 BOM，则必须用方式 B；
//           否则中文系统下 MSVC 会按 GBK 解析源码，显示为乱码。
//
// 另外请确保项目使用 Unicode 字符集（本文件已自动定义 UNICODE/_UNICODE）。
// ============================================================================

#if defined(_MSC_VER)
#pragma execution_character_set("utf-8")
#endif

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <shellapi.h>
#include <strsafe.h>

#pragma comment(lib, "shell32.lib")

// ---------------- 常量 ----------------
static const UINT  kTrayCallbackMessage = WM_APP + 1;
static const UINT  kTrayIconId          = 1;
static const UINT  kCmdOpenTaskMgr      = 1001;
static const UINT  kCmdAutoStart        = 1002;
static const UINT  kCmdExit             = 1003;
static const UINT_PTR kRefreshTimerId   = 1;
static const UINT  kRefreshIntervalMs   = 3000;   // 3 秒刷新
static const wchar_t* const kWindowClassName = L"MemMonitorClass";
static const wchar_t* const kWindowTitle     = L"MemMonitor";
static const wchar_t* const kAutoRunValue    = L"MemMonitor";
static const wchar_t* const kMutexName       = L"Local\\MemMonitor_SingleInstance_v1";

// 老 SDK / MinGW 兜底
#ifndef NIN_SELECT
#define NIN_SELECT    (WM_USER + 0)
#define NIN_KEYSELECT (WM_USER + 1)
#endif
#ifndef NOTIFYICON_VERSION_4
#define NOTIFYICON_VERSION_4 4
#endif
#ifndef NIF_SHOWTIP
#define NIF_SHOWTIP 0x00000080
#endif

// ---------------- 辅助函数 ----------------
static void EnableDpiAwareness()
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        typedef BOOL(WINAPI* PFN_SetProcessDpiAwarenessContext)(HANDLE);
        auto pfn = (PFN_SetProcessDpiAwarenessContext)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        if (pfn) {
            if (pfn((HANDLE)(INT_PTR)-4)) return;   // PER_MONITOR_AWARE_V2
            if (pfn((HANDLE)(INT_PTR)-3)) return;   // PER_MONITOR_AWARE
        }
    }
    SetProcessDPIAware();
}

static UINT GetSystemDpi()
{
    typedef UINT(WINAPI* PFN_GetDpiForSystem)();
    static PFN_GetDpiForSystem s_pfn = nullptr;
    static bool s_resolved = false;
    if (!s_resolved) {
        s_resolved = true;
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) s_pfn = (PFN_GetDpiForSystem)GetProcAddress(user32, "GetDpiForSystem");
    }
    if (s_pfn) {
        UINT dpi = s_pfn();
        if (dpi) return dpi;
    }
    HDC dc = GetDC(nullptr);
    UINT dpi = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return dpi ? dpi : 96;
}

static int GetSmallIconSize(int index)
{
    typedef int(WINAPI* PFN_GetSystemMetricsForDpi)(int, UINT);
    static PFN_GetSystemMetricsForDpi s_pfn = nullptr;
    static bool s_resolved = false;
    if (!s_resolved) {
        s_resolved = true;
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) s_pfn = (PFN_GetSystemMetricsForDpi)GetProcAddress(user32, "GetSystemMetricsForDpi");
    }
    if (s_pfn) {
        int v = s_pfn(index, GetSystemDpi());
        if (v > 0) return v;
    }
    return GetSystemMetrics(index);
}

static HFONT CreateAppFont(int pixelHeight)
{
    if (pixelHeight < 6) pixelHeight = 6;
    static const wchar_t* const kFaces[] = {
        L"JetBrains Mono", L"Cascadia Mono", L"Consolas", L"Courier New"
    };
    for (const wchar_t* face : kFaces) {
        HFONT font = CreateFontW(-pixelHeight, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, face);
        if (!font) continue;
        LOGFONTW lf = {};
        if (GetObjectW(font, sizeof(lf), &lf) && lstrcmpiW(lf.lfFaceName, face) == 0)
            return font;
        DeleteObject(font);   // 被系统 fallback 到别的字体，试下一个
    }
    return CreateFontW(-pixelHeight, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Microsoft Sans Serif");
}

// ---------------- 图标渲染器（缓存 GDI 资源） ----------------
class IconRenderer {
public:
    ~IconRenderer() { Release(); }

    bool Ensure(int width, int height)
    {
        if (width <= 0 || height <= 0) return false;
        if (m_width == width && m_height == height &&
            m_memDc && m_maskDc && m_colorBmp && m_maskBmp && m_mainFont)
            return true;

        Release();

        HDC screen = GetDC(nullptr);
        if (!screen) return false;
        m_memDc    = CreateCompatibleDC(screen);
        m_maskDc   = CreateCompatibleDC(screen);
        m_colorBmp = CreateCompatibleBitmap(screen, width, height);
        m_maskBmp  = CreateBitmap(width, height, 1, 1, nullptr);
        ReleaseDC(nullptr, screen);

        if (!m_memDc || !m_maskDc || !m_colorBmp || !m_maskBmp) { Release(); return false; }

        HGDIOBJ oldColor = SelectObject(m_memDc, m_colorBmp);
        HGDIOBJ oldMask  = SelectObject(m_maskDc, m_maskBmp);
        if (oldColor == HGDI_ERROR || oldMask == HGDI_ERROR) { Release(); return false; }
        m_oldColor = (HBITMAP)oldColor;
        m_oldMask  = (HBITMAP)oldMask;

        // 1~2 位数字用 3/4 高字体；3 位数用 1/2 高字体，避免 "100" 溢出
        m_mainFont = CreateAppFont(MulDiv(height, 3, 4));
        m_miniFont = CreateAppFont(MulDiv(height, 1, 2));
        if (!m_mainFont) { Release(); return false; }

        m_width  = width;
        m_height = height;
        return true;
    }

    HICON Render(int percent)
    {
        if (!m_memDc || !m_maskDc || !m_mainFont) return nullptr;

        PatBlt(m_memDc,  0, 0, m_width, m_height, BLACKNESS);
        PatBlt(m_maskDc, 0, 0, m_width, m_height, WHITENESS);

        RECT rc = { 0, 0, m_width, m_height };
        SetBkMode(m_memDc,  TRANSPARENT);
        SetBkMode(m_maskDc, TRANSPARENT);
        SetTextColor(m_memDc, percent >= 90 ? RGB(255, 96, 96)
                            : percent >= 70 ? RGB(255, 220, 80)
                            :                 RGB(96, 255, 128));
        SetTextColor(m_maskDc, RGB(0, 0, 0));

        wchar_t text[8];
        if (FAILED(StringCchPrintfW(text, ARRAYSIZE(text), L"%d", percent)))
            return nullptr;

        HFONT font = (percent >= 100 && m_miniFont) ? m_miniFont : m_mainFont;
        HGDIOBJ oldMemFont  = SelectObject(m_memDc,  font);
        HGDIOBJ oldMaskFont = SelectObject(m_maskDc, font);
        DrawTextW(m_memDc,  text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        DrawTextW(m_maskDc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(m_memDc,  oldMemFont);
        SelectObject(m_maskDc, oldMaskFont);

        ICONINFO ii = {};
        ii.fIcon    = TRUE;
        ii.hbmMask  = m_maskBmp;
        ii.hbmColor = m_colorBmp;
        return CreateIconIndirect(&ii);
    }

    void Release()
    {
        if (m_memDc) {
            if (m_oldColor && m_oldColor != (HBITMAP)HGDI_ERROR) SelectObject(m_memDc, m_oldColor);
            DeleteDC(m_memDc);
            m_memDc = nullptr;
        }
        if (m_maskDc) {
            if (m_oldMask && m_oldMask != (HBITMAP)HGDI_ERROR) SelectObject(m_maskDc, m_oldMask);
            DeleteDC(m_maskDc);
            m_maskDc = nullptr;
        }
        if (m_colorBmp) { DeleteObject(m_colorBmp); m_colorBmp = nullptr; }
        if (m_maskBmp)  { DeleteObject(m_maskBmp);  m_maskBmp  = nullptr; }
        if (m_mainFont) { DeleteObject(m_mainFont); m_mainFont = nullptr; }
        if (m_miniFont) { DeleteObject(m_miniFont); m_miniFont = nullptr; }
        m_oldColor = m_oldMask = nullptr;
        m_width = m_height = 0;
    }

private:
    int m_width = 0, m_height = 0;
    HDC m_memDc = nullptr, m_maskDc = nullptr;
    HBITMAP m_colorBmp = nullptr, m_maskBmp = nullptr;
    HBITMAP m_oldColor = nullptr, m_oldMask = nullptr;
    HFONT m_mainFont = nullptr, m_miniFont = nullptr;
};

// ---------------- 全局状态 ----------------
static IconRenderer       g_iconRenderer;
static NOTIFYICONDATAW    g_trayIcon = {};
static HICON              g_currentIcon = nullptr;
static bool               g_trayIconAdded = false;
static int                g_lastPercent = -1;
static int                g_timerFailCount = 0;
static UINT               g_msgTaskbarCreated = 0;

// ---------------- 自启动 ----------------
static bool IsAutoStartEnabled()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    LONG r = RegQueryValueExW(key, kAutoRunValue, nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

static bool SetAutoStart(bool enable)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return false;

    LONG r;
    if (enable) {
        wchar_t path[MAX_PATH * 2] = {};
        DWORD len = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
        if (len == 0 || len >= ARRAYSIZE(path)) { RegCloseKey(key); return false; }
        wchar_t value[MAX_PATH * 2 + 8] = {};
        if (FAILED(StringCchPrintfW(value, ARRAYSIZE(value), L"\"%s\"", path))) {
            RegCloseKey(key);
            return false;
        }
        r = RegSetValueExW(key, kAutoRunValue, 0, REG_SZ,
                reinterpret_cast<const BYTE*>(value),
                (DWORD)((wcslen(value) + 1) * sizeof(wchar_t)));
    } else {
        r = RegDeleteValueW(key, kAutoRunValue);
        if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

static void OpenTaskManager()
{
    ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL);
}

// ---------------- 托盘图标更新 ----------------
static bool UpdateMemoryDisplay()
{
    MEMORYSTATUSEX status = {};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status) || status.ullTotalPhys == 0)
        return false;

    const ULONGLONG usedBytes = status.ullTotalPhys - status.ullAvailPhys;
    const int percent = (int)(100.0 * (double)usedBytes / (double)status.ullTotalPhys + 0.5);
    const double usedGB  = (double)usedBytes           / (1024.0 * 1024.0 * 1024.0);
    const double totalGB = (double)status.ullTotalPhys / (1024.0 * 1024.0 * 1024.0);

    wchar_t tip[128];
    if (FAILED(StringCchPrintfW(tip, ARRAYSIZE(tip),
            L"内存占用 %d%%  (%.1f / %.1f GB)", percent, usedGB, totalGB)))
        return false;

    const int iconW = GetSmallIconSize(SM_CXSMICON);
    const int iconH = GetSmallIconSize(SM_CYSMICON);
    if (!g_iconRenderer.Ensure(iconW, iconH))
        return false;

    // 只有百分比变化（或首次）才重建图标
    HICON newIcon = nullptr;
    if (percent != g_lastPercent || !g_currentIcon) {
        newIcon = g_iconRenderer.Render(percent);
        if (!newIcon) return false;
    }

    if (newIcon) g_trayIcon.hIcon = newIcon;
    if (!g_trayIcon.hIcon) {
        if (newIcon) DestroyIcon(newIcon);
        return false;
    }
    if (FAILED(StringCchCopyW(g_trayIcon.szTip, ARRAYSIZE(g_trayIcon.szTip), tip))) {
        if (newIcon) DestroyIcon(newIcon);
        return false;
    }

    const UINT action = g_trayIconAdded ? NIM_MODIFY : NIM_ADD;
    if (!Shell_NotifyIconW(action, &g_trayIcon)) {
        if (newIcon) DestroyIcon(newIcon);
        return false;
    }

    if (newIcon) {
        if (g_currentIcon) DestroyIcon(g_currentIcon);
        g_currentIcon = newIcon;
        g_lastPercent = percent;
    }
    g_trayIconAdded = true;
    return true;
}

static void ApplyTrayIconVersion()
{
    g_trayIcon.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &g_trayIcon);
}

// ---------------- 右键菜单 ----------------
static void ShowTrayMenu(HWND hWnd)
{
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING, kCmdOpenTaskMgr, L"打开任务管理器");
    AppendMenuW(menu, MF_STRING | (IsAutoStartEnabled() ? MF_CHECKED : MF_UNCHECKED),
                kCmdAutoStart, L"开机自启");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdExit, L"退出");

    POINT cursor = {};
    GetCursorPos(&cursor);
    SetForegroundWindow(hWnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN,
                   cursor.x, cursor.y, 0, hWnd, nullptr);
    PostMessageW(hWnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

// ---------------- 窗口过程 ----------------
static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    // explorer 重启后重建托盘图标（Win11 上 explorer 也会崩溃/重启）
    if (g_msgTaskbarCreated != 0 && msg == g_msgTaskbarCreated) {
        g_trayIconAdded = false;
        if (UpdateMemoryDisplay())
            ApplyTrayIconVersion();
        return 0;
    }

    switch (msg) {
    case WM_CREATE:
        g_trayIcon.cbSize           = sizeof(g_trayIcon);
        g_trayIcon.hWnd             = hWnd;
        g_trayIcon.uID              = kTrayIconId;
        g_trayIcon.uFlags           = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        g_trayIcon.uCallbackMessage = kTrayCallbackMessage;

        if (!UpdateMemoryDisplay()) {
            MessageBoxW(hWnd, L"无法创建托盘图标（内存查询失败）。",
                        kWindowTitle, MB_OK | MB_ICONERROR);
            return -1;
        }
        ApplyTrayIconVersion();

        if (!SetTimer(hWnd, kRefreshTimerId, kRefreshIntervalMs, nullptr)) {
            if (g_trayIconAdded) {
                Shell_NotifyIconW(NIM_DELETE, &g_trayIcon);
                g_trayIconAdded = false;
            }
            if (g_currentIcon) { DestroyIcon(g_currentIcon); g_currentIcon = nullptr; }
            MessageBoxW(hWnd, L"无法创建刷新定时器。",
                        kWindowTitle, MB_OK | MB_ICONERROR);
            return -1;
        }
        return 0;

    case WM_TIMER:
        if (wParam == kRefreshTimerId) {
            if (UpdateMemoryDisplay()) {
                g_timerFailCount = 0;
            } else if (++g_timerFailCount >= 3) {
                KillTimer(hWnd, kRefreshTimerId);
                MessageBoxW(hWnd, L"连续多次无法更新内存信息，程序将退出。",
                            kWindowTitle, MB_OK | MB_ICONERROR);
                PostMessageW(hWnd, WM_CLOSE, 0, 0);
            }
            return 0;
        }
        break;

    case kTrayCallbackMessage: {
        const UINT event = LOWORD(lParam);   // v4 下低位是事件
        if (event == WM_CONTEXTMENU || event == WM_RBUTTONUP) {
            ShowTrayMenu(hWnd);
        } else if (event == NIN_SELECT || event == NIN_KEYSELECT || event == WM_LBUTTONUP) {
            OpenTaskManager();
        }
        return 0;
    }

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case kCmdOpenTaskMgr: OpenTaskManager(); break;
        case kCmdAutoStart:   SetAutoStart(!IsAutoStartEnabled()); break;
        case kCmdExit:        DestroyWindow(hWnd); break;
        }
        return 0;

    case WM_CLOSE:
        DestroyWindow(hWnd);
        return 0;

    case WM_DESTROY:
        KillTimer(hWnd, kRefreshTimerId);
        if (g_trayIconAdded) {
            Shell_NotifyIconW(NIM_DELETE, &g_trayIcon);
            g_trayIconAdded = false;
        }
        if (g_currentIcon) { DestroyIcon(g_currentIcon); g_currentIcon = nullptr; }
        g_iconRenderer.Release();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// ---------------- 入口 ----------------
int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int)
{
    EnableDpiAwareness();

    // 单实例
    HANDLE mutex = CreateMutexW(nullptr, FALSE, kMutexName);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;
    }

    g_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSW wc = {};
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInstance;
    wc.lpszClassName = kWindowClassName;
    if (!RegisterClassW(&wc)) {
        MessageBoxW(nullptr, L"无法注册窗口类。", kWindowTitle, MB_OK | MB_ICONERROR);
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    // 用普通隐藏窗口（不用 HWND_MESSAGE），以便接收 TaskbarCreated 广播、
    // 并让 TrackPopupMenu 拥有可设置前台的 owner。
    HWND hWnd = CreateWindowExW(0, kWindowClassName, kWindowTitle, WS_POPUP,
                                0, 0, 0, 0, nullptr, nullptr, hInstance, nullptr);
    if (!hWnd) {
        MessageBoxW(nullptr, L"无法创建主窗口。", kWindowTitle, MB_OK | MB_ICONERROR);
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    MSG msg;
    int result;
    while ((result = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (mutex) CloseHandle(mutex);
    return result == -1 ? 1 : 0;
}

// 兼容 MinGW 或未定义 UNICODE 入口的情况
#ifdef UNICODE
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrev, LPSTR lpCmdLine, int nCmdShow)
{
    return wWinMain(hInstance, hPrev, GetCommandLineW(), nCmdShow);
}
#endif