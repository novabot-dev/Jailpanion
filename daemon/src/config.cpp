#include "config.hpp"
#include "crypto.hpp"

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace jailpanion {

bool atomic_write_file(const std::string &path, const std::string &content, int mode) {
    std::string tmp = path + ".tmpXXXXXX";
    std::vector<char> buf(tmp.begin(), tmp.end());
    buf.push_back('\0');
    int fd = ::mkstemp(buf.data());
    if (fd < 0) return false;
    if (::fchmod(fd, static_cast<mode_t>(mode)) != 0) {
        ::close(fd);
        ::unlink(buf.data());
        return false;
    }
    size_t written = 0;
    while (written < content.size()) {
        ssize_t n = ::write(fd, content.data() + written, content.size() - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            ::unlink(buf.data());
            return false;
        }
        written += static_cast<size_t>(n);
    }
    if (::fsync(fd) != 0) { ::close(fd); ::unlink(buf.data()); return false; }
    if (::close(fd) != 0) { ::unlink(buf.data()); return false; }
    if (::rename(buf.data(), path.c_str()) != 0) { ::unlink(buf.data()); return false; }
    return true;
}

std::string read_file_or_empty(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return "";
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

Json Config::to_json() const {
    Json j = Json::make_object();
    j["schema_version"] = "1.0";
    j["port"] = port;
    j["udp_enabled"] = udp_enabled;
    j["gateway_hint"] = gateway_hint;
    j["lan_host"] = lan_host;
    j["wan_host"] = wan_host;
    j["upnp"] = Json::make_object();
    j["upnp"]["enabled"] = upnp_enabled;
    j["upnp"]["lease_seconds"] = upnp_lease_seconds;
    j["upnp"]["renew_before_seconds"] = upnp_renew_before_seconds;
    j["social"] = Json::make_object();
    j["social"]["enabled"] = social_enabled;
    j["social"]["bridge"] = social_bridge;
    j["social"]["endpoint"] = social_endpoint;
    j["social"]["token_keychain_item"] = social_token_keychain_item;
    j["social"]["local_user_id"] = local_user_id;
    j["social"]["require_dm_only"] = true;
    j["pairing"] = Json::make_object();
    j["pairing"]["token_file"] = pairing_token_file;
    j["pairing"]["hmac_algorithm"] = "HMAC-SHA256";
    j["pairing"]["timestamp_skew_seconds"] = timestamp_skew_seconds;
    j["paths"] = Json::make_object();
    j["paths"]["state"] = state_path;
    j["paths"]["ipc_socket"] = ipc_socket;
    j["paths"]["library_db"] = library_db;
    j["paths"]["user_app"] = user_app;
    j["paths"]["media_root"] = media_root;
    j["paths"]["save_root"] = save_root;
    j["paths"]["trophy_root"] = trophy_root;
    j["paths"]["backups"] = backups_dir;
    j["paths"]["queue"] = queue_dir;
    j["paths"]["plugins_ini"] = plugins_ini;
    j["paths"]["plugins_dir"] = plugins_dir;
    return j;
}

Config Config::from_json(const Json &j) {
    Config c;
    if (!j.is_object()) return c;
    if (j.has("port") && j.at("port").is_number()) c.port = j.at("port").as_int();
    if (j.has("udp_enabled") && j.at("udp_enabled").is_bool()) c.udp_enabled = j.at("udp_enabled").boolean();
    c.gateway_hint = j.get("gateway_hint").string();
    c.lan_host = j.get("lan_host").string();
    c.wan_host = j.get("wan_host").string();
    if (j.has("upnp") && j.at("upnp").is_object()) {
        const Json &u = j.at("upnp");
        c.upnp_enabled = u.get("enabled").boolean(false);
        c.upnp_lease_seconds = u.get("lease_seconds", Json(3600)).as_int();
        c.upnp_renew_before_seconds = u.get("renew_before_seconds", Json(1800)).as_int();
    }
    if (j.has("social") && j.at("social").is_object()) {
        const Json &s = j.at("social");
        c.social_enabled = s.get("enabled").boolean(false);
        c.social_bridge = s.get("bridge").string("BotRelayBridge");
        c.social_endpoint = s.get("endpoint").string();
        c.social_token_keychain_item = s.get("token_keychain_item").string("jailpanion.social.token");
        c.local_user_id = s.get("local_user_id").string("local-user");
    }
    if (j.has("pairing") && j.at("pairing").is_object()) {
        const Json &p = j.at("pairing");
        c.pairing_token_file = p.get("token_file").string(c.pairing_token_file);
        c.timestamp_skew_seconds = p.get("timestamp_skew_seconds", Json(300)).as_int();
    }
    if (j.has("paths") && j.at("paths").is_object()) {
        const Json &p = j.at("paths");
        if (p.has("state")) c.state_path = p.at("state").string();
        if (p.has("ipc_socket")) c.ipc_socket = p.at("ipc_socket").string();
        if (p.has("library_db")) c.library_db = p.at("library_db").string();
        if (p.has("user_app")) c.user_app = p.at("user_app").string();
        if (p.has("media_root")) c.media_root = p.at("media_root").string();
        if (p.has("save_root")) c.save_root = p.at("save_root").string();
        if (p.has("trophy_root")) c.trophy_root = p.at("trophy_root").string();
        if (p.has("backups")) c.backups_dir = p.at("backups").string();
        if (p.has("queue")) c.queue_dir = p.at("queue").string();
        if (p.has("plugins_ini")) c.plugins_ini = p.at("plugins_ini").string();
        if (p.has("plugins_dir")) c.plugins_dir = p.at("plugins_dir").string();
    }
    if (c.port < 1 || c.port > 65535) c.port = 49026;
    return c;
}

Config Config::load(const std::string &path) {
    std::string text = read_file_or_empty(path);
    if (text.empty()) return Config();
    try {
        return from_json(Json::parse(text));
    } catch (...) {
        return Config();
    }
}

bool Config::save(const std::string &path) const {
    return atomic_write_file(path, to_json().dump(), 0644);
}

std::string load_or_create_pairing_token(const std::string &path) {
    std::string token = read_file_or_empty(path);
    while (!token.empty() && (token.back() == '\n' || token.back() == '\r')) token.pop_back();
    if (token.size() >= 32) return token;
    token = random_hex(32);
    if (!atomic_write_file(path, token + "\n", 0600)) {
        throw std::runtime_error("unable to persist pairing token");
    }
    return token;
}

bool verify_request_signature(const std::string &token, const std::string &method,
                              const std::string &path, const std::string &timestamp,
                              const std::string &body, const std::string &signature_hex,
                              int skew_seconds, int64_t now_epoch) {
    if (token.empty() || timestamp.empty() || signature_hex.size() != 64) return false;
    char *end = nullptr;
    long long ts = std::strtoll(timestamp.c_str(), &end, 10);
    if (!end || *end != '\0') return false;
    int64_t delta = now_epoch - static_cast<int64_t>(ts);
    if (delta < -skew_seconds || delta > skew_seconds) return false;
    std::string expected = hmac_sha256_hex(token, canonical_request(method, path, timestamp, body));
    return constant_time_equal(expected, signature_hex);
}

} // namespace jailpanion
