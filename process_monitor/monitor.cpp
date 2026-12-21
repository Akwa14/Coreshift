// Блок 1: Process Monitor
#include "monitor.h"
#include "log.h"
#include <tlhelp32.h>

MonitorResult GetProcessList()
{
    MonitorResult result;   // status = Failure по умолчанию

    // 1. Снимок
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        LogError(L"Ошибка создания снимка процессов, код: " + std::to_wstring(GetLastError()));
        return result;
    }

    // 2. Первая запись. В живой Windows всегда есть хотя бы System,
    //    поэтому неудача здесь = поломка, а не "процессов нет"
    PROCESSENTRY32W entry;
    entry.dwSize = sizeof(entry);
    if (!Process32FirstW(snapshot, &entry))
    {
        DWORD err = GetLastError();   // читаем ДО CloseHandle
        CloseHandle(snapshot);
        LogError(L"Не удалось прочитать первую запись снимка, код: " + std::to_wstring(err));
        return result;                // неудача + пустой список
    }

    // 3. Цикл по записям
    do
    {
        ProcessInfo info;
        info.pid = entry.th32ProcessID;
        info.name = entry.szExeFile;
        info.parentPid = entry.th32ParentProcessID;
        result.processes.push_back(info);
    } while (Process32NextW(snapshot, &entry));

    // 4. Почему цикл закончился? ERROR_NO_MORE_FILES = нормальный конец списка
    DWORD err = GetLastError();
    CloseHandle(snapshot);

    if (err != ERROR_NO_MORE_FILES)
    {
        // Неполный список опаснее пустого: Service решит, что процесс закрылся
        LogError(L"Чтение списка прервалось, код: " + std::to_wstring(err));
        result.processes.clear();
        return result;
    }

    result.status = MonitorStatus::Success;
    return result;
}