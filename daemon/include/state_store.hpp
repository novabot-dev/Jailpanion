#ifndef JAILPANION_STATE_STORE_HPP
#define JAILPANION_STATE_STORE_HPP

#include "config.hpp"
#include "json.hpp"
#include "upnp.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace jailpanion {

class StateStore {
public:
    StateStore();
    ~StateStore();

    void start(const std::string &state_path, const std::string &ipc_socket);
    void stop();
    Json snapshot(const Config &config, const UpnpStatus &upnp) const;
    Json telemetry_feed() const;
    void record_event(const std::string &type, const Json &payload);
    Json events_since(uint64_t cursor) const;

private:
    void ipc_loop();
    void load_state_file();

    mutable std::mutex mutex_;
    Json prx_state_;
    std::vector<Json> telemetry_events_;
    std::vector<Json> event_log_;
    uint64_t event_seq_ = 0;
    std::atomic<bool> running_{false};
    std::thread ipc_thread_;
    std::string state_path_;
    std::string ipc_socket_;
};

} // namespace jailpanion

#endif // JAILPANION_STATE_STORE_HPP
