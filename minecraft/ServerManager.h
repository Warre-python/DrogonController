#pragma once

#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "minecraft/ServerProcess.h"

namespace minecraft {

struct LogLine {
    uint64_t seq{0};
    std::string text;
};

struct LogBatch {
    std::vector<LogLine> lines;
    uint64_t nextSeq{0};
};

class ServerManager {
public:
    static bool start(const std::string& uuid,
                      const std::filesystem::path& workDir,
                      const std::string& javaBin,
                      const std::string& jarName,
                      const std::string& xms,
                      const std::string& xmx,
                      ServerProcess::LogCallback onLog,
                      std::string& errorOut,
                      ServerProcess::ExitCallback onExit = nullptr);

    static void stop(const std::string& uuid, int timeoutSeconds = 20);
    static bool restart(const std::string& uuid,
                        const std::filesystem::path& workDir,
                        const std::string& javaBin,
                        const std::string& jarName,
                        const std::string& xms,
                        const std::string& xmx,
                        ServerProcess::LogCallback onLog,
                        std::string& errorOut,
                        ServerProcess::ExitCallback onExit = nullptr,
                        int timeoutSeconds = 20);
    static bool sendCommand(const std::string& uuid, const std::string& cmd);
    static bool isRunning(const std::string& uuid);
    static void stopAll(int timeoutSeconds = 10);

    static void appendLog(const std::string& uuid, const std::string& line);
    static LogBatch getLogsSince(const std::string& uuid, uint64_t sinceSeq);
    static void clearLogs(const std::string& uuid);

private:
    struct LogBuffer {
        std::deque<LogLine> lines;
        uint64_t nextSeq{1};
    };

    static constexpr size_t kMaxLogLines = 500;

    static std::mutex mutex_;
    static std::unordered_map<std::string, std::unique_ptr<ServerProcess>> processes_;

    static std::mutex logMutex_;
    static std::unordered_map<std::string, LogBuffer> logBuffers_;
};

} // namespace minecraft
