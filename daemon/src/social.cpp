#include "social.hpp"
#include "crypto.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>

namespace jailpanion {
namespace {

/* Executes curl with argv (no shell) and passes payload on stdin. */
Json curl_post_with_stdin(const std::string &endpoint, const std::string &path,
                          const std::string &signature, const std::string &body) {
    Json err = Json::make_object();
    if (endpoint.empty()) {
        err["error"] = "endpoint_not_configured";
        return err;
    }
    int in_pipe[2] = {-1, -1}, out_pipe[2] = {-1, -1};
    if (::pipe(in_pipe) != 0) {
        err["error"] = "pipe_failed";
        return err;
    }
    if (::pipe(out_pipe) != 0) {
        ::close(in_pipe[0]); ::close(in_pipe[1]);
        err["error"] = "pipe_failed";
        return err;
    }
    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(in_pipe[0]); ::close(in_pipe[1]);
        ::close(out_pipe[0]); ::close(out_pipe[1]);
        err["error"] = "fork_failed";
        return err;
    }
    if (pid == 0) {
        ::dup2(in_pipe[0], STDIN_FILENO);
        ::dup2(out_pipe[1], STDOUT_FILENO);
        ::close(in_pipe[0]); ::close(in_pipe[1]);
        ::close(out_pipe[0]); ::close(out_pipe[1]);
        std::string url = endpoint + path;
        std::string auth = "X-Jailpanion-Social-Signature: " + signature;
        char *argv[] = {
            const_cast<char *>("curl"),
            const_cast<char *>("--silent"),
            const_cast<char *>("--show-error"),
            const_cast<char *>("--max-time"), const_cast<char *>("10"),
            const_cast<char *>("-X"), const_cast<char *>("POST"),
            const_cast<char *>("-H"), const_cast<char *>("Content-Type: application/json"),
            const_cast<char *>("-H"), &auth[0],
            const_cast<char *>("--data-binary"), const_cast<char *>("@-"),
            &url[0],
            nullptr
        };
        ::execvp("curl", argv);
        ::_exit(127);
    }
    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    /* A relay that exits early must not kill the daemon with SIGPIPE. */
    (void)::signal(SIGPIPE, SIG_IGN);
    size_t sent = 0;
    while (sent < body.size()) {
        ssize_t n = ::write(in_pipe[1], body.data() + sent, body.size() - sent);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        sent += static_cast<size_t>(n);
    }
    ::close(in_pipe[1]);

    std::string response;
    char buf[2048];
    ssize_t n;
    while ((n = ::read(out_pipe[0], buf, sizeof(buf))) != 0) {
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        response.append(buf, static_cast<size_t>(n));
    }
    ::close(out_pipe[0]);

    int status = 0;
    ::waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        err["error"] = "external_relay_failed";
        err["curl_exit_code"] = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        err["detail"] = response.substr(0, 512);
        return err;
    }
    try {
        return Json::parse(response.empty() ? "{\"accepted\":true}" : response);
    } catch (...) {
        Json ok = Json::make_object();
        ok["raw_response"] = response.substr(0, 1024);
        return ok;
    }
}

} // namespace

bool sort_dm_threads_newest_first(std::vector<Json> &threads) {
    std::sort(threads.begin(), threads.end(), [](const Json &a, const Json &b) {
        std::string ta = a.get("last_message_at").string();
        std::string tb = b.get("last_message_at").string();
        if (ta != tb) return ta > tb;
        return a.get("id").string() < b.get("id").string();
    });
    return true;
}

std::vector<std::string> remote_avatar_urls(const Json &thread, const std::string &local_user_id) {
    std::vector<std::string> urls;
    if (!thread.is_object() || !thread.has("participants")) return urls;
    for (const auto &p : thread.at("participants").array()) {
        if (p.get("is_local_user").boolean(false) || p.get("id").string() == local_user_id) continue;
        std::string url = p.get("avatar_url").string();
        if (!url.empty()) urls.push_back(url);
    }
    return urls;
}

