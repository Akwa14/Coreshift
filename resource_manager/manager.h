#pragma once
#include <string>
#include <windows.h>

// Блок 3: Resource Manager
// Снижает приоритет и сжимает память ОДНОГО процесса, умеет откатить приоритет.
// Какие процессы трогать, решает Classifier. Здесь только страховка от защищённых.

// Насколько сильно снижаем приоритет
enum class PriorityMode
{
    BelowNormal,   // ниже обычного (мягко)
    Idle           // низкий (сильно)
};

// Результат работы с ОДНИМ процессом
//
// ДОГОВОРЁННОСТИ ДЛЯ STATE MANAGER:
// 1. originalPriority и creationTime осмысленны ТОЛЬКО если priorityChanged == true.
//    Сохранять и откатывать нужно только в этом случае.
// 2. errorCode может быть ненулевым даже при success == true
//    (например, приоритет снизили, а память сжать не удалось).
// 3. skipped == true означает, что процесс защищён и его не трогали.
struct OptimizeResult
{
    DWORD pid = 0;
    std::wstring name;
    bool success = false;            // удалось ли хоть что-то изменить
    bool skipped = false;            // процесс защищён, не трогали
    bool priorityChanged = false;
    bool memoryTrimmed = false;
    DWORD originalPriority = 0;      // что было ДО нас (сохранит State Manager)
    unsigned long long creationTime = 0; // время создания процесса, защита от повтора PID
    DWORD errorCode = 0;             // код ошибки Windows (0 = нет ошибки)
};

// Снизить приоритет и сжать память процесса
OptimizeResult OptimizeProcess(DWORD pid,
    const std::wstring& name,
    PriorityMode mode = PriorityMode::BelowNormal,
    bool trimMemory = true);

// Вернуть процессу исходный приоритет (true = удалось).
// creationTime берётся из OptimizeResult. Если он 0 или не совпал с текущим,
// откат НЕ выполняется (возможно, PID уже занял другой процесс).
bool RestoreProcess(DWORD pid,
    DWORD originalPriority,
    const std::wstring& name,
    unsigned long long creationTime = 0);

// Страховка: нельзя ли трогать этот процесс
bool IsProtectedProcess(DWORD pid, const std::wstring& name);