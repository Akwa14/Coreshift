// Блок 2: Process Classifier
#include "classifier.h"
#include <cwchar>
#include <vector>

namespace {
    bool InList(const std::vector<std::wstring>& list, const std::wstring& name) {
        for (const auto& item : list) {
            if (_wcsicmp(item.c_str(), name.c_str()) == 0) return true;
        }
        return false;
    }
}

ProcessCategory ClassifyProcess(const std::wstring& name, const Config& cfg) {
    if (InList(cfg.heavyApps, name)) return ProcessCategory::Heavy;
    if (InList(cfg.backgroundApps, name)) return ProcessCategory::Background;
    return ProcessCategory::Other;
}