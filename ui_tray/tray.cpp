// Блок 7: UI / Tray Icon
#include "tray.h"

#include <windows.h>
#include <shellapi.h>
#include <string>

#include "../config_manager/config.h"
#include "../app_logger/log.h"

namespace {

    const UINT WM_TRAYICON = WM_APP + 1;
    enum { CMD_OPEN_LOG = 1001, CMD_OPEN_CONFIG = 1002, CMD_EXIT = 1003 };

    HWND g_hwnd = nullptr;
    NOTIFYICONDATAW g_nid = {};

    void OpenInNotepad(const std::wstring& path) {
        std::wstring args = L"\"" + path + L"\"";
        ShellExecuteW(nullptr, L"open", L"notepad.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    }

    void ShowMenu(HWND hwnd) {
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, CMD_OPEN_LOG, L"Открыть лог");
        AppendMenuW(menu, MF_STRING, CMD_OPEN_CONFIG, L"Открыть конфиг");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, CMD_EXIT, L"Выход");

        POINT pt;
        GetCursorPos(&pt);
        SetForegroundWindow(hwnd);   // без этого меню не закрывается кликом мимо
        TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
        PostMessageW(hwnd, WM_NULL, 0, 0);
        DestroyMenu(menu);
    }

    LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        switch (msg) {
        case WM_TRAYICON:
            if (lParam == WM_RBUTTONUP || lParam == WM_LBUTTONUP) ShowMenu(hwnd);
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
            case CMD_OPEN_LOG:    OpenInNotepad(GetAppDirectory() + L"coreshift.log"); break;
            case CMD_OPEN_CONFIG: OpenInNotepad(GetAppDirectory() + L"config.txt"); break;
            case CMD_EXIT:        DestroyWindow(hwnd); break;
            }
            return 0;
        case WM_DESTROY:
            Shell_NotifyIconW(NIM_DELETE, &g_nid);
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

} // namespace

bool TrayRun() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    const wchar_t* className = L"CoreshiftTrayWindow";

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = className;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        LogError(L"Трей: не удалось зарегистрировать окно, код " + std::to_wstring(GetLastError()));
        return false;
    }

    g_hwnd = CreateWindowExW(0, className, L"Coreshift", 0, 0, 0, 0, 0,
        nullptr, nullptr, hInst, nullptr);
    if (!g_hwnd) {
        LogError(L"Трей: не удалось создать окно, код " + std::to_wstring(GetLastError()));
        return false;
    }

    g_nid = {};
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(g_nid.szTip, L"Coreshift");

    if (!Shell_NotifyIconW(NIM_ADD, &g_nid)) {
        LogError(L"Трей: не удалось добавить иконку");
        DestroyWindow(g_hwnd);
        g_hwnd = nullptr;
        return false;
    }

    LogInfo(L"Иконка в трее создана");

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_hwnd = nullptr;
    return true;
}

void TrayRequestExit() {
    HWND h = g_hwnd;
    if (h) PostMessageW(h, WM_CLOSE, 0, 0);
}