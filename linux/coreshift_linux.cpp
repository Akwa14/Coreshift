// Coreshift: консольная версия для Linux.
// Сборка: g++ -std=c++17 -O2 -pthread -o build_linux/coreshift linux/coreshift_linux.cpp
// Запуск: sudo ./build_linux/coreshift

#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

// ============================================================
// Общие помощники
// ============================================================

static std::string ToLower(std::string s) {
    for (auto& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string Trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

static bool IsNumber(const char* s) {
    if (!s || !*s) return false;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9') return false;
    }
    return true;
}

static std::string ExeDir() {
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return "./";
    buf[n] = '\0';
    std::string s(buf);
    size_t pos = s.find_last_of('/');
    if (pos == std::string::npos) return "./";
    return s.substr(0, pos + 1);
}

// ============================================================
// Блок 8. Logger
// ============================================================

static std::mutex g_logMutex;
static std::string g_logPath;

static std::string Timestamp() {
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    char b[32];
    strftime(b, sizeof(b), "%Y-%m-%d %H:%M:%S", &tmv);
    return b;
}

static void LogWrite(const char* level, const std::string& text) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    std::string line = "[" + Timestamp() + "] [" + level + "] " + text;
    std::cout << line << std::endl;

    if (!g_logPath.empty()) {
        struct stat st;
        if (stat(g_logPath.c_str(), &st) == 0 && st.st_size > 1024 * 1024) {
            rename(g_logPath.c_str(), (g_logPath + ".1").c_str());
        }
        std::ofstream f(g_logPath, std::ios::app);
        if (f) f << line << "\n";
    }
}

static void LogInit() { g_logPath = ExeDir() + "coreshift.log"; }
static void LogInfo(const std::string& t) { LogWrite("INFO ", t); }
static void LogWarning(const std::string& t) { LogWrite("WARN ", t); }
static void LogError(const std::string& t) { LogWrite("ERROR", t); }

// ============================================================
// Блок 1. Process Monitor (через /proc)
// ============================================================

struct ProcInfo {
    int pid = 0;
    std::string name;
    int ppid = 0;
    unsigned long long startTime = 0;
};

struct MonitorResult {
    bool ok = false;
    std::vector<ProcInfo> processes;
};

static bool ReadStat(int pid, ProcInfo& out) {
    std::ifstream f("/proc/" + std::to_string(pid) + "/stat");
    if (!f) return false;
    std::string line;
    std::getline(f, line);

    size_t open = line.find('(');
    size_t close = line.rfind(')');
    if (open == std::string::npos || close == std::string::npos || close < open) return false;

    out.pid = pid;
    out.name = line.substr(open + 1, close - open - 1);

    std::istringstream rest(line.substr(close + 1));
    std::string state;
    int ppid = 0;
    rest >> state >> ppid;

    // Поля 5..21 пропускаем (17 штук), поле 22 это время старта.
    std::string skip;
    for (int i = 0; i < 17; ++i) rest >> skip;
    unsigned long long start = 0;
    rest >> start;
    if (rest.fail()) return false;

    out.ppid = ppid;
    out.startTime = start;
    return true;
}

static MonitorResult GetProcessList() {
    MonitorResult res;
    DIR* d = opendir("/proc");
    if (!d) return res;

    while (dirent* e = readdir(d)) {
        if (!IsNumber(e->d_name)) continue;
        int pid = atoi(e->d_name);
        ProcInfo p;
        if (ReadStat(pid, p)) res.processes.push_back(p);
    }
    closedir(d);
    res.ok = true;
    return res;
}

static std::vector<int> ListThreads(int pid) {
    std::vector<int> tids;
    DIR* d = opendir(("/proc/" + std::to_string(pid) + "/task").c_str());
    if (!d) return tids;
    while (dirent* e = readdir(d)) {
        if (IsNumber(e->d_name)) tids.push_back(atoi(e->d_name));
    }
    closedir(d);
    return tids;
}

static bool SameProcess(int pid, unsigned long long startTime) {
    ProcInfo p;
    if (!ReadStat(pid, p)) return false;
    return p.startTime == startTime;
}

// ============================================================
// Блок 2. Config
// ============================================================

struct Config {
    std::vector<std::string> heavyApps;
    std::vector<std::string> backgroundApps;
    bool useIdlePriority = false;
    unsigned int pollIntervalMs = 2000;
};

