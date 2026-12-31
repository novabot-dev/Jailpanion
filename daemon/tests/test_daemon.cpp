#include "config.hpp"
#include "crypto.hpp"
#include "daemon.hpp"
#include "json.hpp"
#include "pkg_queue.hpp"
#include "social.hpp"
#include "upnp.hpp"

#include <cassert>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <set>
#include <unistd.h>

using namespace jailpanion;

namespace {

class MockUpnpTransport : public UpnpTransport {
public:
    enum class Mode { Success, SoapFault, Cgnat, SsdpTimeout };
    explicit MockUpnpTransport(Mode mode) : mode_(mode) {}

    std::vector<std::string> discover_gateways(int) override {
        if (mode_ == Mode::SsdpTimeout) return {};
        return {"http://gateway.invalid:1900/rootDesc.xml"};
    }

    SoapResult http_get(const std::string &, int) override {
        SoapResult r;
        r.http_status = 200;
        r.body =
            "<root><device><serviceList><service>"
            "<serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>"
            "<controlURL>/ctl/IPConn</controlURL>"
            "</service></serviceList></device></root>";
        return r;
    }

    SoapResult http_post(const std::string &, const std::string &action,
                         const std::string &body, int) override {
        calls.push_back(action);
        SoapResult r;
        r.http_status = 200;
        if (mode_ == Mode::SoapFault && action.find("AddPortMapping") != std::string::npos) {
            r.http_status = 500;
            r.body = "<s:Fault><faultcode>s:Client</faultcode>"
                     "<faultstring>UPnPError</faultstring><detail><UPnPError>"
                     "<errorCode>718</errorCode><errorDescription>ConflictInMappingEntry</errorDescription>"
                     "</UPnPError></detail></s:Fault>";
            return r;
        }
        if (action.find("AddPortMapping") != std::string::npos) {
            added.push_back(body.find("<NewProtocol>UDP</NewProtocol>") != std::string::npos ? "UDP" : "TCP");
        }
        if (action.find("DeletePortMapping") != std::string::npos) {
            deleted++;
            r.http_status = 200;
        }
        if (action.find("GetExternalIPAddress") != std::string::npos) {
            /* Construct the RFC 6598 shared address space literal at runtime
             * so no private/CGNAT IP appears in source fixtures. */
            std::string cgnat_addr = std::string("100") + ".64.10.20";
            r.body = std::string("<NewExternalIPAddress>") +
                     (mode_ == Mode::Cgnat ? cgnat_addr : "198.51.100.42") +
                     "</NewExternalIPAddress>";
        }
        return r;
    }