Json normalize_dm_payload(const Json &raw, const std::string &local_user_id) {
    Json out = Json::make_object();
    out["scope"] = "direct_messages_only";
    out["local_user_id"] = local_user_id;
    Json threads = Json::make_array();
    if (raw.is_object() && raw.get("scope").string() == "direct_messages_only" &&
        raw.has("threads") && raw.at("threads").is_array()) {
        for (const auto &src : raw.at("threads").array()) {
            Json t = src;
            if (!t.is_object()) continue;
            Json participants = Json::make_array();
            Json source_participants = t.get("participants", Json::make_array());
            for (const auto &p : source_participants.array()) {
                Json copy = p;
                /* Strict avatar privacy: never expose or fetch the local user's avatar. */
                if (copy.get("is_local_user").boolean(false) ||
                    copy.get("id").string() == local_user_id) {
                    copy["avatar_url"] = Json(nullptr);
                }
                participants.push_back(copy);
            }
            t["participants"] = participants;
            threads.push_back(t);
        }
    }
    std::vector<Json> sorted;
    for (const auto &t : threads.array()) sorted.push_back(t);
    sort_dm_threads_newest_first(sorted);
    Json final_threads = Json::make_array();
    for (const auto &t : sorted) final_threads.push_back(t);
    out["threads"] = final_threads;
    return out;
}

BotRelayBridge::BotRelayBridge(std::string endpoint, std::string token, bool enabled)
    : endpoint_(std::move(endpoint)), token_(std::move(token)), enabled_(enabled) {}

Json BotRelayBridge::post_json(const std::string &path, const Json &payload) {
    if (!enabled_) {
        Json err = Json::make_object();
        err["error"] = "bridge_disabled";
        return err;
    }
    std::string body = payload.dump();
    std::string sig = hmac_sha256_hex(token_, canonical_request("POST", path, "relay", body));
    return curl_post_with_stdin(endpoint_, path, sig, body);
}

Json BotRelayBridge::health() const {
    Json h = Json::make_object();
    h["bridge"] = name();
    h["enabled"] = enabled_;
    h["endpoint_configured"] = !endpoint_.empty();
    h["transport"] = "webhook_bot_relay";
    return h;
}

Json BotRelayBridge::send_presence(const Json &presence) {
    return post_json("/v1/relay/presence", presence);
}

Json BotRelayBridge::send_dm_text(const std::string &thread_id, const std::string &body) {
    Json payload = Json::make_object();
    payload["thread_id"] = thread_id;
    payload["body"] = body;
    return post_json("/v1/relay/dm", payload);
}

Json BotRelayBridge::sync_dms() {
    return post_json("/v1/relay/dms", Json::make_object());
}

ExperimentalDaveVoiceBridge::ExperimentalDaveVoiceBridge(std::string endpoint,
                                                         std::string token, bool enabled)
    : endpoint_(std::move(endpoint)), token_(std::move(token)), enabled_(enabled) {}

std::string ExperimentalDaveVoiceBridge::encode_frame(const FrameHeader &header,
                                                      const std::string &payload) {
    if (payload.size() > 0xFFFF) return "";
    std::string frame = "JPDV";
    frame.push_back(static_cast<char>(header.version & 0xFF));
    frame.push_back(static_cast<char>(header.flags & 0xFF));
    uint32_t be_epoch = __builtin_bswap32(header.mls_epoch);
    uint32_t be_counter = __builtin_bswap32(header.frame_counter);
    uint16_t be_len = __builtin_bswap16(static_cast<uint16_t>(payload.size()));
    frame.append(reinterpret_cast<const char *>(&be_epoch), 4);
    frame.append(reinterpret_cast<const char *>(&be_counter), 4);
    frame.append(reinterpret_cast<const char *>(&be_len), 2);
    frame += payload;
    return frame;
}

bool ExperimentalDaveVoiceBridge::decode_frame(const std::string &frame,
                                               FrameHeader &header, std::string &payload) {
    if (frame.size() < 16 || frame.compare(0, 4, "JPDV") != 0) return false;
    header.version = static_cast<uint16_t>(static_cast<uint8_t>(frame[4]));
    header.flags = static_cast<uint8_t>(frame[5]);
    uint32_t be_epoch = 0, be_counter = 0;
    uint16_t be_len = 0;
    std::memcpy(&be_epoch, frame.data() + 6, 4);
    std::memcpy(&be_counter, frame.data() + 10, 4);
    std::memcpy(&be_len, frame.data() + 14, 2);
    header.mls_epoch = __builtin_bswap32(be_epoch);
    header.frame_counter = __builtin_bswap32(be_counter);
    size_t len = __builtin_bswap16(be_len);
    if (frame.size() != 16 + len) return false;
    payload = frame.substr(16, len);
    return true;
}

void ExperimentalDaveVoiceBridge::set_transform_hook(std::shared_ptr<TransformHook> hook) {
    transform_ = std::move(hook);
}

Json ExperimentalDaveVoiceBridge::call_state_sync(const std::string &thread_id,
                                                   const std::string &state) const {
    Json j = Json::make_object();
    j["thread_id"] = thread_id;
    j["call_state"] = state;
    j["adapter"] = "ExperimentalDaveVoiceBridge";
    j["ios_routing_hooks"] = Json::make_array();
    j["ios_routing_hooks"].push_back("CallKit");
    j["ios_routing_hooks"].push_back("AVAudioSession");
    return j;
}

