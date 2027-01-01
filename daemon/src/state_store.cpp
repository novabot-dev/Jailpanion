#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "state_store.hpp"

#include <cstdlib>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <chrono>
#include <ctime>

namespace jailpanion {
namespace {

std::string iso8601_utc(int64_t epoch) {
    time_t raw = static_cast<time_t>(epoch);
    struct tm utc;
    gmtime_r(&raw, &utc);
    char out[32];
    std::strftime(out, sizeof(out), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return out;
}

} // namespace

StateStore::StateStore() : prx_state_(Json::make_object()) {}

StateStore::~StateStore() { stop(); }

void StateStore::start(const std::string &state_path, const std::string &ipc_socket) {
    state_path_ = state_path;
    ipc_socket_ = ipc_socket;
    load_state_file();
    running_ = true;
    ipc_thread_ = std::thread(&StateStore::ipc_loop, this);
}

void StateStore::stop() {
    running_ = false;
    if (ipc_thread_.joinable()) {
        ipc_thread_.join();
        ipc_thread_ = std::thread();
    }
}

void StateStore::load_state_file() {
    std::string text = read_file_or_empty(state_path_);
    if (text.empty()) return;
    try {
        Json parsed = Json::parse(text);
        std::lock_guard<std::mutex> lock(mutex_);
        prx_state_ = parsed;
    } catch (...) {
        /* Ignore a partially written state file; PRX writes atomically. */
    }
}

void StateStore::ipc_loop() {
    ::unlink(ipc_socket_.c_str());
    int fd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd < 0) return;
    sockaddr_un addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (ipc_socket_.size() >= sizeof(addr.sun_path)) { ::close(fd); return; }
    std::memcpy(addr.sun_path, ipc_socket_.c_str(), ipc_socket_.size() + 1);
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return;
    }
    timeval tv{1, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    auto last_file_check = std::chrono::steady_clock::now();
    char buf[8192];
    while (running_) {
        ssize_t n = ::recv(fd, buf, sizeof(buf) - 1, 0);
        if (n > 0) {
            buf[n] = '\0';
            try {
                Json j = Json::parse(std::string(buf, static_cast<size_t>(n)));
                std::lock_guard<std::mutex> lock(mutex_);
                prx_state_ = j;
                if (j.has("session")) {
                    Json ev = Json::make_object();
                    ev["seq"] = static_cast<long long>(++event_seq_);
                    ev["at"] = iso8601_utc(static_cast<int64_t>(std::time(nullptr)));
                    ev["type"] = "state";
                    ev["session"] = j.at("session");
                    telemetry_events_.push_back(ev);
                    if (telemetry_events_.size() > 120) {
                        telemetry_events_.erase(telemetry_events_.begin());
                    }
                    event_log_.push_back(ev);
                    if (event_log_.size() > 500) event_log_.erase(event_log_.begin());
                }
            } catch (...) {
                /* Ignore malformed datagrams. */
            }
        }
        auto now = std::chrono::steady_clock::now();
        if (now - last_file_check > std::chrono::seconds(2)) {
            load_state_file();
            last_file_check = now;
        }
    }
    ::close(fd);
    ::unlink(ipc_socket_.c_str());
}

void StateStore::record_event(const std::string &type, const Json &payload) {
    std::lock_guard<std::mutex> lock(mutex_);
    Json ev = Json::make_object();
    ev["seq"] = static_cast<long long>(++event_seq_);
    ev["at"] = iso8601_utc(static_cast<int64_t>(std::time(nullptr)));
    ev["type"] = type;
    ev["payload"] = payload;
    event_log_.push_back(ev);
    if (event_log_.size() > 500) event_log_.erase(event_log_.begin());
}

Json StateStore::events_since(uint64_t cursor) const {
    std::lock_guard<std::mutex> lock(mutex_);
    Json arr = Json::make_array();
    for (const auto &ev : event_log_) {
        int seq = ev.get("seq").as_int();
        if (seq > 0 && static_cast<uint64_t>(seq) > cursor) arr.push_back(ev);
    }
    return arr;
}

Json StateStore::telemetry_feed() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Json arr = Json::make_array();
    for (const auto &ev : telemetry_events_) arr.push_back(ev);
    return arr;
}

Json StateStore::snapshot(const Config &config, const UpnpStatus &upnp) const {
    int64_t now = static_cast<int64_t>(std::time(nullptr));
    Json out = Json::make_object();
    Json session = Json::make_object();
    std::lock_guard<std::mutex> lock(mutex_);

    const Json &src = prx_state_.has("session") ? prx_state_.at("session") : Json::make_object();
    bool active = src.get("active").boolean(false);
    int64_t started_epoch = 0;
    std::string started = src.get("started_at").string();
    if (started.size() >= 19) {
        struct tm tm_val {};
        char *end = strptime(started.c_str(), "%Y-%m-%dT%H:%M:%S", &tm_val);
        if (end) started_epoch = static_cast<int64_t>(timegm(&tm_val));
    }
    int64_t elapsed = active && started_epoch > 0 && now > started_epoch
                          ? now - started_epoch
                          : src.get("elapsed_seconds").as_int(0);
    session["active"] = active;
    session["title_id"] = src.get("title_id").string("");
    session["title"] = src.get("title").string("");
    session["pid"] = src.get("pid").as_int(0);
    session["started_at"] = started.empty() ? iso8601_utc(now) : started;
    session["elapsed_seconds"] = static_cast<long long>(elapsed);
    session["telemetry"] = src.get("telemetry", Json::make_object());

    out["schema_version"] = "1.0";
    out["version"] = "0.1.2";
    out["updated_at"] = iso8601_utc(now);
    out["session"] = session;
    out["daemon"] = Json::make_object();
    out["daemon"]["port"] = config.port;
    out["daemon"]["uptime_seconds"] = 0;
    out["daemon"]["transport"] = upnp.state == "mapped" ? "wan" : "lan";
    out["daemon"]["upnp_enabled"] = config.upnp_enabled;
    out["daemon"]["udp_enabled"] = config.udp_enabled;
    out["thermals"] = prx_state_.get("thermals", Json::make_object());
    if (!out["thermals"].is_object() || out["thermals"].size() == 0) {
        out["thermals"] = Json::make_object();
        out["thermals"]["cpu_c"] = 0.0;
        out["thermals"]["gpu_c"] = 0.0;
    }
    out["recent"] = prx_state_.get("recent", Json::make_array());
    out["upnp"] = upnp.to_json();
    return out;
}

} // namespace jailpanion