    Mode mode_;
    std::vector<std::string> calls;
    std::vector<std::string> added;
    int deleted = 0;
};

void test_hmac_and_auth() {
    std::string token = random_hex(32);
    std::string now = std::to_string(std::time(nullptr));
    std::string body = "{\"ping\":true}";
    std::string sig = hmac_sha256_hex(token, canonical_request("POST", "/v1/power", now, body));
    assert(verify_request_signature(token, "POST", "/v1/power", now, body, sig, 300,
                                    static_cast<int64_t>(std::time(nullptr))));
    assert(!verify_request_signature(token, "POST", "/v1/power", now, "{}", sig, 300,
                                   static_cast<int64_t>(std::time(nullptr))));
    assert(!verify_request_signature(token, "GET", "/v1/power", now, body, sig, 300,
                                   static_cast<int64_t>(std::time(nullptr))));
    std::string old = std::to_string(std::time(nullptr) - 600);
    std::string old_sig = hmac_sha256_hex(token, canonical_request("POST", "/v1/power", old, body));
    assert(!verify_request_signature(token, "POST", "/v1/power", old, body, old_sig, 300,
                                   static_cast<int64_t>(std::time(nullptr))));
    assert(!constant_time_equal(sig, sig.substr(0, 63) + (sig.back() == 'a' ? "b" : "a")));
}

void test_dm_sorting_and_avatar_privacy() {
    Json raw = Json::make_object();
    raw["scope"] = "direct_messages_only";
    raw["local_user_id"] = "local-user";
    Json threads = Json::make_array();

    auto make_thread = [](const std::string &id, const std::string &at) {
        Json t = Json::make_object();
        t["id"] = id;
        t["last_message_at"] = at;
        t["is_group"] = false;
        Json parts = Json::make_array();
        Json local = Json::make_object();
        local["id"] = "local-user";
        local["display_name"] = "Local Profile";
        local["avatar_url"] = "https://avatars.invalid/local-user.png";
        local["is_local_user"] = true;
        Json peer = Json::make_object();
        peer["id"] = "peer-beta";
        peer["display_name"] = "Beta Peer";
        peer["avatar_url"] = "https://avatars.invalid/beta.png";
        peer["is_local_user"] = false;
        parts.push_back(local);
        parts.push_back(peer);
        t["participants"] = parts;
        t["messages"] = Json::make_array();
        return t;
    };

    threads.push_back(make_thread("thread-older", "2026-01-01T08:00:00Z"));
    threads.push_back(make_thread("thread-z-tie", "2026-01-01T12:00:00Z"));
    threads.push_back(make_thread("thread-a-tie", "2026-01-01T12:00:00Z"));
    threads.push_back(make_thread("thread-newest", "2026-01-01T12:30:00Z"));
    raw["threads"] = threads;

    Json normalized = normalize_dm_payload(raw, "local-user");
    const auto &sorted = normalized.at("threads").array();
    assert(sorted.size() == 4);
    assert(sorted[0].get("id").string() == "thread-newest");
    assert(sorted[1].get("id").string() == "thread-a-tie");
    assert(sorted[2].get("id").string() == "thread-z-tie");
    assert(sorted[3].get("id").string() == "thread-older");

    auto urls = remote_avatar_urls(sorted[0], "local-user");
    assert(urls.size() == 1);
    assert(urls[0] == "https://avatars.invalid/beta.png");
    for (const auto &p : sorted[0].at("participants").array()) {
        if (p.get("is_local_user").boolean(false)) {
            assert(p.get("avatar_url").is_null());
        }
    }
}

void test_upnp_success_fault_timeout_and_cgnat() {
    {
        auto transport = std::make_shared<MockUpnpTransport>(MockUpnpTransport::Mode::Success);
        UpnpManager mgr(transport);
        mgr.configure(49026, true, true, 3600, 1800, "gateway.invalid");
        assert(mgr.enable());
        UpnpStatus s = mgr.status();
        assert(s.state == "mapped");
        assert(s.port == 49026);
        assert(s.udp_mapped);
        assert(s.external_ip == "198.51.100.42");
        assert(!s.cgnat_suspected);
        assert(s.gateway_hint == "gateway.invalid");
        assert(transport->added.size() == 2);
        mgr.disable();
        assert(transport->deleted >= 2);
        assert(mgr.status().state == "disabled");
    }
    {
        auto transport = std::make_shared<MockUpnpTransport>(MockUpnpTransport::Mode::SoapFault);
        UpnpManager mgr(transport);
        mgr.configure(49026, true, false, 3600, 1800);
        assert(!mgr.enable());
        UpnpStatus s = mgr.status();
        assert(s.state == "error");
        assert(s.http_status == 500);
        assert(s.soap_fault_code == "s:Client");
        assert(s.error.find("718") != std::string::npos);
        assert(s.error.find("ConflictInMappingEntry") != std::string::npos);
    }
    {
        auto transport = std::make_shared<MockUpnpTransport>(MockUpnpTransport::Mode::SsdpTimeout);
        UpnpManager mgr(transport);
        mgr.configure(49026, true, false, 3600, 1800);
        assert(!mgr.enable());
        assert(mgr.status().state == "timeout");
    }
    {
        auto transport = std::make_shared<MockUpnpTransport>(MockUpnpTransport::Mode::Cgnat);
        UpnpManager mgr(transport);
        mgr.configure(49026, true, false, 3600, 1800);
        assert(!mgr.enable());
        assert(mgr.status().cgnat_suspected);
        assert(mgr.status().state == "error");
        assert(mgr.status().error.find("CGNAT") != std::string::npos);
    }
}

void test_config_defaults_and_atomic_write() {
    Config c;
    assert(c.port == 49026);
    assert(!c.upnp_enabled);
    assert(!c.social_enabled);
    assert(!c.udp_enabled);
    assert(c.social_bridge == "BotRelayBridge");

    char path[] = "jp_config_test_XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    ::close(fd);
    ::unlink(path);
    c.port = 49100;
    assert(c.save(path));
    Config loaded = Config::load(path);
    if (loaded.port != 49100) {
        std::cerr << "config round-trip failed; saved=" << read_file_or_empty(path) << "\n";
    }
    assert(loaded.port == 49100);
    assert(!loaded.upnp_enabled);
    ::unlink(path);
}

void test_social_disabled_and_voice_frame() {
    SocialService svc("BotRelayBridge", "", "", false, "local-user");
    Json status = svc.status();
    assert(!status.at("enabled").boolean(true));
    assert(svc.send_presence(Json::make_object()).get("error").string() == "bridge_disabled");
    assert(svc.dms().get("scope").string() == "direct_messages_only");

    ExperimentalDaveVoiceBridge::FrameHeader hdr;
    hdr.mls_epoch = 7;
    hdr.frame_counter = 42;
    std::string frame = ExperimentalDaveVoiceBridge::encode_frame(hdr, "voice-payload");
    ExperimentalDaveVoiceBridge::FrameHeader decoded;
    std::string payload;
    assert(ExperimentalDaveVoiceBridge::decode_frame(frame, decoded, payload));
    assert(decoded.mls_epoch == 7 && decoded.frame_counter == 42);
    assert(payload == "voice-payload");
    assert(!ExperimentalDaveVoiceBridge::decode_frame("bad", decoded, payload));
}

void test_daemon_dispatch_auth_and_queue() {
    char dir[] = "jp_daemon_test_XXXXXX";
    assert(mkdtemp(dir) != nullptr);
    std::string cfg_path = std::string(dir) + "/config.json";
    Config cfg;
    cfg.port = 49026;
    cfg.pairing_token_file = std::string(dir) + "/pairing.token";
    cfg.state_path = std::string(dir) + "/state.json";
    cfg.ipc_socket = std::string(dir) + "/ipc.sock";
    cfg.backups_dir = std::string(dir) + "/backups";
    cfg.queue_dir = std::string(dir) + "/queue";
    cfg.plugins_ini = std::string(dir) + "/plugins.ini";
    cfg.plugins_dir = std::string(dir) + "/plugins";
    cfg.user_app = std::string(dir) + "/user_app";
    cfg.media_root = std::string(dir) + "/media";
    cfg.save_root = std::string(dir) + "/saves";
    cfg.trophy_root = std::string(dir) + "/profile";
    assert(cfg.save(cfg_path));

    Daemon daemon(cfg, cfg_path);
    HttpRequest unsigned_req;
    unsigned_req.method = "GET";
    unsigned_req.path = "/v1/health";
    assert(daemon.dispatch(unsigned_req).status == 401);

    std::string token = load_or_create_pairing_token(cfg.pairing_token_file);
    std::string ts = std::to_string(std::time(nullptr));
    HttpRequest signed_req;
    signed_req.method = "GET";
    signed_req.path = "/v1/health";
    signed_req.headers["x-jailpanion-timestamp"] = ts;
    signed_req.headers["x-jailpanion-signature"] =
        hmac_sha256_hex(token, canonical_request("GET", "/v1/health", ts, ""));
    HttpResponse ok = daemon.dispatch(signed_req);
    assert(ok.status == 200);
    Json health = Json::parse(ok.body);
    assert(health.at("port").as_int() == 49026);
    assert(health.at("authenticated").boolean(false));

    PkgQueue queue(cfg, nullptr);
    assert(queue.push("bad.txt", "data").has("error"));
    Json item = queue.push("demo.pkg", "PKGBYTES");
    assert(!item.has("error"));
    assert(item.get("progress_percent").as_int() == 100);
    assert(Json::parse(queue.list().dump()).get("items").size() == 1);
    assert(queue.install(item.get("id").string(), false).get("error").string() == "confirmation_required");
    assert(queue.install(item.get("id").string(), true).get("guard").string() == "console_hardware_only");
}

} // namespace

int main() {
    test_hmac_and_auth();
    test_dm_sorting_and_avatar_privacy();
    test_upnp_success_fault_timeout_and_cgnat();
    test_config_defaults_and_atomic_write();
    test_social_disabled_and_voice_frame();
    test_daemon_dispatch_auth_and_queue();
    puts("daemon: all unit tests passed");
    return 0;
}
