#include "../../src/service/ServiceDispatcher.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static std::atomic<bool> g_stopRequested{false};

static void sigHandler(int) {
    g_stopRequested.store(true);
}

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    std::cout << "============================================================\n";
    std::cout << "             MaxxDSP Background Service Host                \n";
    std::cout << "============================================================\n\n";

    signal(SIGINT, sigHandler);
    signal(SIGTERM, sigHandler);

    maxxdsp::service::ServiceDispatcher dispatcher;
    std::cout << "Starting Audio Router and Named Pipe Server at \\\\.\\pipe\\MaxxDSP_Control...\n";

    if (!dispatcher.start()) {
        std::cerr << "[ERROR] Failed to start MaxxDSP Service Host.\n";
        return 1;
    }

    std::cout << "[OK] MaxxDSP Service is active and listening for local IPC connections!\n";
    std::cout << "Press Enter or send SIGINT/Ctrl+C to stop...\n";

    while (!g_stopRequested.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        // Check if stdin has input if run interactively
        // Or keep running
    }

    std::cout << "\nStopping MaxxDSP Service...\n";
    dispatcher.stop();
    std::cout << "[OK] Service stopped cleanly.\n";

    return 0;
}
