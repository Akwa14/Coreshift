#pragma once
#include <string>
#include "../config_manager/config.h"

enum class ProcessCategory { Other, Heavy, Background };

// Определяет категорию процесса по имени (без учёта регистра).
// Если имя есть и в heavy, и в background, побеждает Heavy.
ProcessCategory ClassifyProcess(const std::wstring& name, const Config& cfg);
