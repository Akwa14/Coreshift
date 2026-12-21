#include "manager.h"
#include "log.h"

#include <psapi.h>
#include <algorithm>
#include <set>
#include <string>

#pragma comment(lib, "psapi.lib")

// ---------- вспомогательные функции ----------

static std::wstring ToLower(std::wstring s)
{
    std::transform(s.begin(), s.end(), s.begin(),
        [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return s;
}

// Время создания процесса в «тиках» Windows. 0 = не удалось узнать.
static unsigned long long GetCreationTicks(HANDLE process)
{
    FILETIME creation, exitTime, kernel, user;
    if (!GetProcessTimes(process, &creation, &exitTime, &kernel, &user))
        return 0;

    ULARGE_INTEGER u;
    u.LowPart = creation.dwLowDateTime;
    u.HighPart = creation.dwHighDateTime;
    return u.QuadPart;
}

// Чем больше число, тем выше приоритет
static int PriorityRank(DWORD priorityClass)
{
    switch (priorityClass)
    {
    case IDLE_PRIORITY_CLASS:         return 0;
    case BELOW_NORMAL_PRIORITY_CLASS: return 1;
    case NORMAL_PRIORITY_CLASS:       return 2;
    case ABOVE_NORMAL_PRIORITY_CLASS: return 3;
    case HIGH_PRIORITY_CLASS:         return 4;
    case REALTIME_PRIORITY_CLASS:     return 5;
    default:                          return 2;
    }
}

// ---------- защита ----------

bool IsProtectedProcess(DWORD pid, const std::wstring& name)
{
    if (pid == 0 || pid == 4)
        return true;
    if (pid == GetCurrentProcessId())
        return true;

    static const std::set<std::wstring> protectedNames = {
        L"system", L"system idle process", L"registry", L"memory compression",
        L"secure system", L"smss.exe", L"csrss.exe", L"wininit.exe",
        L"services.exe", L"lsass.exe", L"winlogon.exe", L"svchost.exe",
        L"dwm.exe", L"fontdrvhost.exe", L"explorer.exe",
        L"audiodg.exe", L"sihost.exe", L"ctfmon.exe",
        L"coreshift.exe"
    };

    return protectedNames.count(ToLower(name)) > 0;
}

// ---------- основная работа ----------

OptimizeResult OptimizeProcess(DWORD pid,
    const std::wstring& name,
    PriorityMode mode,
    bool trimMemory)
{
    OptimizeResult result;
    result.pid = pid;
    result.name = name;

    if (IsProtectedProcess(pid, name))
    {
        result.skipped = true;
        LogProcessChanged(pid, name, L"пропущен (защищённый процесс)");
        return result;
    }

    HANDLE process = OpenProcess(
        PROCESS_QUERY_INFORMATION | PROCESS_SET_INFORMATION | PROCESS_SET_QUOTA,
        FALSE, pid);
    if (process == nullptr)
    {
        result.errorCode = GetLastError();
        LogWarning(L"Не удалось открыть процесс " + name + L" (PID " +
            std::to_wstring(pid) + L"), код ошибки " + std::to_wstring(result.errorCode));
        return result;
    }

    // Запоминаем, как процесс выглядел до нас
    unsigned long long created = GetCreationTicks(process);
    DWORD original = GetPriorityClass(process);
    if (original == 0)
    {
        result.errorCode = GetLastError();
        LogWarning(L"Не удалось прочитать приоритет процесса " + name + L" (PID " +
            std::to_wstring(pid) + L")");
        CloseHandle(process);
        return result;
    }

    // 1. Приоритет: только понижаем, никогда не повышаем
    DWORD target = (mode == PriorityMode::Idle)
        ? IDLE_PRIORITY_CLASS
        : BELOW_NORMAL_PRIORITY_CLASS;

    if (PriorityRank(original) > PriorityRank(target))
    {
        if (SetPriorityClass(process, target))
        {
            result.priorityChanged = true;
            result.originalPriority = original;
            result.creationTime = created;
            LogProcessChanged(pid, name, L"приоритет снижен");
        }
        else
        {
            result.errorCode = GetLastError();
            LogWarning(L"Не удалось снизить приоритет процесса " + name + L" (PID " +
                std::to_wstring(pid) + L"), код ошибки " + std::to_wstring(result.errorCode));
        }
    }

    // 2. Память
    if (trimMemory)
    {
        if (EmptyWorkingSet(process))
        {
            result.memoryTrimmed = true;
            LogProcessChanged(pid, name, L"память сжата");
        }
        else
        {
            DWORD err = GetLastError();
            if (result.errorCode == 0)
                result.errorCode = err;
            LogWarning(L"Не удалось сжать память процесса " + name + L" (PID " +
                std::to_wstring(pid) + L"), код ошибки " + std::to_wstring(err));
        }
    }

    CloseHandle(process);
    result.success = result.priorityChanged || result.memoryTrimmed;
    return result;
}

// ---------- откат ----------

bool RestoreProcess(DWORD pid,
    DWORD originalPriority,
    const std::wstring& name,
    unsigned long long creationTime)
{
    if (originalPriority == 0)
    {
        LogWarning(L"Откат процесса " + name + L" (PID " + std::to_wstring(pid) +
            L") не выполнен: неизвестен исходный приоритет");
        return false;
    }

    if (creationTime == 0)
    {
        LogWarning(L"Откат процесса " + name + L" (PID " + std::to_wstring(pid) +
            L") не выполнен: неизвестно время создания процесса");
        return false;
    }

    HANDLE process = OpenProcess(
        PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_INFORMATION, FALSE, pid);
    if (process == nullptr)
    {
        LogWarning(L"Откат процесса " + name + L" (PID " + std::to_wstring(pid) +
            L") не выполнен: процесс не открылся, код ошибки " +
            std::to_wstring(GetLastError()));
        return false;
    }

    // Защита от повтора PID: это тот же самый процесс?
    unsigned long long now = GetCreationTicks(process);
    if (now == 0 || now != creationTime)
    {
        LogWarning(L"Откат PID " + std::to_wstring(pid) +
            L" пропущен: это уже другой процесс (время создания не совпало)");
        CloseHandle(process);
        return false;
    }

    bool ok = SetPriorityClass(process, originalPriority) != FALSE;
    DWORD err = ok ? 0 : GetLastError();
    CloseHandle(process);

    if (ok)
    {
        LogProcessChanged(pid, name, L"приоритет восстановлен");
        return true;
    }

    LogWarning(L"Не удалось восстановить приоритет процесса " + name + L" (PID " +
        std::to_wstring(pid) + L"), код ошибки " + std::to_wstring(err));
    return false;
}