static const char* kDefaultConfig =
    "# Coreshift (Linux): настройки\n"
    "# Имена процессов как в команде: ps -e -o comm\n"
    "# Сравнение без учёта регистра, по первым 15 символам.\n"
    "# Комментарии пишутся отдельной строкой.\n"
    "heavy = steam, blender, gimp\n"
    "background = firefox, chrome, discord, telegram-deskto\n"
    "priority = belownormal\n"
    "interval_ms = 2000\n";

static std::vector<std::string> SplitList(const std::string& value) {
    std::vector<std::string> result;
    std::stringstream ss(value);
    std::string item;
    while (std::getline(ss, item, ',')) {
        item = Trim(item);
        if (!item.empty()) result.push_back(item);
    }
    return result;
}

static void ParseConfigText(const std::string& rawText, Config& cfg) {
    std::string text = rawText;
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }

    std::stringstream lines(text);
    std::string line;
    cfg.heavyApps.clear();
    cfg.backgroundApps.clear();

    while (std::getline(lines, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == '#') continue;

        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            LogWarning("Конфиг: строка без '=' пропущена: " + line);
            continue;
        }
        std::string key = ToLower(Trim(line.substr(0, eq)));
        std::string value = Trim(line.substr(eq + 1));

        if (key == "heavy") {
            cfg.heavyApps = SplitList(value);
        } else if (key == "background") {
            cfg.backgroundApps = SplitList(value);
        } else if (key == "priority") {
            std::string v = ToLower(value);
            if (v == "idle") cfg.useIdlePriority = true;
            else if (v == "belownormal") cfg.useIdlePriority = false;
            else {
                LogWarning("Конфиг: неизвестный priority '" + value + "', используется belownormal");
                cfg.useIdlePriority = false;
            }
        } else if (key == "interval_ms") {
            char* end = nullptr;
            unsigned long v = strtoul(value.c_str(), &end, 10);
            if (end == value.c_str()) {
                LogWarning("Конфиг: interval_ms не число, используется 2000");
                cfg.pollIntervalMs = 2000;
            } else if (v < 500) {
                cfg.pollIntervalMs = 500;
            } else if (v > 60000) {
                cfg.pollIntervalMs = 60000;
            } else {
                cfg.pollIntervalMs = static_cast<unsigned int>(v);
            }
        } else if (key == "trim_memory") {
            // В Linux-версии сжатия памяти нет, ключ игнорируется.
        } else {
            LogWarning("Конфиг: неизвестный ключ '" + key + "'");
        }
    }

    if (cfg.heavyApps.empty()) LogWarning("Конфиг: список heavy пуст, оптимизация не запустится");
    if (cfg.backgroundApps.empty()) LogWarning("Конфиг: список background пуст, оптимизировать нечего");
}

static bool ConfigLoad(Config& cfg) {
    std::string path = ExeDir() + "config.txt";
    std::string text;
    bool fileOk = false;

    {
        std::ifstream in(path, std::ios::binary);
        if (in) {
            text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            fileOk = true;
        }
    }

    if (!fileOk) {
        text = kDefaultConfig;
        std::ofstream out(path, std::ios::binary);
        if (out) {
            out << text;
            LogInfo("Создан config.txt со значениями по умолчанию: " + path);
            fileOk = true;
        } else {
            LogWarning("Не удалось создать config.txt, используются значения по умолчанию");
        }
    }

    ParseConfigText(text, cfg);
    return fileOk;
}

// ============================================================
// Блок 4. Classifier
// ============================================================

enum class ProcessCategory { Other, Heavy, Background };

static std::string Key15(const std::string& s) {
    return ToLower(s).substr(0, 15);
}

static bool InList(const std::string& name, const std::vector<std::string>& list) {
    std::string n = Key15(name);
    for (const auto& item : list) {
        if (n == Key15(item)) return true;
    }
    return false;
}

static ProcessCategory ClassifyProcess(const std::string& name, const Config& cfg) {
    if (InList(name, cfg.heavyApps)) return ProcessCategory::Heavy;
    if (InList(name, cfg.backgroundApps)) return ProcessCategory::Background;
    return ProcessCategory::Other;
}

// ============================================================
// Блок 3. Resource Manager (nice вместо приоритета Windows)
// ============================================================

