#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <iostream>
#include <string>

#include "log.h"
#include "monitor.h"
#include "manager.h"

int main()
{
    // Настройка консоли: один раз и до первого вывода в wcout
    _setmode(_fileno(stdout), _O_U16TEXT);

    LogInit();   // coreshift.log рядом с .exe, вывод в консоль включён

    // 1. Получаем список процессов
    MonitorResult list = GetProcessList();
    if (list.status != MonitorStatus::Success)
    {
        std::wcout << L"Не удалось получить список процессов." << std::endl;
        return 1;
    }

    // 2. Ищем Notepad.exe (регистр не важен)
    DWORD notepadPid = 0;
    for (const auto& p : list.processes)
    {
        if (_wcsicmp(p.name.c_str(), L"Notepad.exe") == 0)
        {
            notepadPid = p.pid;
            break;
        }
    }

    if (notepadPid == 0)
    {
        std::wcout << L"Открой Блокнот и запусти тест снова." << std::endl;
        return 1;
    }

    // 3. Оптимизируем Блокнот.
    //    BelowNormal -> в Диспетчере будет "Ниже среднего"
    //    Idle        -> в Диспетчере будет "Низкий"
    OptimizeResult r = OptimizeProcess(notepadPid, L"Notepad.exe",
        PriorityMode::BelowNormal, true);

    std::wcout << L"PID " << r.pid
        << L" | приоритет изменён: " << r.priorityChanged
        << L" | память сжата: " << r.memoryTrimmed
        << L" | был приоритет: " << r.originalPriority << std::endl;

    std::wcout << L"Проверь Диспетчер задач (Подробности -> Базовый приоритет): должно быть \"Ниже среднего\"." << std::endl;
    std::wcout << L"Нажми Enter, чтобы вернуть всё назад..." << std::endl;
    std::wcin.get();

    // 4. Откат только если приоритет реально меняли
    if (r.priorityChanged)
    {
        bool restored = RestoreProcess(r.pid, r.originalPriority, L"Notepad.exe", r.creationTime);
        std::wcout << (restored ? L"Восстановлено (в Диспетчере снова \"Обычный\")."
            : L"НЕ восстановлено, смотри лог.") << std::endl;
    }
    else
    {
        std::wcout << L"Приоритет не менялся, откат не нужен. Закрой Блокнот, открой новый и повтори тест." << std::endl;
    }

    // 5. Проверка защиты: процесс System (PID 4) трогать нельзя
    OptimizeResult sys = OptimizeProcess(4, L"System");
    std::wcout << L"System пропущен: " << sys.skipped << std::endl;

    std::wcout << L"Тест окончен. Нажми Enter." << std::endl;
    std::wcin.get();
    return 0;
}