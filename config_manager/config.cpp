//Блок 4: Config Manager
#include "config.h"
#include "../app_logger/log.h"

#include <windows.h>
#include <fstream>
#include <string>

namespace {

    std::wstring Utf8ToWide(const std::string& s) {
        if (s.empty()) return L"";
        int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
        if (n <= 0) return L"";
        std::wstring w(n, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
        return w;
    }

    std::string Trim(const std::string& s) {
        const char* ws = " \t\r\n";
        size_t b = s.find_first_not_of(ws);
        if (b == std::string::npos) return "";
        size_t e = s.find_last_not_of(ws);
        return s.substr(b, e - b + 1);
    }

    std::string ToLowerAscii(std::string s) {
        for (char& c : s) {
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        }
        return s;
    }

    void FillDefaults(Config& cfg) {
        cfg.heavyApps = { L"cs2.exe", L"valorant.exe", L"GTA5.exe",
                          L"eldenring.exe", L"Cyberpunk2077.exe" };
        cfg.backgroundApps = { L"discord.exe", L"chrome.exe", L"telegram.exe",
                               L"msedge.exe", L"spotify.exe" };
        cfg.trimMemory = true;
        cfg.useIdlePriority = false;
        cfg.pollIntervalMs = 2000;
    }

    bool WriteDefaultFile(const std::wstring& path) {
        std::ofstream f(path);
        if (!f.is_open()) return false;
        f << "# Coreshift config. Lines starting with # are comments.\n"
            "# heavy = program that triggers optimization (can be repeated)\n"
            "# background = program that will be slowed down while a heavy one runs\n"
            "# priority = belownormal or idle\n"
            "# interval_ms = how often to check processes (500..60000)\n"
            "# Restart Coreshift after editing this file.\n"
            "\n"
            "heavy = cs2.exe\n"
            "heavy = valorant.exe\n"
            "heavy = GTA5.exe\n"
            "heavy = eldenring.exe\n"
            "heavy = Cyberpunk2077.exe\n"
            "\n"
            "background = discord.exe\n"
            "background = chrome.exe\n"
            "background = telegram.exe\n"
            "background = msedge.exe\n"
            "background = spotify.exe\n"
            "\n"
            "trim_memory = 1\n"
            "priority = belownormal\n"
            "interval_ms = 2000\n";
        return true;
    }

} // namespace

std::wstring GetAppDirectory() {
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf, n);
    size_t pos = p.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return L"";
    return p.substr(0, pos + 1);
}

bool ConfigLoad(Config& cfg) {
    cfg = Config();
    const std::wstring path = GetAppDirectory() + L"config.txt";

    std::ifstream f(path);
    if (!f.is_open()) {
        FillDefaults(cfg);
        if (WriteDefaultFile(path)) {
            LogInfo(L"Конфиг не найден, создан файл по умолчанию: " + path);
        }
        else {
            LogWarning(L"Конфиг не найден и не удалось создать файл, использую значения по умолчанию");
        }
        return false;
    }

    std::string line;
    bool first = true;
    while (std::getline(f, line)) {
        if (first) {
            first = false;
            // убираем BOM, если файл сохранён с ним
            if (line.size() >= 3 && (unsigned char)line[0] == 0xEF &&
                (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF) {
                line.erase(0, 3);
            }
        }
        line = Trim(line);
        if (line.empty() || line[0] == '#') continue;

        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            LogWarning(L"Конфиг: строка без '=' пропущена: " + Utf8ToWide(line));
            continue;
        }
        std::string key = ToLowerAscii(Trim(line.substr(0, eq)));
        std::string value = Trim(line.substr(eq + 1));

        if (key == "heavy") {
            if (!value.empty()) cfg.heavyApps.push_back(Utf8ToWide(value));
        }
        else if (key == "background") {
            if (!value.empty()) cfg.backgroundApps.push_back(Utf8ToWide(value));
        }
        else if (key == "trim_memory") {
            std::string v = ToLowerAscii(value);
            cfg.trimMemory = (v == "1" || v == "true" || v == "yes");
        }
        else if (key == "priority") {
            std::string v = ToLowerAscii(value);
            if (v == "idle") cfg.useIdlePriority = true;
            else if (v == "belownormal") cfg.useIdlePriority = false;
            else LogWarning(L"Конфиг: неизвестный priority: " + Utf8ToWide(value));
        }
        else if (key == "interval_ms") {
            try {
                unsigned long v = std::stoul(value);
                if (v < 500) v = 500;
                if (v > 60000) v = 60000;
                cfg.pollIntervalMs = (unsigned int)v;
            }
            catch (...) {
                LogWarning(L"Конфиг: некорректный interval_ms: " + Utf8ToWide(value));
            }
        }
        else {
            LogWarning(L"Конфиг: неизвестный ключ: " + Utf8ToWide(key));
        }
    }

    if (cfg.heavyApps.empty()) {
        LogWarning(L"В конфиге нет ни одной heavy-программы, оптимизация не сработает");
    }
    LogInfo(L"Конфиг загружен: heavy=" + std::to_wstring(cfg.heavyApps.size()) +
        L", background=" + std::to_wstring(cfg.backgroundApps.size()));
    return true;
}