enum class PriorityMode { BelowNormal, Idle };

struct OptimizeResult {
    int pid = 0;
    std::string name;
    bool success = false;
    bool skipped = false;
    bool priorityChanged = false;
    int originalNice = 0;
    unsigned long long startTime = 0;
    int errorCode = 0;
};

static bool IsProtectedProcess(const ProcInfo& p) {
    if (p.pid <= 2) return true;
    if (p.ppid == 2) return true;  // потоки ядра
    if (p.pid == static_cast<int>(getpid())) return true;

    static const std::vector<std::string> names = {
        "systemd", "init", "sshd", "dbus-daemon", "xorg", "xwayland",
        "gnome-shell", "kwin_x11", "kwin_wayland", "plasmashell",
        "pulseaudio", "pipewire", "wireplumber", "networkmanager",
        "login", "bash", "zsh", "sh", "sudo", "coreshift"
    };
    std::string lower = ToLower(p.name);
    for (const auto& n : names) {
        if (lower == n) return true;
    }
    return false;
}

static OptimizeResult OptimizeProcess(const ProcInfo& p, PriorityMode mode) {
    OptimizeResult r;
    r.pid = p.pid;
    r.name = p.name;
    r.startTime = p.startTime;

    if (IsProtectedProcess(p)) {
        r.skipped = true;
        LogInfo("Пропущен защищённый процесс: " + p.name + " (PID " + std::to_string(p.pid) + ")");
        return r;
    }

    if (!SameProcess(p.pid, p.startTime)) {
        r.skipped = true;
        LogInfo("Процесс " + p.name + " (PID " + std::to_string(p.pid) + ") уже изменился или закрыт, пропуск");
        return r;
    }

    const int target = (mode == PriorityMode::Idle) ? 19 : 10;

    errno = 0;
    int cur = getpriority(PRIO_PROCESS, p.pid);
    if (cur == -1 && errno != 0) {
        r.errorCode = errno;
        LogWarning("Не удалось прочитать nice процесса " + p.name + " (PID " + std::to_string(p.pid) +
                   "): " + strerror(r.errorCode));
        return r;
    }
    r.originalNice = cur;

    if (cur >= target) {
        r.success = true;
        LogInfo("У процесса " + p.name + " (PID " + std::to_string(p.pid) + ") приоритет уже низкий, не менялся");
        return r;
    }

    std::vector<int> tids = ListThreads(p.pid);
    if (tids.empty()) tids.push_back(p.pid);

    int changed = 0;
    for (int tid : tids) {
        errno = 0;
        int tn = getpriority(PRIO_PROCESS, tid);
        if (tn == -1 && errno != 0) continue;
        if (tn >= target) continue;
        if (setpriority(PRIO_PROCESS, tid, target) == 0) {
            ++changed;
        } else {
            r.errorCode = errno;
        }
    }

    if (changed > 0) {
        r.success = true;
        r.priorityChanged = true;
        LogInfo("PID " + std::to_string(p.pid) + " (" + p.name + "): nice " + std::to_string(cur) +
                " -> " + std::to_string(target));
    } else {
        LogWarning("Не удалось изменить nice процесса " + p.name + " (PID " + std::to_string(p.pid) +
                   "): " + strerror(r.errorCode));
    }
    return r;
}

static bool RestoreProcess(int pid, int originalNice, const std::string& name, unsigned long long startTime) {
    if (!SameProcess(pid, startTime)) {
        LogInfo("Процесс " + name + " (PID " + std::to_string(pid) + ") закрыт или заменён, откат не нужен");
        return false;
    }

    std::vector<int> tids = ListThreads(pid);
    if (tids.empty()) tids.push_back(pid);

    int ok = 0;
    int lastErr = 0;
    for (int tid : tids) {
        if (setpriority(PRIO_PROCESS, tid, originalNice) == 0) ++ok;
        else lastErr = errno;
    }

    if (ok > 0) {
        LogInfo("PID " + std::to_string(pid) + " (" + name + "): nice восстановлен до " + std::to_string(originalNice));
        return true;
    }
    LogWarning("Не удалось восстановить nice процесса " + name + " (PID " + std::to_string(pid) +
               "): " + strerror(lastErr));
    return false;
}

// ============================================================
// Блок 5. State Manager
// ============================================================

