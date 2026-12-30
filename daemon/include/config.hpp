#ifndef JAILPANION_CONFIG_HPP
#define JAILPANION_CONFIG_HPP

#include "json.hpp"

#include <cstdint>
#include <string>

namespace jailpanion {

struct Config {
    int port = 49026;
    bool udp_enabled = false;
    std::string gateway_hint;
    std::string lan_host;
    std::string wan_host;
    bool upnp_enabled = false;
    int upnp_lease_seconds = 3600;
    int upnp_renew_before_seconds = 1800;
    bool social_enabled = false; /* DEFAULT OFF: zero external traffic until enabled */
    std::string social_bridge = "BotRelayBridge";
    std::string social_endpoint;
    std::string social_token_keychain_item = "jailpanion.social.token";
    std::string local_user_id = "local-user";
    std::string pairing_token_file = "/data/jailpanion/pairing.token";
    int timestamp_skew_seconds = 300;

    std::string state_path = "/data/jailpanion/state.json";
    std::string ipc_socket = "/data/jailpanion/ipc.sock";
    std::string library_db = "/data/jailpanion/app.db";
    std::string user_app = "/user/app";
    std::string media_root = "/user/data";
    std::string save_root = "/user/data/save";
    std::string trophy_root = "/user/profile";
    std::string backups_dir = "/data/jailpanion/backups";
    std::string queue_dir = "/data/jailpanion/queue";
    std::string plugins_ini = "/data/GoldHEN/plugins.ini";
    std::string plugins_dir = "/data/GoldHEN/plugins";

    Json to_json() const;
    static Config from_json(const Json &j);
    static Config load(const std::string &path);
    bool save(const std::string &path) const;
};

bool atomic_write_file(const std::string &path, const std::string &content, int mode);
std::string read_file_or_empty(const std::string &path);
std::string load_or_create_pairing_token(const std::string &path);

/* Verifies mandatory HMAC-SHA256 request signature and timestamp window. */
bool verify_request_signature(const std::string &token, const std::string &method,
                              const std::string &path, const std::string &timestamp,
                              const std::string &body, const std::string &signature_hex,
                              int skew_seconds, int64_t now_epoch);

} // namespace jailpanion

#endif // JAILPANION_CONFIG_HPP
