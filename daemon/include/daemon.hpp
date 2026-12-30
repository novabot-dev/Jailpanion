#ifndef JAILPANION_DAEMON_HPP
#define JAILPANION_DAEMON_HPP

#include "config.hpp"
#include "http.hpp"
#include "json.hpp"
#include "pkg_queue.hpp"
#include "social.hpp"
#include "state_store.hpp"
#include "storage.hpp"
#include "upnp.hpp"

#include <atomic>
#include <csignal>
#include <string>

namespace jailpanion {

class Daemon {
public:
    Daemon(Config config, std::string config_path);
    ~Daemon();

    int run();
    void request_stop();
    /* Route dispatcher also used by unit tests. */
    HttpResponse dispatch(const HttpRequest &request);

private:
    bool verify_auth(const HttpRequest &request) const;
    void broadcast(const std::string &type, const Json &payload);
    HttpResponse handle_upnp_toggle(const Json &body);
    HttpResponse handle_config_update(const Json &body);
    void install_signal_handlers();

    Config config_;
    std::string config_path_;
    std::string pairing_token_;
    UpnpManager upnp_;
    StateStore state_store_;
    Storage storage_;
    PkgQueue pkg_queue_;
    SocialService social_;
    HttpServer server_;
    std::atomic<bool> stop_{false};
};

} // namespace jailpanion

#endif // JAILPANION_DAEMON_HPP
