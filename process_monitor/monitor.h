#pragma once
#include <string>
#include <vector>
#include <windows.h>

enum class MonitorStatus
{
    Success,
    Failure
};

struct ProcessInfo
{
    DWORD pid;           // уникален, пока процесс жив
    std::wstring name;   // имя файла, регистр не меняем
    DWORD parentPid;     // PID родителя
};

struct MonitorResult
{
    MonitorStatus status = MonitorStatus::Failure;
    std::vector<ProcessInfo> processes;   // пустой при ошибке
};

// Вход: ничего. Выход: статус + список процессов.
MonitorResult GetProcessList();