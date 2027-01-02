#include "minecraft/ServerManager.h"

#include <drogon/utils/Utilities.h>
#include <trantor/utils/Logger.h>

#include <exception>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace minecraft {

std::mutex ServerManager::mutex_;
std::unordered_map<std::string, std::unique_ptr<ServerProcess>> ServerManager::processes_;

std::mutex ServerManager::logMutex_;
std::unordered_map<std::string, ServerManager::LogBuffer> ServerManager::logBuffers_;

bool ServerManager::start(const std::string& uuid,
                          const std::filesystem::path& workDir,
                          const std::string& javaBin,
                          const std::string& jarName,
                          const std::string& xms,
                          const std::string& xmx,
                          ServerProcess::LogCallback onLog,
                          std::string& errorOut,
                          ServerProcess::ExitCallback onExit) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = processes_.find(uuid);
        if (it != processes_.end()) {
            if (it->second && it->second->isRunning()) {
                errorOut = "Server is already running";
                return false;
            }
            processes_.erase(it);
        }
    }

    auto wrappedLog = [uuid, cb = std::move(onLog)](const std::string& line) {
        appendLog(uuid, line);
        if (cb) {
            cb(line);
        }
    };

    auto proc = std::make_unique<ServerProcess>(
        workDir, javaBin, jarName, xms, xmx, std::move(wrappedLog), std::move(onExit));

    try {
        proc->start();
    } catch (const std::exception& e) {
        errorOut = std::string("Failed to start server process: ") + e.what();
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    processes_[uuid] = std::move(proc);
    return true;
}

void ServerManager::stop(const std::string& uuid, int timeoutSeconds) {
    std::unique_ptr<ServerProcess> proc;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = processes_.find(uuid);
        if (it == processes_.end()) return;
        proc = std::move(it->second);
        processes_.erase(it);
    }

    if (proc) {
        proc->stopGraceful(timeoutSeconds);
    }
}

bool ServerManager::restart(const std::string& uuid,
                            const std::filesystem::path& workDir,
                            const std::string& javaBin,
                            const std::string& jarName,
                            const std::string& xms,
                            const std::string& xmx,
                            ServerProcess::LogCallback onLog,
                            std::string& errorOut,
                            ServerProcess::ExitCallback onExit,
                            int timeoutSeconds) {
    stop(uuid, timeoutSeconds);
    appendLog(uuid, "[panel] Restarting server...");
    if (!start(uuid, workDir, javaBin, jarName, xms, xmx, std::move(onLog), errorOut, std::move(onExit))) {
        LOG_ERROR << "[MC " << uuid << "] Failed to restart: " << errorOut;
        return false;
    }
    return true;
}

bool ServerManager::sendCommand(const std::string& uuid, const std::string& cmd) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = processes_.find(uuid);
    if (it == processes_.end() || !it->second || !it->second->isRunning()) {
        return false;
    }
    appendLog(uuid, "> " + cmd);
    it->second->sendCommand(cmd);
    return true;
}

bool ServerManager::isRunning(const std::string& uuid) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = processes_.find(uuid);
    return it != processes_.end() && it->second && it->second->isRunning();
}

void ServerManager::stopAll(int timeoutSeconds) {
    std::vector<std::unique_ptr<ServerProcess>> toStop;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        toStop.reserve(processes_.size());
        for (auto& [uuid, proc] : processes_) {
            if (proc) toStop.push_back(std::move(proc));
        }
        processes_.clear();
    }

    for (auto& proc : toStop) {
        proc->stopGraceful(timeoutSeconds);
    }
}

void ServerManager::appendLog(const std::string& uuid, const std::string& line) {
    std::lock_guard<std::mutex> lock(logMutex_);
    auto& buf = logBuffers_[uuid];
    buf.lines.push_back(LogLine{buf.nextSeq++, line});
    while (buf.lines.size() > kMaxLogLines) {
        buf.lines.pop_front();
    }
}

LogBatch ServerManager::getLogsSince(const std::string& uuid, uint64_t sinceSeq) {
    std::lock_guard<std::mutex> lock(logMutex_);
    LogBatch batch;
    auto it = logBuffers_.find(uuid);
    if (it == logBuffers_.end()) {
        batch.nextSeq = 1;
        return batch;
    }
    const auto& buf = it->second;
    batch.nextSeq = buf.nextSeq;
    for (const auto& line : buf.lines) {
        if (line.seq >= sinceSeq) {
            batch.lines.push_back(line);
        }
    }
    return batch;
}

void ServerManager::clearLogs(const std::string& uuid) {
    std::lock_guard<std::mutex> lock(logMutex_);
    logBuffers_.erase(uuid);
}

} // namespace minecraft
