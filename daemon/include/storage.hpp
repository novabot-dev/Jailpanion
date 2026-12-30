#ifndef JAILPANION_STORAGE_HPP
#define JAILPANION_STORAGE_HPP

#include "config.hpp"
#include "json.hpp"

#include <cstdint>
#include <string>

namespace jailpanion {

class Storage {
public:
    explicit Storage(const Config &config) : config_(config) {}

    Json library() const;
    Json trophies() const;
    Json captures() const;
    bool capture_export(const std::string &id, std::string &out_bytes, std::string &out_mime) const;
    Json saves() const;
    Json save_backup(const std::string &save_id) const;
    Json save_restore(const std::string &archive_path, bool confirm) const;
    Json power(const Json &request) const;
    Json plugins_backup() const;
    Json plugins_restore(const std::string &backup_path, bool confirm) const;
    Json system_info() const;

private:
    std::string capture_root() const;
    Config config_;
};

int64_t uptime_seconds();
double read_thermal_celsius(const std::string &path);

} // namespace jailpanion

#endif // JAILPANION_STORAGE_HPP
