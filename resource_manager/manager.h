#pragma once
#include <windows.h>
#include <string>

enum class PriorityMode { BelowNormal, Idle };

struct OptimizeResult {
    DWORD pid;
    std::wstring name;
    bool success;          // удалось прочитать и обработать процесс (память могла не сжаться)
    bool skipped;          // true = процесс защищён, мы его не трогали (это не ошибка)
    bool priorityChanged;  // приоритет реально понизили
    bool memoryTrimmed;    // память сжали
    DWORD originalPriority;              // осмыслено только если priorityChanged == true
    unsigned long long creationTime;     // осмыслено только если priorityChanged == true
    DWORD errorCode;       // может быть ненулевым даже при success == true (например, память не сжалась)
};

// Если не удалось получить время создания процесса, процесс НЕ трогаем:
// без времени создания нельзя безопасно откатить приоритет (PID мог достаться другому процессу).
OptimizeResult OptimizeProcess(DWORD pid, const std::wstring& name,
    PriorityMode mode = PriorityMode::BelowNormal,
    bool trimMemory = true);

// creationTime обязателен: по нему проверяем, что PID принадлежит тому же процессу.
bool RestoreProcess(DWORD pid, DWORD originalPriority,
    const std::wstring& name, unsigned long long creationTime);

bool IsProtectedProcess(DWORD pid, const std::wstring& name);