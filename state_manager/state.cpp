// Блок 5: State Manager
#include "state.h"
#include <map>
#include <unordered_set>

namespace {
    std::map<DWORD, StateEntry> g_entries;   // доступ только из потока службы
}

void StateRecord(const OptimizeResult& r) {
    StateEntry e;
    e.pid = r.pid;
    e.name = r.name;
    e.originalPriority = r.originalPriority;
    e.creationTime = r.creationTime;
    e.restorable = r.priorityChanged;
    g_entries[r.pid] = e;
}

bool StateHas(DWORD pid) {
    return g_entries.find(pid) != g_entries.end();
}

std::vector<StateEntry> StateGetRestorable() {
    std::vector<StateEntry> result;
    for (const auto& kv : g_entries) {
        if (kv.second.restorable) result.push_back(kv.second);
    }
    return result;
}

void StateCleanup(const std::vector<ProcessInfo>& alive) {
    std::unordered_set<DWORD> pids;
    for (const auto& p : alive) pids.insert(p.pid);
    for (auto it = g_entries.begin(); it != g_entries.end();) {
        if (pids.find(it->first) == pids.end()) it = g_entries.erase(it);
        else ++it;
    }
}

void StateClear() {
    g_entries.clear();
}