#ifndef LOG_H
#define LOG_H

#include <ctime>
#include <iostream>
#include <mutex>
#include <string>

// Minimal line logger; the lock keeps lines from different threads apart.
inline void logLine(const char* level, const std::string& message)
{
    static std::mutex mutex;
    char stamp[32];
    time_t now = time(nullptr);
    tm utc{};
    gmtime_r(&now, &utc);
    strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", &utc);
    std::lock_guard<std::mutex> lock(mutex);
    std::cerr << stamp << ' ' << level << ' ' << message << std::endl;
}

inline void logInfo(const std::string& m) { logLine("INFO ", m); }
inline void logWarn(const std::string& m) { logLine("WARN ", m); }
inline void logError(const std::string& m) { logLine("ERROR", m); }

#endif
