#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <iostream>
#include <thread>

#include "app_logger/log.h"
#include "config_manager/config.h"
#include "background_service/service.h"
#include "ui_tray/tray.h"

// Ctrl+C или закрытие окна консоли: останавливаем службу, она сама откатит изменения.
static BOOL WINAPI ConsoleHandler(DWORD type) {
    switch (type) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        ServiceStop();
        TrayRequestExit();
        for (int i = 0; i < 40 && ServiceIsRunning(); ++i) Sleep(100);
        return TRUE;
    }
    return FALSE;
}

int main() {
    _setmode(_fileno(stdout), _O_U16TEXT);
    LogInit();

    Config cfg;
    ConfigLoad(cfg);

    SetConsoleCtrlHandler(ConsoleHandler, TRUE);

    std::wcout << L"Coreshift запущен. Выход: меню иконки в трее или Ctrl+C." << std::endl;

    std::thread worker([&cfg]() { ServiceRun(cfg); });

    if (!TrayRun()) {
        // Трей не запустился: работаем как консольная программа
        std::wcout << L"Трей недоступен. Нажмите Enter для выхода." << std::endl;
        std::wcin.get();
    }

    ServiceStop();
    worker.join();   // служба откатит изменения перед завершением

    LogInfo(L"Coreshift завершён");
    return 0;
}