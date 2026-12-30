#ifndef JAILPANION_UPNP_HPP
#define JAILPANION_UPNP_HPP

#include "json.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace jailpanion {

struct SoapResult {
    int http_status = 0;
    std::string body;
    std::string transport_error; /* non-empty on socket / timeout failure */
};

class UpnpTransport {
public:
    virtual ~UpnpTransport() = default;
    /* Returns LOCATION URLs discovered via SSDP M-SEARCH. */
    virtual std::vector<std::string> discover_gateways(int timeout_ms) = 0;
    virtual SoapResult http_get(const std::string &url, int timeout_ms) = 0;
    virtual SoapResult http_post(const std::string &url, const std::string &soap_action,
                                 const std::string &body, int timeout_ms) = 0;
};

class RealUpnpTransport : public UpnpTransport {
public:
    std::vector<std::string> discover_gateways(int timeout_ms) override;
    SoapResult http_get(const std::string &url, int timeout_ms) override;
    SoapResult http_post(const std::string &url, const std::string &soap_action,
                         const std::string &body, int timeout_ms) override;
};

struct UpnpStatus {
    std::string state = "disabled"; /* disabled | idle | mapping | mapped | error | timeout */
    std::string error;
    int http_status = 0;
    std::string soap_fault_code;
    std::string soap_fault_string;
    std::string gateway_hint;
    std::string external_ip;
    std::string internal_ip;
    int port = 49026;
    bool udp_enabled = false;
    bool udp_mapped = false;
    int lease_seconds = 3600;
    bool cgnat_suspected = false;
    int64_t mapped_at_epoch = 0;

    Json to_json() const;
};

class UpnpManager {
public:
    explicit UpnpManager(std::shared_ptr<UpnpTransport> transport = nullptr);
    ~UpnpManager();

    void configure(int port, bool enabled, bool udp_enabled,
                   int lease_seconds, int renew_before_seconds,
                   const std::string &gateway_hint = "");
    bool enable();
    void disable();
    void shutdown();
    UpnpStatus status() const;

private:
    void renew_loop();
    bool attempt_mapping(bool delete_first);
    void set_error(const std::string &state, const std::string &message,
                   int http_status, const std::string &fault_code,
                   const std::string &fault_string);
    static std::string extract_xml_tag(const std::string &xml, const std::string &tag);
    static std::string resolve_url(const std::string &base, const std::string &path);
    static bool is_rfc1918_or_cgnat(const std::string &ip);

    std::shared_ptr<UpnpTransport> transport_;
    mutable std::mutex mutex_;
    UpnpStatus status_;
    bool enabled_ = false;
    bool udp_enabled_ = false;
    int port_ = 49026;
    int lease_seconds_ = 3600;
    int renew_before_seconds_ = 1800;
    std::string gateway_hint_;
    std::string control_url_;
    std::atomic<bool> renewing_{false};
    std::thread renew_thread_;
};

} // namespace jailpanion

#endif // JAILPANION_UPNP_HPP
