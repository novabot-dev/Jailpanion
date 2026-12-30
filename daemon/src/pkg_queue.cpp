#include "pkg_queue.hpp"
#include "crypto.hpp"

#include <algorithm>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>

#if defined(JP_CONSOLE_TARGET) && JP_CONSOLE_TARGET
extern "C" int sceSysUtilSendSystemNotificationData(const void *, unsigned int) __attribute__((weak));
#endif

namespace jailpanion {
namespace {

std::string sanitize_filename(const std::string &name) {
    std::string out;
    for (char c : name) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    if (out.size() > 180) out = out.substr(out.size() - 180);
    return out;
}

std::string iso8601_now() {
    time_t raw = std::time(nullptr);
    struct tm utc;
    gmtime_r(&raw, &utc);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buf;
}

} // namespace

PkgQueue::PkgQueue(const Config &config, EventFn on_event)
    : config_(config), on_event_(std::move(on_event)) {
    ::mkdir(config_.queue_dir.c_str(), 0755);
    std::string persisted = read_file_or_empty(config_.queue_dir + "/queue.json");
    if (!persisted.empty()) {
        try {
            Json parsed = Json::parse(persisted);
            if (parsed.is_array()) entries_ = parsed;
        } catch (...) { /* start with an empty queue */ }
    }
}

void PkgQueue::emit(const std::string &type, const Json &payload) const {
    if (on_event_) on_event_(type, payload);
}

void PkgQueue::persist_locked() {
    (void)atomic_write_file(config_.queue_dir + "/queue.json", entries_.dump(), 0644);
}

Json PkgQueue::list() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Json out = Json::make_object();
    out["schema_version"] = "1.0";
    out["items"] = entries_;
    return out;
}

Json PkgQueue::push(const std::string &filename, const std::string &bytes) {
    Json err = Json::make_object();
    std::string clean = sanitize_filename(filename);
    if (clean.size() < 5 || clean.compare(clean.size() - 4, 4, ".pkg") != 0) {
        err["error"] = "only_pkg_payloads_supported";
        return err;
    }
    if (bytes.empty()) { err["error"] = "empty_payload"; return err; }

    std::string id = "pkg-" + to_hex(
        reinterpret_cast<const uint8_t *>(bytes.data()), std::min<size_t>(bytes.size(), 16));
    std::string path = config_.queue_dir + "/" + id + ".pkg";
    Json started = Json::make_object();
    started["filename"] = clean;
    started["status"] = "receiving";
    started["progress_percent"] = 0;
    emit("pkg.progress", started);
    if (!atomic_write_file(path, bytes, 0644)) {
        err["error"] = "queue_write_failed";
        return err;
    }
    auto digest = sha256(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
    Json item = Json::make_object();
    item["id"] = id;
    item["filename"] = clean;
    item["path"] = path;
    item["size_bytes"] = static_cast<long long>(bytes.size());
    item["received_bytes"] = static_cast<long long>(bytes.size());
    item["progress_percent"] = 100;
    item["sha256"] = to_hex(digest.data(), digest.size());
    item["status"] = "queued";
    item["created_at"] = iso8601_now();

    {
        std::lock_guard<std::mutex> lock(mutex_);
        entries_.push_back(item);
        persist_locked();
    }
    Json progress = Json::make_object();
    progress["id"] = id;
    progress["received_bytes"] = static_cast<long long>(bytes.size());
    progress["total_bytes"] = static_cast<long long>(bytes.size());
    progress["progress_percent"] = 100;
    progress["status"] = "queued";
    emit("pkg.progress", progress);
    return item;
}

Json PkgQueue::install(const std::string &id, bool confirm) {
    Json err = Json::make_object();
    if (!confirm) { err["error"] = "confirmation_required"; return err; }
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto &it : entries_.array()) {
        if (it.get("id").string() != id) continue;
        std::string path = it.get("path").string();
        std::string bytes = read_file_or_empty(path);
        auto digest = sha256(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
        if (to_hex(digest.data(), digest.size()) != it.get("sha256").string()) {
            err["error"] = "checksum_mismatch";
            return err;
        }
        Json progress = Json::make_object();
        progress["id"] = id;
        progress["status"] = "verified";
        progress["progress_percent"] = 100;
        emit("pkg.progress", progress);
#if defined(JP_CONSOLE_TARGET) && JP_CONSOLE_TARGET
        int rc = sceSysUtilSendSystemNotificationData(nullptr, 0);
        (void)rc;
        Json ok = Json::make_object();
        ok["id"] = id;
        ok["dispatched"] = true;
        return ok;
#else
        Json ok = Json::make_object();
        ok["id"] = id;
        ok["status"] = "verified";
        ok["dispatched"] = false;
        ok["guard"] = "console_hardware_only";
        return ok;
#endif
    }
    err["error"] = "queue_item_not_found";
    return err;
}

Json PkgQueue::remove(const std::string &id, bool confirm) {
    Json err = Json::make_object();
    if (!confirm) { err["error"] = "confirmation_required"; return err; }
    std::lock_guard<std::mutex> lock(mutex_);
    Json remaining = Json::make_array();
    bool found = false;
    for (const auto &it : entries_.array()) {
        if (it.get("id").string() == id) {
            found = true;
            ::unlink(it.get("path").string().c_str());
        } else {
            remaining.push_back(it);
        }
    }
    if (!found) { err["error"] = "queue_item_not_found"; return err; }
    entries_ = remaining;
    persist_locked();
    Json ok = Json::make_object();
    ok["removed"] = id;
    return ok;
}

} // namespace jailpanion
