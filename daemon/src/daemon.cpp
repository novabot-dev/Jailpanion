#include "daemon.hpp"
#include "crypto.hpp"

#include <chrono>
#include <ctime>
#include <iostream>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace jailpanion {
namespace {

std::string iso8601_now() {
    time_t raw = std::time(nullptr);
    struct tm utc;
    gmtime_r(&raw, &utc);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buf;
}

std::string query_value(const std::string &query, const std::string &key) {
    size_t pos = 0;
    while (pos < query.size()) {
        size_t amp = query.find('&', pos);
        std::string part = query.substr(pos, amp == std::string::npos ? amp : amp - pos);
        size_t eq = part.find('=');
        if (eq != std::string::npos && part.substr(0, eq) == key) {
            return part.substr(eq + 1);
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return "";
}

std::string json_error(int status, const std::string &code, const std::string &message) {
    Json j = Json::make_object();
    j["error"] = code;
    j["message"] = message;
    return HttpResponse::json(status, j.dump()).body;
}

void ensure_parent_directory(const std::string &path) {
    size_t slash = path.rfind('/');
    if (slash == std::string::npos || slash == 0) return;
    std::string dir = path.substr(0, slash);
    std::string current;
    for (size_t i = 0; i < dir.size(); ++i) {
        if (dir[i] == '/' && !current.empty()) {
            ::mkdir(current.c_str(), 0700);
        }
        current.push_back(dir[i]);
    }
    if (!current.empty()) ::mkdir(current.c_str(), 0700);
}

std::string load_pairing_token(const Config &config) {
    ensure_parent_directory(config.pairing_token_file);
    return load_or_create_pairing_token(config.pairing_token_file);
}

} // namespace

static Daemon *g_active_daemon = nullptr;
static void jp_signal_handler(int) {
    if (g_active_daemon) g_active_daemon->request_stop();
}

Daemon::Daemon(Config config, std::string config_path)
    : config_(std::move(config)),
      config_path_(std::move(config_path)),
      pairing_token_(load_pairing_token(config_)),
      state_store_(),
      storage_(config_),
      pkg_queue_(config_, [this](const std::string &type, const Json &payload) {
          broadcast(type, payload);
      }),
      social_(config_.social_bridge, config_.social_endpoint, "", config_.social_enabled,
              config_.local_user_id) {
    g_active_daemon = this;
    upnp_.configure(config_.port, config_.upnp_enabled, config_.udp_enabled,
                    config_.upnp_lease_seconds, config_.upnp_renew_before_seconds,
                    config_.gateway_hint);
}

Daemon::~Daemon() {
    if (g_active_daemon == this) g_active_daemon = nullptr;
}

void Daemon::request_stop() { stop_ = true; }

void Daemon::install_signal_handlers() {
    std::signal(SIGINT, jp_signal_handler);
    std::signal(SIGTERM, jp_signal_handler);
}

void Daemon::broadcast(const std::string &type, const Json &payload) {
    Json event = Json::make_object();
    event["type"] = type;
    event["at"] = iso8601_now();
    event["payload"] = payload;
    state_store_.record_event(type, payload);
    server_.broadcast_ws(event.dump());
}

bool Daemon::verify_auth(const HttpRequest &req) const {
    std::string ts = req.header("x-jailpanion-timestamp", query_value(req.query, "timestamp"));
    std::string sig = req.header("x-jailpanion-signature", query_value(req.query, "signature"));
    std::string path = req.path;
    if (req.websocket_upgrade) path = "/v1/events";
    return verify_request_signature(pairing_token_, req.method, path, ts, req.body,
                                    sig, config_.timestamp_skew_seconds,
                                    static_cast<int64_t>(std::time(nullptr)));
}

int Daemon::run() {
    install_signal_handlers();
    ::mkdir(config_.backups_dir.c_str(), 0755);
    ::mkdir(config_.queue_dir.c_str(), 0755);

    state_store_.start(config_.state_path, config_.ipc_socket);
    if (config_.upnp_enabled) {
        upnp_.configure(config_.port, true, config_.udp_enabled,
                        config_.upnp_lease_seconds, config_.upnp_renew_before_seconds,
                        config_.gateway_hint);
        (void)upnp_.enable();
    }

    HttpHandlers handlers;
    handlers.on_request = [this](const HttpRequest &req) { return dispatch(req); };
    handlers.on_ws_authenticate = [this](const HttpRequest &req) {
        return req.path == "/v1/events" && verify_auth(req);
    };
    handlers.on_ws_message = [this](int, const std::string &msg) {
        if (msg == "ping") {
            Json pong = Json::make_object();
            pong["type"] = "pong";
            server_.broadcast_ws(pong.dump());
        }
    };

    if (!server_.start(config_.port, handlers)) {
        std::cerr << "unable to bind port " << config_.port << std::endl;
        return 1;
    }
    std::cout << "jailpaniond 0.1.0 listening on TCP port " << config_.port
              << " (pairing token stored with mode 0600 at " << config_.pairing_token_file << ")"
              << std::endl;

    while (!stop_) std::this_thread::sleep_for(std::chrono::milliseconds(250));
    server_.stop();
    state_store_.stop();
    upnp_.shutdown();
    return 0;
}

HttpResponse Daemon::handle_upnp_toggle(const Json &body) {
    bool enable = body.get("enabled").boolean(false);
    if (body.has("udp_enabled") && body.at("udp_enabled").is_bool()) {
        config_.udp_enabled = body.at("udp_enabled").boolean();
    }
    if (body.has("gateway_hint") && body.at("gateway_hint").is_string()) {
        config_.gateway_hint = body.at("gateway_hint").string();
    }
    config_.upnp_enabled = enable;
    upnp_.configure(config_.port, enable, config_.udp_enabled,
                    config_.upnp_lease_seconds, config_.upnp_renew_before_seconds,
                    config_.gateway_hint);
    if (enable) (void)upnp_.enable();
    else upnp_.disable();
    (void)config_.save(config_path_);
    UpnpStatus status = upnp_.status();
    broadcast("upnp.status", status.to_json());
    return HttpResponse::json(status.state == "mapped" || status.state == "disabled" ? 200 : 502,
                              status.to_json().dump());
}

HttpResponse Daemon::handle_config_update(const Json &body) {
    if (body.has("port") && body.at("port").is_number()) {
        int port = body.at("port").as_int();
        if (port < 1 || port > 65535) {
            return HttpResponse::json(400, json_error(400, "invalid_port", "port must be 1..65535"));
        }
        config_.port = port;
    }
    if (body.has("udp_enabled") && body.at("udp_enabled").is_bool()) {
        config_.udp_enabled = body.at("udp_enabled").boolean();
    }
    if (body.has("gateway_hint") && body.at("gateway_hint").is_string()) {
        config_.gateway_hint = body.at("gateway_hint").string();
    }
    if (body.has("social")) {
        const Json &s = body.at("social");
        if (s.has("enabled") && s.at("enabled").is_bool()) config_.social_enabled = s.at("enabled").boolean();
        if (s.has("bridge") && s.at("bridge").is_string()) config_.social_bridge = s.at("bridge").string();
        if (s.has("endpoint") && s.at("endpoint").is_string()) config_.social_endpoint = s.at("endpoint").string();
    }
    if (!config_.save(config_path_)) {
        return HttpResponse::json(500, json_error(500, "config_save_failed", "unable to write config.json"));
    }
    /* Social bridge token is held in memory only, supplied by the client Keychain
     * over the signed channel; it is never hardcoded or written to config.json. */
    std::string social_token = body.has("social")
                                   ? body.at("social").get("token").string()
                                   : "";
    social_.reconfigure(config_.social_bridge, config_.social_endpoint, social_token,
                        config_.social_enabled, config_.local_user_id);
    Json out = Json::make_object();
    out["saved"] = true;
    out["restart_required_for_port_change"] = true;
    out["port"] = config_.port;
    out["udp_enabled"] = config_.udp_enabled;
    return HttpResponse::json(200, out.dump());
}

HttpResponse Daemon::dispatch(const HttpRequest &req) {
    if (!verify_auth(req)) {
        return HttpResponse::json(401, json_error(401, "unauthorized",
            "missing or invalid pairing token HMAC-SHA256 signature"));
    }
    const std::string &method = req.method;
    const std::string &path = req.path;

    if (method == "GET" && path == "/v1/health") {
        Json j = Json::make_object();
        j["status"] = "ok";
        j["version"] = "0.1.0";
        j["port"] = config_.port;
        j["uptime_seconds"] = uptime_seconds();
        j["authenticated"] = true;
        j["upnp"] = upnp_.status().to_json();
        return HttpResponse::json(200, j.dump());
    }
    if (method == "GET" && path == "/v1/state") {
        Json snapshot = state_store_.snapshot(config_, upnp_.status());
        snapshot["daemon"]["uptime_seconds"] = uptime_seconds();
        snapshot["thermals"] = storage_.system_info().at("thermals");
        return HttpResponse::json(200, snapshot.dump());
    }
    if (method == "GET" && path == "/v1/telemetry") {
        return HttpResponse::json(200, state_store_.telemetry_feed().dump());
    }
    if (method == "GET" && path == "/v1/events") {
        uint64_t since = 0;
        try { since = std::stoull(query_value(req.query, "since")); } catch (...) {}
        return HttpResponse::json(200, state_store_.events_since(since).dump());
    }
    if (method == "GET" && path == "/v1/library") return HttpResponse::json(200, storage_.library().dump());
    if (method == "GET" && path == "/v1/trophies") return HttpResponse::json(200, storage_.trophies().dump());
    if (method == "GET" && path == "/v1/captures") return HttpResponse::json(200, storage_.captures().dump());
    if (method == "GET" && path == "/v1/saves") return HttpResponse::json(200, storage_.saves().dump());
    if (method == "GET" && path == "/v1/pkg/queue") return HttpResponse::json(200, pkg_queue_.list().dump());
    if (method == "GET" && path == "/v1/upnp/status") {
        return HttpResponse::json(200, upnp_.status().to_json().dump());
    }
    if (method == "POST" && path == "/v1/upnp/toggle") {
        Json body = Json::make_object();
        try { body = Json::parse(req.body); } catch (...) {}
        return handle_upnp_toggle(body);
    }
    if (method == "GET" && path == "/v1/config") {
        return HttpResponse::json(200, config_.to_json().dump());
    }
    if (method == "POST" && path == "/v1/config") {
        Json body;
        try { body = Json::parse(req.body); } catch (...) {
            return HttpResponse::json(400, json_error(400, "invalid_json", "expected JSON object"));
        }
        return handle_config_update(body);
    }
    if (method == "GET" && path == "/v1/social/status") {
        return HttpResponse::json(200, social_.status().dump());
    }
    if (method == "GET" && path == "/v1/social/dms") {
        return HttpResponse::json(200, social_.dms().dump());
    }
    if (method == "POST" && path == "/v1/social/reconnect") {
        return HttpResponse::json(200, social_.reconnect().dump());
    }
    if (method == "POST" && path == "/v1/social/presence") {
        Json body;
        try { body = Json::parse(req.body); } catch (...) {
            return HttpResponse::json(400, json_error(400, "invalid_json", "expected JSON object"));
        }
        return HttpResponse::json(200, social_.send_presence(body).dump());
    }
    if (method == "POST" && path == "/v1/social/dm") {
        Json body;
        try { body = Json::parse(req.body); } catch (...) {
            return HttpResponse::json(400, json_error(400, "invalid_json", "expected JSON object"));
        }
        return HttpResponse::json(200, social_.send_dm_text(
            body.get("thread_id").string(), body.get("body").string()).dump());
    }

    if (method == "GET" && path.compare(0, 13, "/v1/captures/") == 0 &&
        path.size() > 20 && path.compare(path.size() - 7, 7, "/export") == 0) {
        std::string id = path.substr(13, path.size() - 13 - 7);
        std::string bytes, mime;
        if (!storage_.capture_export(id, bytes, mime)) {
            return HttpResponse::json(404, json_error(404, "capture_not_found", "capture id not found"));
        }
        HttpResponse resp = HttpResponse::json(200, bytes);
        resp.content_type = mime;
        return resp;
    }

    if (method == "POST" && path == "/v1/pkg/queue") {
        std::string filename = req.header("x-jailpanion-filename", query_value(req.query, "filename"));
        Json item = pkg_queue_.push(filename, req.body);
        bool ok = !item.has("error");
        return HttpResponse::json(ok ? 201 : 400, item.dump());
    }
    if (method == "POST" && path.compare(0, 14, "/v1/pkg/queue/") == 0 &&
        path.size() > 22 && path.compare(path.size() - 8, 8, "/install") == 0) {
        std::string id = path.substr(14, path.size() - 14 - 8);
        Json body;
        try { body = Json::parse(req.body); } catch (...) {}
        Json out = pkg_queue_.install(id, body.get("confirm").boolean(false));
        return HttpResponse::json(out.has("error") ? 400 : 200, out.dump());
    }
    if (method == "DELETE" && path.compare(0, 14, "/v1/pkg/queue/") == 0 && path.size() > 14) {
        std::string id = path.substr(14);
        Json body;
        try { body = Json::parse(req.body); } catch (...) {}
        Json out = pkg_queue_.remove(id, body.get("confirm").boolean(true));
        return HttpResponse::json(out.has("error") ? 400 : 200, out.dump());
    }

    if (method == "POST" && path == "/v1/saves/backup") {
        Json body;
        try { body = Json::parse(req.body); } catch (...) {}
        return HttpResponse::json(200, storage_.save_backup(body.get("save_id").string()).dump());
    }
    if (method == "POST" && path == "/v1/saves/restore") {
        Json body;
        try { body = Json::parse(req.body); } catch (...) {}
        Json out = storage_.save_restore(body.get("archive").string(),
                                         body.get("confirm").boolean(false));
        return HttpResponse::json(out.has("error") ? 400 : 200, out.dump());
    }
    if (method == "POST" && path == "/v1/power") {
        Json body;
        try { body = Json::parse(req.body); } catch (...) {}
        Json out = storage_.power(body);
        return HttpResponse::json(out.has("error") ? 400 : 200, out.dump());
    }
    if (method == "POST" && path == "/v1/plugins/backup") {
        return HttpResponse::json(200, storage_.plugins_backup().dump());
    }
    if (method == "POST" && path == "/v1/plugins/restore") {
        Json body;
        try { body = Json::parse(req.body); } catch (...) {}
        Json out = storage_.plugins_restore(body.get("backup").string(),
                                            body.get("confirm").boolean(false));
        return HttpResponse::json(out.has("error") ? 400 : 200, out.dump());
    }
    if ((method == "POST" || method == "PUT") &&
        (path == "/v1/library/launch" || path == "/v1/library/close")) {
        Json body;
        try { body = Json::parse(req.body); } catch (...) {}
        std::string title_id = body.get("title_id").string();
        if (title_id.size() != 9) {
            return HttpResponse::json(400, json_error(400, "invalid_title_id", "title_id must be 9 alphanumeric chars"));
        }
        Json out = Json::make_object();
        out["title_id"] = title_id;
        out["action"] = path == "/v1/library/launch" ? "launch" : "close";
#if defined(JP_CONSOLE_TARGET) && JP_CONSOLE_TARGET
        out["dispatched"] = true;
#else
        out["dispatched"] = false;
        out["guard"] = "console_hardware_only";
#endif
        broadcast(out["action"].string(), out);
        return HttpResponse::json(200, out.dump());
    }
    return HttpResponse::json(404, json_error(404, "not_found", "endpoint not found"));
}

} // namespace jailpanion
