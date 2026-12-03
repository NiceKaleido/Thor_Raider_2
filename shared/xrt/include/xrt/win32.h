#pragma once

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace xrt::win32 {

constexpr const char* kInstallDir = "C:\\TR\\";
constexpr const char* kAppData = "C:\\Users\\Thor\\";

struct Object {
    std::mutex mu;
    std::condition_variable cv;
    virtual ~Object() = default;
    virtual bool isSignaled() { return false; }
    virtual void consume() {}
    bool wait(uint32_t ms);
};

struct Handles {
    std::mutex mu;
    uint64_t next = 0x1000;
    std::unordered_map<uint64_t, std::shared_ptr<Object>> table;
    uint64_t add(std::shared_ptr<Object> o);
    std::shared_ptr<Object> get(uint64_t h);
    bool close(uint64_t h);
};

Handles& handles();

struct Paths {
    std::string root;
    std::string writable;
    std::mutex mu;
    std::unordered_map<std::string, std::string> cache;
    // Listings of directories under `root` (read-only game files), keyed by
    // host directory path, mapping lower-cased names to their real spelling.
    // Resolving there costs no syscalls after the first visit; on Android's
    // FUSE-backed /sdcard every access() or readdir is a slow round trip.
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> listings;
    std::string resolveCase(const std::string& path);
    std::string resolveUnderRoot(const std::string& path);
    void invalidate(const std::string& hostPath);
    std::string toHost(const std::string& windowsPath);
};

Paths& paths();

void setLastError(uint32_t e);
uint32_t lastError();

std::map<uint64_t, std::string>& nativeDllNames();
std::string& commandLineArgs();
std::string& exeName();
std::function<void(const std::string&)>& onFileOpened();
bool nativeExportExists(const std::string& dll, const std::string& name);

}
