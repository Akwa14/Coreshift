#pragma once
#include <string>
#include <vector>

struct Config {
    std::vector<std::wstring> heavyApps;       // тяжёлые программы (игры)
    std::vector<std::wstring> backgroundApps;  // фоновые программы, которые притормаживаем
    bool trimMemory = true;                    // сжимать ли память
    bool useIdlePriority = false;              // false = Ниже среднего, true = Низкий
    unsigned int pollIntervalMs = 2000;        // как часто проверять процессы
};

// Папка, где лежит .exe (с обратным слэшем в конце).
std::wstring GetAppDirectory();

// Загружает config.txt рядом с .exe. Если файла нет, создаёт его со значениями
// по умолчанию. Возвращает true, если конфиг прочитан из файла.
bool ConfigLoad(Config& cfg);
