//Блок 6: Background Service
#include "service.h"

#include <windows.h>
#include <atomic>
#include <string>
#include <vector>

#include "../process_monitor/monitor.h"
#include "../process_classifier/classifier.h"
#include "../resource_manager/manager.h"
#include "../state_manager/state.h"
#include "../app_logger/log.h"

namespace {

    std::atomic<bool> g_stop(false);
    std::atomic<bool> g_running(false);

    void RestoreAll() {
        std::vector<StateEntry> entries = StateGetRestorable();
        int ok = 0, fail = 0;
        for (const auto& e : entries) {
            if (RestoreProcess(e.pid, e.originalPriority, e.name, e.creationTime)) ++ok;
            else ++fail;
        }
        LogInfo(L"Откат завершён: восстановлено " + std::to_wstring(ok) +
            L", не восстановлено " + std::to_wstring(fail) +
            L" (возможно, процесс уже закрыт)");
        StateClear();
    }

    void SleepInterruptible(unsigned int ms) {
        unsigned int waited = 0;
        while (waited < ms && !g_stop) {
            Sleep(100);
            waited += 100;
        }
    }

} // namespace

void ServiceStop() { g_stop = true; }
bool ServiceIsRunning() { return g_running; }

void ServiceRun(const Config& cfg) {
    g_running = true;
    LogInfo(L"Служба запущена");

    const PriorityMode mode = cfg.useIdlePriority ? PriorityMode::Idle
        : PriorityMode::BelowNormal;
    bool active = false;
    std::wstring activeHeavy;

    while (!g_stop) {
        MonitorResult snap = GetProcessList();

        if (snap.status == MonitorStatus::Success) {
            StateCleanup(snap.processes);

            bool heavyFound = false;
            std::wstring heavyName;
            for (const auto& p : snap.processes) {
                if (ClassifyProcess(p.name, cfg) == ProcessCategory::Heavy) {
                    heavyFound = true;
                    heavyName = p.name;
                    break;
                }
            }

            if (heavyFound && !active) {
                active = true;
                activeHeavy = heavyName;
                LogOptimizationStarted(activeHeavy);
            }
            else if (!heavyFound && active) {
                LogOptimizationStopped(activeHeavy);
                RestoreAll();
                active = false;
                activeHeavy.clear();
            }

            if (active) {
                for (const auto& p : snap.processes) {
                    if (ClassifyProcess(p.name, cfg) != ProcessCategory::Background) continue;
                    if (StateHas(p.pid)) continue;   // один раз на процесс
                    OptimizeResult r = OptimizeProcess(p.pid, p.name, mode, cfg.trimMemory);
                    StateRecord(r);
                }
            }
        }

        SleepInterruptible(cfg.pollIntervalMs);
    }

    if (active) {
        LogOptimizationStopped(activeHeavy);
        RestoreAll();
    }
    LogInfo(L"Служба остановлена");
    g_running = false;
}