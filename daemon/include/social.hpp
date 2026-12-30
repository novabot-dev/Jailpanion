#ifndef JAILPANION_SOCIAL_HPP
#define JAILPANION_SOCIAL_HPP

#include "json.hpp"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace jailpanion {

class SocialBridge {
public:
    virtual ~SocialBridge() = default;
    virtual std::string name() const = 0;
    virtual Json health() const = 0;
    virtual Json send_presence(const Json &presence) = 0;
    virtual Json send_dm_text(const std::string &thread_id, const std::string &body) = 0;
    virtual Json sync_dms() = 0;
};

/* Webhook / bot relay for presence and DM text forwarding.
 * No network request is performed unless enabled with a user-supplied endpoint. */
class BotRelayBridge : public SocialBridge {
public:
    BotRelayBridge(std::string endpoint, std::string token, bool enabled);
    std::string name() const override { return "BotRelayBridge"; }
    Json health() const override;
    Json send_presence(const Json &presence) override;
    Json send_dm_text(const std::string &thread_id, const std::string &body) override;
    Json sync_dms() override;

private:
    Json post_json(const std::string &path, const Json &payload);
    std::string endpoint_;
    std::string token_;
    bool enabled_ = false;
};

/* Isolated DAVE / MLS-compatible voice framing adapter.
 * Frame layout (network byte order):
 *   magic 'JPDV' (4), version (1), flags (1), mls_epoch (4),
 *   frame_counter (4), payload_len (2), payload (payload_len)
 * Includes transform hooks and gateway DM / call-state sync.
 * Does not open external sockets until enabled with a user-supplied endpoint. */
class ExperimentalDaveVoiceBridge : public SocialBridge {
public:
    struct FrameHeader {
        uint16_t version = 1;
        uint8_t flags = 0;
        uint32_t mls_epoch = 0;
        uint32_t frame_counter = 0;
    };
    class TransformHook {
    public:
        virtual ~TransformHook() = default;
        virtual std::string transform(const std::string &pcm_frame) = 0;
    };

    ExperimentalDaveVoiceBridge(std::string endpoint, std::string token, bool enabled);
    std::string name() const override { return "ExperimentalDaveVoiceBridge"; }
    Json health() const override;
    Json send_presence(const Json &presence) override;
    Json send_dm_text(const std::string &thread_id, const std::string &body) override;
    Json sync_dms() override;

    static std::string encode_frame(const FrameHeader &header, const std::string &payload);
    static bool decode_frame(const std::string &frame, FrameHeader &header, std::string &payload);
    void set_transform_hook(std::shared_ptr<TransformHook> hook);
    Json call_state_sync(const std::string &thread_id, const std::string &state) const;

private:
    Json post_json(const std::string &path, const Json &payload);
    std::string endpoint_;
    std::string token_;
    bool enabled_ = false;
    std::shared_ptr<TransformHook> transform_;
};

/* Pure normalization helpers shared by daemon and test suites. */
bool sort_dm_threads_newest_first(std::vector<Json> &threads);
Json normalize_dm_payload(const Json &raw, const std::string &local_user_id);
std::vector<std::string> remote_avatar_urls(const Json &thread, const std::string &local_user_id);

class SocialService {
public:
    SocialService(const std::string &bridge_name, const std::string &endpoint,
                  const std::string &token, bool enabled, const std::string &local_user_id);

    void reconfigure(const std::string &bridge_name, const std::string &endpoint,
                     const std::string &token, bool enabled, const std::string &local_user_id);
    Json status() const;
    Json dms() const;
    Json send_presence(const Json &presence);
    Json send_dm_text(const std::string &thread_id, const std::string &body);
    Json reconnect();

private:
    std::string bridge_name_;
    std::string endpoint_;
    std::string token_;
    bool enabled_ = false;
    std::string local_user_id_;
    std::shared_ptr<SocialBridge> bridge_;
    mutable std::mutex mutex_;
    Json cached_dms_ = Json::make_object();
};

} // namespace jailpanion

#endif // JAILPANION_SOCIAL_HPP
