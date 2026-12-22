#include "manager.h"
#include "../app_logger/log.h"

#include <windows.h>
#include <psapi.h>
#include <cwctype>
#include <string>

#pragma comment(lib, "psapi.lib")

namespace {

    const wchar_t* const kProtectedNames[] = {
        L"system", L"system idle process", L"registry", L"memory compression",
        L"secure system", L"smss.exe", L"csrss.exe", L"wininit.exe", L"services.exe",
        L"lsass.exe", L"winlogon.exe", L"svchost.exe", L"dwm.exe", L"fontdrvhost.exe",
        L"explorer.exe", L"audiodg.exe", L"sihost.exe", L"ctfmon.exe", L"coreshift.exe"
    };

    std::wstring ToLower(const std::wstring& s) {
        std::wstring r = s;
        for (auto& c : r) c = (wchar_t)towlower(c);
        return r;
    }

    // Время создания процесса в тиках FILETIME. 0 = не удалось получить.
    unsigned long long GetCreationTicks(HANDLE h) {
        FILETIME created, exited, kernel, user;
        if (!GetProcessTimes(h, &created, &exited, &kernel, &user)) return 0;
        ULARGE_INTEGER u;
        u.LowPart = created.dwLowDateTime;
        u.HighPart = created.dwHighDateTime;
        return u.QuadPart;
    }

    // Чем больше число, тем выше приоритет. 0 = неизвестный класс.
    int PriorityRank(DWORD c) {
        switch (c) {
        case IDLE_PRIORITY_CLASS:         return 1;
        case BELOW_NORMAL_PRIORITY_CLASS: return 2;
        case NORMAL_PRIORITY_CLASS:       return 3;
        case ABOVE_NORMAL_PRIORITY_CLASS: return 4;
        case HIGH_PRIORITY_CLASS:         return 5;
        case REALTIME_PRIORITY_CLASS:     return 6;
        default:                          return 0;
        }
    }

    std::wstring Desc(DWORD pid, const std::wstring& name) {
        return name + L" (PID " + std::to_wstring(pid) + L")";
    }

} // namespace

bool IsProtectedProcess(DWORD pid, const std::wstring& name) {
    if (pid == 0 || pid == 4) return true;
    if (pid == GetCurrentProcessId()) return true;
    const std::wstring lower = ToLower(name);
    for (const wchar_t* p : kProtectedNames) {
        if (lower == p) return true;
    }
    return false;
}

OptimizeResult OptimizeProcess(DWORD pid, const std::wstring& name,
    PriorityMode mode, bool trimMemory) {
    OptimizeResult result = {};
    result.pid = pid;
    result.name = name;

    if (IsProtectedProcess(pid, name)) {
        result.skipped = true;
        LogInfo(L"Защищённый процесс пропущен: " + Desc(pid, name));
        return result;
    }

    HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_SET_INFORMATION | PROCESS_SET_QUOTA,
        FALSE, pid);
    if (!h) {
        result.errorCode = GetLastError();
        LogWarning(L"Процесс не открылся: " + Desc(pid, name) +
            L", код " + std::to_wstring(result.errorCode));
        return result;
    }

    // Без времени создания откат невозможен, поэтому процесс не трогаем.
    const unsigned long long created = GetCreationTicks(h);
    if (created == 0) {
        result.errorCode = GetLastError();
        LogWarning(L"Не удалось получить время создания процесса, пропускаю: " + Desc(pid, name) +
            L", код " + std::to_wstring(result.errorCode));
        CloseHandle(h);
        return result;
    }

    const DWORD current = GetPriorityClass(h);
    if (current == 0) {
        result.errorCode = GetLastError();
        LogWarning(L"Не удалось прочитать приоритет: " + Desc(pid, name) +
            L", код " + std::to_wstring(result.errorCode));
        CloseHandle(h);
        return result;
    }

    result.success = true;

    const DWORD target = (mode == PriorityMode::Idle) ? IDLE_PRIORITY_CLASS
        : BELOW_NORMAL_PRIORITY_CLASS;

    // Приоритет только понижаем, никогда не повышаем.
    if (PriorityRank(current) > PriorityRank(target)) {
        if (SetPriorityClass(h, target)) {
            result.priorityChanged = true;
            result.originalPriority = current;
            result.creationTime = created;
            LogProcessChanged(pid, name, L"приоритет понижен");
        }
        else {
            result.success = false;
            result.errorCode = GetLastError();
            LogWarning(L"Не удалось понизить приоритет: " + Desc(pid, name) +
                L", код " + std::to_wstring(result.errorCode));
        }
    }
    else {
        LogInfo(L"Приоритет уже низкий, не меняю: " + Desc(pid, name));
    }

    if (trimMemory) {
        if (EmptyWorkingSet(h)) {
            result.memoryTrimmed = true;
            LogProcessChanged(pid, name, L"память сжата");
        }
        else {
            result.errorCode = GetLastError();
            LogWarning(L"Не удалось сжать память: " + Desc(pid, name) +
                L", код " + std::to_wstring(result.errorCode));
        }
    }

    CloseHandle(h);
    return result;
}

bool RestoreProcess(DWORD pid, DWORD originalPriority,
    const std::wstring& name, unsigned long long creationTime) {
    if (originalPriority == 0 || creationTime == 0) {
        LogWarning(L"Откат невозможен, нет исходных данных: " + Desc(pid, name));
        return false;
    }

    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_INFORMATION,
        FALSE, pid);
    if (!h) {
        LogWarning(L"Откат: процесс не открылся (возможно, уже закрыт): " + Desc(pid, name) +
            L", код " + std::to_wstring(GetLastError()));
        return false;
    }

    // Проверяем, что PID принадлежит тому же процессу, а не новому с таким же номером.
    if (GetCreationTicks(h) != creationTime) {
        LogWarning(L"Откат пропущен: PID теперь у другого процесса: " + Desc(pid, name));
        CloseHandle(h);
        return false;
    }

    bool ok = SetPriorityClass(h, originalPriority) != FALSE;
    if (ok) {
        LogProcessChanged(pid, name, L"приоритет восстановлен");
    }
    else {
        LogWarning(L"Не удалось восстановить приоритет: " + Desc(pid, name) +
            L", код " + std::to_wstring(GetLastError()));
    }
    CloseHandle(h);
    return ok;
}