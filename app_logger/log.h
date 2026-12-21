#pragma once
#include <string>

// Блок 8: Logger (запись событий в файл)
//
// ОТВЕТСТВЕННОСТЬ ЗА КОНСОЛЬ:
// Логгер НЕ вызывает _setmode и вообще ничего не настраивает.
// Вызов _setmode(_fileno(stdout), _O_U16TEXT) делается один раз в main(),
// до первого вывода в wcout.
// Любой другой cout/printf в программе тоже должен быть согласован с этой настройкой.
// В финальной версии без консоли (Tray) лог запускается с echoConsole = false.

enum class LogLevel
{
    Info,      // обычное событие
    Warning,   // подозрительная ситуация, но программа работает
    Error      // ошибка
};

// Необязательная настройка. Если не вызывать, лог создастся рядом с .exe
//   filePath    - путь к файлу ("" = coreshift.log рядом с .exe)
//   maxFileSize - при каком размере (в байтах) начинать новый файл
//   echoConsole - дублировать ли сообщения в консоль (для отладки)
void LogInit(const std::wstring& filePath = L"",
    size_t maxFileSize = 1024 * 1024,
    bool echoConsole = true);

// Основная функция
void LogMessage(LogLevel level, const std::wstring& message);

// Короткие обёртки
void LogInfo(const std::wstring& message);
void LogWarning(const std::wstring& message);
void LogError(const std::wstring& message);

// Готовые события под нашу программу
void LogProcessChanged(unsigned long pid, const std::wstring& name, const std::wstring& action);
void LogOptimizationStarted(const std::wstring& heavyApp);
void LogOptimizationStopped(const std::wstring& heavyApp);