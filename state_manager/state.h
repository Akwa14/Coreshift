#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "../process_monitor/monitor.h"
#include "../resource_manager/manager.h"

struct StateEntry {
    DWORD pid;
    std::wstring name;
    DWORD originalPriority;
    unsigned long long creationTime;
    bool restorable;   // true = приоритет меняли, при откате нужно вернуть
};

// Запоминает результат обработки процесса (даже если он был пропущен или с ошибкой,
// чтобы не пробовать его повторно в этой сессии).
void StateRecord(const OptimizeResult& r);

// Уже обрабатывали этот PID?
bool StateHas(DWORD pid);

// Все процессы, которым нужен откат.
std::vector<StateEntry> StateGetRestorable();

// Удаляет записи о процессах, которых уже нет в системе.
void StateCleanup(const std::vector<ProcessInfo>& alive);

void StateClear();
