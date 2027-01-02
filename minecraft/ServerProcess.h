#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#ifndef _WIN32
#include <sys/types.h>
#endif

namespace minecraft {

class ServerProcess {
public:
    using LogCallback = std::function<void(const std::string& line)>;
    using ExitCallback = std::function<void()>;

    ServerProcess(std::filesystem::path workDir,
                  std::string javaBin,
                  std::string jarName,
                  std::string xms,
                  std::string xmx,
                  LogCallback onLog,
                  ExitCallback onExit = nullptr);

    ~ServerProcess();

    ServerProcess(const ServerProcess&) = delete;
    ServerProcess& operator=(const ServerProcess&) = delete;

    void start();
    void sendCommand(const std::string& cmd);
    void stopGraceful(int timeoutSeconds = 20);

    bool isRunning() const;
#ifndef _WIN32
    pid_t pid() const;
#else
    int pid() const;
#endif

private:
#ifndef _WIN32
    void readLoop();
    void cleanupAfterExit();
#endif

    std::filesystem::path workDir_;
    std::string javaBin_;
    std::string jarName_;
    std::string xms_;
    std::string xmx_;
    LogCallback onLog_;
    ExitCallback onExit_;

    mutable std::mutex stateMutex_;
    std::mutex writeMutex_;
    std::atomic<bool> running_{false};
#ifndef _WIN32
    std::atomic<pid_t> pid_{-1};
    int stdinFd_{-1};
    int stdoutFd_{-1};
    std::thread readerThread_;
#else
    std::atomic<int> pid_{-1};
#endif
};

} // namespace minecraft
