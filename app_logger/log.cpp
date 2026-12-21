// Блок 8: Logger

#include "log.h"
#include <windows.h>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <mutex>

namespace
{
    std::mutex g_mutex;               // защита от одновременной записи из разных потоков
    std::wstring g_path;
    size_t g_maxSize = 1024 * 1024;
    bool g_echo = true;
    bool g_initialized = false;

    // Путь по умолчанию: папка с .exe + coreshift.log
    std::wstring DefaultPath()
    {
        wchar_t buf[MAX_PATH];
        DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::wstring path(buf, len);
        size_t pos = path.find_last_of(L"\\/");
        path = (pos == std::wstring::npos) ? L"" : path.substr(0, pos + 1);
        return path + L"coreshift.log";
    }

    // wstring -> UTF-8 (в таком виде пишем в файл, чтобы кириллица читалась)
    std::string ToUtf8(const std::wstring& w)
    {
        if (w.empty()) return std::string();
        int size = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(),
            nullptr, 0, nullptr, nullptr);
        std::string s(size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(),
            &s[0], size, nullptr, nullptr);
        return s;
    }

    // Текущее время: 2026-12-17 20:10:05
    std::wstring Timestamp()
    {
        SYSTEMTIME st;
        GetLocalTime(&st);
        wchar_t buf[32];
        swprintf_s(buf, L"%04d-%02d-%02d %02d:%02d:%02d",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        return buf;
    }

    const wchar_t* LevelName(LogLevel level)
    {
        switch (level)
        {
        case LogLevel::Info:    return L"INFO ";
        case LogLevel::Warning: return L"WARN ";
        default:                return L"ERROR";
        }
    }

    // Размер файла (0, если файла нет)
    ULONGLONG FileSize(const std::wstring& path)
    {
        WIN32_FILE_ATTRIBUTE_DATA data;
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
            return 0;
        return (static_cast<ULONGLONG>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    }

    // Ротация: если файл слишком большой, переименовываем в .1
    // (старый .1 заменяется). Так лог не растёт бесконечно.
    void RotateIfNeeded()
    {
        if (FileSize(g_path) < g_maxSize) return;
        std::wstring oldPath = g_path + L".1";
        MoveFileExW(g_path.c_str(), oldPath.c_str(), MOVEFILE_REPLACE_EXISTING);
    }

    // Вызывать только под захваченным мьютексом
    void EnsureInit()
    {
        if (g_initialized) return;
        g_path = DefaultPath();
        g_initialized = true;
    }
}

void LogInit(const std::wstring& filePath, size_t maxFileSize, bool echoConsole)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_path = filePath.empty() ? DefaultPath() : filePath;
    g_maxSize = maxFileSize;
    g_echo = echoConsole;
    g_initialized = true;
}

void LogMessage(LogLevel level, const std::wstring& message)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    EnsureInit();

    std::wstring line = L"[" + Timestamp() + L"] [" + LevelName(level) + L"] " + message;

    RotateIfNeeded();

    bool newFile = (FileSize(g_path) == 0);
    std::ofstream file(g_path.c_str(), std::ios::binary | std::ios::app);
    if (file.is_open())
    {
        if (newFile)
            file << "\xEF\xBB\xBF";            // UTF-8 BOM, чтобы Блокнот понял кодировку
        file << ToUtf8(line) << "\r\n";
    }
    // Если файл не открылся, логгер не должен ронять программу: просто молчим

    if (g_echo)
        std::wcout << line << std::endl;
}

void LogInfo(const std::wstring& message) { LogMessage(LogLevel::Info, message); }
void LogWarning(const std::wstring& message) { LogMessage(LogLevel::Warning, message); }
void LogError(const std::wstring& message) { LogMessage(LogLevel::Error, message); }

void LogProcessChanged(unsigned long pid, const std::wstring& name, const std::wstring& action)
{
    LogInfo(L"Процесс " + name + L" (PID " + std::to_wstring(pid) + L"): " + action);
}

void LogOptimizationStarted(const std::wstring& heavyApp)
{
    LogInfo(L"Оптимизация ВКЛЮЧЕНА. Тяжёлая программа: " + heavyApp);
}

void LogOptimizationStopped(const std::wstring& heavyApp)
{
    LogInfo(L"Оптимизация ВЫКЛЮЧЕНА. Закрыта программа: " + heavyApp);
}