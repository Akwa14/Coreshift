#pragma once
#include "../config_manager/config.h"

// Главный цикл. Блокирует поток до вызова ServiceStop().
// При остановке сам откатывает все изменения.
void ServiceRun(const Config& cfg);

void ServiceStop();
bool ServiceIsRunning();