struct StateEntry {
    int pid = 0;
    std::string name;
    int originalNice = 0;
    unsigned long long startTime = 0;
    bool restorable = false;
};

static std::map<int, StateEntry> g_state;

static void StateRecord(const OptimizeResult& r) {
    StateEntry e;
    e.pid = r.pid;
    e.name = r.name;
    e.originalNice = r.originalNice;
    e.startTime = r.startTime;
    e.restorable = r.success && r.priorityChanged;
    g_state[r.pid] = e;
}

static bool StateHas(int pid) {
    return g_state.find(pid) != g_state.end();
}

static std::vector<StateEntry> StateGetRestorable() {
    std::vector<StateEntry> result;
    for (const auto& kv : g_state) {
        if (kv.second.restorable) result.push_back(kv.second);
    }
    return result;
}

// Удаляет записи о закрытых процессах и о тех, чей PID достался новому процессу.
static void StateCleanup(const std::vector<ProcInfo>& alive) {
    for (auto it = g_state.begin(); it != g_state.end();) {
        bool keep = false;
        for (const auto& p : alive) {
            if (p.pid == it->first && p.startTime == it->second.startTime) {
                keep = true;
                break;
            }
        }
        if (keep) ++it;
        else it = g_state.erase(it);
    }
}

static void StateClear() { g_state.clear(); }

// ============================================================
// Блок 6. Background Service
// ============================================================

static volatile sig_atomic_t g_stop = 0;

static void OnSignal(int) { g_stop = 1; }

static void SleepInterruptible(unsigned int ms) {
    unsigned int waited = 0;
    while (waited < ms && !g_stop) {
        unsigned int step = (ms - waited < 100) ? (ms - waited) : 100;
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
        waited += step;
    }
}

static void RestoreAll() {
    std::vector<StateEntry> list = StateGetRestorable();
    for (const auto& e : list) {
        RestoreProcess(e.pid, e.originalNice, e.name, e.startTime);
    }
    StateClear();
}

static void ServiceRun(const Config& cfg) {
    LogInfo("Служба запущена");
    PriorityMode mode = cfg.useIdlePriority ? PriorityMode::Idle : PriorityMode::BelowNormal;
    bool optimizing = false;
    std::string heavyName;

    while (!g_stop) {
        MonitorResult mr = GetProcessList();
        if (!mr.ok) {
            LogWarning("Не удалось прочитать /proc");
            SleepInterruptible(cfg.pollIntervalMs);
            continue;
        }

        StateCleanup(mr.processes);

        std::string foundHeavy;
        for (const auto& p : mr.processes) {
            if (ClassifyProcess(p.name, cfg) == ProcessCategory::Heavy) {
                foundHeavy = p.name;
                break;
            }
        }

        if (!foundHeavy.empty() && !optimizing) {
            optimizing = true;
            heavyName = foundHeavy;
            LogInfo("Оптимизация началась, тяжёлая программа: " + heavyName);
        } else if (foundHeavy.empty() && optimizing) {
            optimizing = false;
            RestoreAll();
            LogInfo("Оптимизация остановлена, тяжёлая программа закрыта: " + heavyName);
        }

        if (optimizing) {
            for (const auto& p : mr.processes) {
                if (ClassifyProcess(p.name, cfg) != ProcessCategory::Background) continue;
                if (StateHas(p.pid)) continue;
                OptimizeResult r = OptimizeProcess(p, mode);
                StateRecord(r);
            }
        }

        SleepInterruptible(cfg.pollIntervalMs);
    }

    if (optimizing) {
        RestoreAll();
        LogInfo("Оптимизация остановлена при выходе: " + heavyName);
    }
    LogInfo("Служба остановлена");
}

// ============================================================
// main
// ============================================================

int main() {
    LogInit();
    LogInfo("Coreshift (Linux) запущен");

    if (geteuid() != 0) {
        LogWarning("Программа запущена без root. Менять чужие процессы и возвращать приоритет не получится. Запускайте через sudo.");
    }

    Config cfg;
    if (!ConfigLoad(cfg)) {
        LogWarning("Конфиг не загружен, работаем с настройками по умолчанию");
    }

    signal(SIGINT, OnSignal);
    signal(SIGTERM, OnSignal);

    ServiceRun(cfg);

    LogInfo("Coreshift (Linux) завершён");
    return 0;
}