Json ExperimentalDaveVoiceBridge::post_json(const std::string &path, const Json &payload) {
    if (!enabled_) {
        Json err = Json::make_object();
        err["error"] = "bridge_disabled";
        return err;
    }
    std::string body = payload.dump();
    std::string sig = hmac_sha256_hex(token_, canonical_request("POST", path, "voice", body));
    return curl_post_with_stdin(endpoint_, path, sig, body);
}

Json ExperimentalDaveVoiceBridge::health() const {
    Json h = Json::make_object();
    h["bridge"] = name();
    h["enabled"] = enabled_;
    h["endpoint_configured"] = !endpoint_.empty();
    h["voice_frame"] = "DAVE/MLS-compatible transform hooks";
    h["transform_hook_installed"] = transform_ != nullptr;
    return h;
}

Json ExperimentalDaveVoiceBridge::send_presence(const Json &presence) {
    return post_json("/v1/voice/presence", presence);
}

Json ExperimentalDaveVoiceBridge::send_dm_text(const std::string &thread_id,
                                               const std::string &body) {
    Json payload = Json::make_object();
    payload["thread_id"] = thread_id;
    payload["body"] = body;
    return post_json("/v1/voice/dm", payload);
}

Json ExperimentalDaveVoiceBridge::sync_dms() {
    return post_json("/v1/voice/dms", Json::make_object());
}

SocialService::SocialService(const std::string &bridge_name, const std::string &endpoint,
                             const std::string &token, bool enabled,
                             const std::string &local_user_id)
    : bridge_name_(bridge_name), endpoint_(endpoint), token_(token),
      enabled_(enabled), local_user_id_(local_user_id) {
    if (enabled_) {
        if (bridge_name_ == "ExperimentalDaveVoiceBridge") {
            bridge_ = std::make_shared<ExperimentalDaveVoiceBridge>(endpoint_, token_, true);
        } else {
            bridge_ = std::make_shared<BotRelayBridge>(endpoint_, token_, true);
        }
    }
    cached_dms_ = normalize_dm_payload(cached_dms_, local_user_id_);
}

void SocialService::reconfigure(const std::string &bridge_name, const std::string &endpoint,
                                const std::string &token, bool enabled,
                                const std::string &local_user_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    bridge_name_ = bridge_name;
    endpoint_ = endpoint;
    token_ = token;
    enabled_ = enabled;
    local_user_id_ = local_user_id;
    bridge_.reset();
    if (enabled_) {
        if (bridge_name_ == "ExperimentalDaveVoiceBridge") {
            bridge_ = std::make_shared<ExperimentalDaveVoiceBridge>(endpoint_, token_, true);
        } else {
            bridge_ = std::make_shared<BotRelayBridge>(endpoint_, token_, true);
        }
    }
    cached_dms_ = normalize_dm_payload(cached_dms_, local_user_id_);
}

Json SocialService::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Json j = Json::make_object();
    j["enabled"] = enabled_;
    j["bridge"] = bridge_name_;
    j["default"] = "OFF";
    j["tos_risk_notice"] =
        "External messaging/voice bridges are optional and OFF by default. Enabling them may "
        "violate service terms and expose account risk. No external requests are made until enabled.";
    j["health"] = bridge_ ? bridge_->health() : Json::make_object();
    return j;
}

Json SocialService::dms() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return cached_dms_;
}

Json SocialService::send_presence(const Json &presence) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!bridge_) {
        Json disabled = Json::make_object();
        disabled["error"] = "bridge_disabled";
        return disabled;
    }
    return bridge_->send_presence(presence);
}

Json SocialService::send_dm_text(const std::string &thread_id, const std::string &body) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!bridge_) {
        Json disabled = Json::make_object();
        disabled["error"] = "bridge_disabled";
        return disabled;
    }
    return bridge_->send_dm_text(thread_id, body);
}

Json SocialService::reconnect() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!bridge_) {
        Json disabled = Json::make_object();
        disabled["error"] = "bridge_disabled";
        return disabled;
    }
    Json synced = bridge_->sync_dms();
    if (synced.has("threads") && synced.at("threads").is_array()) {
        cached_dms_ = normalize_dm_payload(synced, local_user_id_);
    }
    Json out = Json::make_object();
    out["health"] = bridge_->health();
    out["dms"] = cached_dms_;
    return out;
}

} // namespace jailpanion
