#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

class ServerProcess {
public:
    using LogCallback = std::function<void(const std::string& line)>;

    ServerProcess(fs::path workDir,
        std::string javaBin,
        std::string jarName,
        std::string xms,
        std::string xmx,
        LogCallback onLog)
        : workDir_(std::move(workDir)),
        javaBin_(std::move(javaBin)),
        jarName_(std::move(jarName)),
        xms_(std::move(xms)),
        xmx_(std::move(xmx)),
        onLog_(std::move(onLog)) {
    }

    ~ServerProcess() { stopGraceful(5); }

    void start() {
        std::lock_guard<std::mutex> lock(stateMutex_);
        if (running_) return;

        int stdinPipe[2];   // [0] read by child, [1] written by parent
        int stdoutPipe[2];  // [0] read by parent, [1] written by child

        if (pipe(stdinPipe) != 0 || pipe(stdoutPipe) != 0) {
            throw std::runtime_error("pipe() failed");
        }

        pid_t pid = fork();
        if (pid < 0) {
            close(stdinPipe[0]); close(stdinPipe[1]);
            close(stdoutPipe[0]); close(stdoutPipe[1]);
            throw std::runtime_error("fork() failed");
        }

        if (pid == 0) {
            // --- Child process ---
            // Put child in its own process group so signals stay clean
            setpgid(0, 0);

            if (chdir(workDir_.c_str()) != 0) {
                _exit(127);
            }

            dup2(stdinPipe[0], STDIN_FILENO);
            dup2(stdoutPipe[1], STDOUT_FILENO);
            dup2(stdoutPipe[1], STDERR_FILENO);

            // Close all pipe fds in the child after dup2
            close(stdinPipe[0]);
            close(stdinPipe[1]);
            close(stdoutPipe[0]);
            close(stdoutPipe[1]);

            std::vector<std::string> args = {
                javaBin_,
                "-Xms" + xms_,
                "-Xmx" + xmx_,
                "-jar",
                jarName_,
                "nogui"
            };

            std::vector<char*> argv;
            argv.reserve(args.size() + 1);
            for (auto& s : args) argv.push_back(s.data());
            argv.push_back(nullptr);

            execvp(javaBin_.c_str(), argv.data());
            _exit(127);
        }

        // --- Parent process ---
        close(stdinPipe[0]);
        close(stdoutPipe[1]);

        pid_ = pid;
        stdinFd_ = stdinPipe[1];
        stdoutFd_ = stdoutPipe[0];
        running_ = true;

        readerThread_ = std::thread([this]() { readLoop(); });
    }

    void sendCommand(const std::string& cmd) {
        std::lock_guard<std::mutex> lock(writeMutex_);
        if (!running_ || stdinFd_ < 0) return;

        std::string line = cmd;
        if (line.empty() || line.back() != '\n') {
            line.push_back('\n');
        }

        size_t sent = 0;
        while (sent < line.size()) {
            ssize_t n = write(stdinFd_, line.data() + sent, line.size() - sent);
            if (n <= 0) {
                if (n < 0 && errno == EINTR) continue;
                break;
            }
            sent += static_cast<size_t>(n);
        }
    }

    void stopGraceful(int timeoutSeconds = 20) {
        pid_t targetPid = -1;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            if (!running_) return;
            targetPid = pid_;
        }

        // Ask Minecraft to save and shut down cleanly via stdin
        sendCommand("stop");

        for (int i = 0; i < timeoutSeconds * 10; ++i) {
            int status = 0;
            pid_t r = waitpid(targetPid, &status, WNOHANG);
            if (r == targetPid) {
                cleanupAfterExit();
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        // Fallback if still running after timeout
        kill(-targetPid, SIGTERM);
        std::this_thread::sleep_for(std::chrono::seconds(2));
        int status = 0;
        if (waitpid(targetPid, &status, WNOHANG) != targetPid) {
            kill(-targetPid, SIGKILL);
            waitpid(targetPid, &status, 0);
        }
        cleanupAfterExit();
    }

    bool isRunning() const { return running_.load(); }
    pid_t pid() const { return pid_.load(); }

private:
    void readLoop() {
        char buf[4096];
        std::string partial;

        while (true) {
            ssize_t n = read(stdoutFd_, buf, sizeof(buf));
            if (n > 0) {
                partial.append(buf, static_cast<size_t>(n));
                size_t pos = 0;
                while ((pos = partial.find('\n')) != std::string::npos) {
                    std::string line = partial.substr(0, pos);
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    partial.erase(0, pos + 1);
                    if (onLog_) onLog_(line);
                }
            }
            else if (n == 0) {
                // EOF: child closed stdout/stderr
                if (!partial.empty() && onLog_) onLog_(partial);
                break;
            }
            else {
                if (errno == EINTR) continue;
                break;
            }
        }

        int status = 0;
        if (pid_ > 0) {
            waitpid(pid_, &status, WNOHANG);
        }
        running_ = false;
    }

    void cleanupAfterExit() {
        if (readerThread_.joinable()) {
            readerThread_.join();
        }
        if (stdinFd_ >= 0) { close(stdinFd_); stdinFd_ = -1; }
        if (stdoutFd_ >= 0) { close(stdoutFd_); stdoutFd_ = -1; }
        pid_ = -1;
        running_ = false;
    }

    fs::path workDir_;
    std::string javaBin_;
    std::string jarName_;
    std::string xms_;
    std::string xmx_;
    LogCallback onLog_;

    mutable std::mutex stateMutex_;
    std::mutex writeMutex_;
    std::atomic<bool> running_{ false };
    std::atomic<pid_t> pid_{ -1 };
    int stdinFd_{ -1 };
    int stdoutFd_{ -1 };
    std::thread readerThread_;
};