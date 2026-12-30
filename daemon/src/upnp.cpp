#include "upnp.hpp"

#include <arpa/inet.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <netdb.h>
#include <netinet/in.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace jailpanion {
namespace {

std::string to_lower(std::string s) {
    for (char &c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::string xml_escape(const std::string &s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

bool parse_url(const std::string &url, std::string &host, int &port, std::string &path) {
    if (url.compare(0, 7, "http://") != 0) return false;
    size_t scheme_end = url.find("://");
    size_t host_start = scheme_end + 3;
    size_t path_start = url.find('/', host_start);
    std::string authority = path_start == std::string::npos
                                ? url.substr(host_start)
                                : url.substr(host_start, path_start - host_start);
    path = path_start == std::string::npos ? "/" : url.substr(path_start);
    size_t colon = authority.rfind(':');
    if (colon != std::string::npos) {
        host = authority.substr(0, colon);
        try { port = std::stoi(authority.substr(colon + 1)); } catch (...) { return false; }
    } else {
        host = authority;
        port = 80;
    }
    return !host.empty() && port > 0 && port <= 65535;
}

SoapResult do_http_request(const std::string &url, const std::string &method,
                           const std::string &soap_action, const std::string &body,
                           int timeout_ms) {
    SoapResult result;
    std::string host;
    int port = 80;
    std::string path;
    if (!parse_url(url, host, port, path)) {
        result.transport_error = "invalid gateway URL";
        return result;
    }
    addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *res = nullptr;
    if (::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) {
        result.transport_error = "DNS resolution failed for gateway";
        return result;
    }
    int fd = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) {
        ::freeaddrinfo(res);
        result.transport_error = "socket creation failed";
        return result;
    }
    timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    if (::connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
        ::close(fd);
        ::freeaddrinfo(res);
        result.transport_error = "gateway connection refused or timed out";
        return result;
    }
    ::freeaddrinfo(res);

    std::string req = method + " " + path + " HTTP/1.1\r\n" +
                      "Host: " + host + ":" + std::to_string(port) + "\r\n" +
                      "Connection: close\r\n";
    if (!soap_action.empty()) {
        req += "SOAPAction: \"" + soap_action + "\"\r\n";
        req += "Content-Type: text/xml; charset=\"utf-8\"\r\n";
        req += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    }
    req += "\r\n" + body;
    size_t sent = 0;
    while (sent < req.size()) {
        ssize_t n = ::send(fd, req.data() + sent, req.size() - sent, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            result.transport_error = "gateway request send failed";
            return result;
        }
        if (n == 0) break;
        sent += static_cast<size_t>(n);
    }
    std::string raw;
    char buf[4096];
    while (true) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                result.transport_error = "gateway response timed out";
            } else {
                result.transport_error = "gateway response read failed";
            }
            return result;
        }
        if (n == 0) break;
        raw.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);

    size_t sep = raw.find("\r\n\r\n");
    if (sep == std::string::npos) {
        result.transport_error = "malformed gateway HTTP response";
        return result;
    }
    std::string head = raw.substr(0, sep);
    result.body = raw.substr(sep + 4);
    std::istringstream lines(head);
    std::string status_line;
    std::getline(lines, status_line);
    std::istringstream sl(status_line);
    std::string http_version;
    sl >> http_version >> result.http_status;
    if (result.http_status == 0) result.transport_error = "missing gateway HTTP status";
    return result;
}

std::string local_ip_towards(const std::string &gateway_url) {
    std::string host;
    int port = 80;
    std::string path;
    if (!parse_url(gateway_url, host, port, path)) return "";
    int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return "";
    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) == 1 &&
        ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0) {
        sockaddr_in local;
        socklen_t len = sizeof(local);
        if (::getsockname(fd, reinterpret_cast<sockaddr *>(&local), &len) == 0) {
            char ip[INET_ADDRSTRLEN] = {0};
            ::inet_ntop(AF_INET, &local.sin_addr, ip, sizeof(ip));
            ::close(fd);
            return ip;
        }
    }
    ::close(fd);
    return "";
}

std::string soap_envelope(const std::string &action, const std::string &inner_xml) {
    return "<?xml version=\"1.0\"?>\r\n"
           "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
           "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
           "<s:Body><u:" + action + " xmlns:u=\"urn:schemas-upnp-org:service:WANIPConnection:1\">" +
           inner_xml + "</u:" + action + "></s:Body></s:Envelope>";
}

} // namespace

std::vector<std::string> RealUpnpTransport::discover_gateways(int timeout_ms) {
    std::vector<std::string> locations;
    int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return locations;
    int yes = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    sockaddr_in dest;
    std::memset(&dest, 0, sizeof(dest));
    dest.sin_family = AF_INET;
    dest.sin_port = htons(1900);
    ::inet_pton(AF_INET, "239.255.255.250", &dest.sin_addr);

    const std::string msearch =
        "M-SEARCH * HTTP/1.1\r\n"
        "HOST: 239.255.255.250:1900\r\n"
        "MAN: \"ssdp:discover\"\r\n"
        "MX: 2\r\n"
        "ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n";
    (void)::sendto(fd, msearch.data(), msearch.size(), 0,
                   reinterpret_cast<sockaddr *>(&dest), sizeof(dest));

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        char buf[4096];
        ssize_t n = ::recv(fd, buf, sizeof(buf) - 1, 0);
        if (n <= 0) break;
        buf[n] = '\0';
        std::istringstream lines(buf);
        std::string line;
        while (std::getline(lines, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            if (to_lower(trim(line.substr(0, colon))) == "location") {
                std::string loc = trim(line.substr(colon + 1));
                if (loc.compare(0, 7, "http://") == 0) locations.push_back(loc);
            }
        }
    }
    ::close(fd);
    return locations;
}

SoapResult RealUpnpTransport::http_get(const std::string &url, int timeout_ms) {
    return do_http_request(url, "GET", "", "", timeout_ms);
}

SoapResult RealUpnpTransport::http_post(const std::string &url, const std::string &soap_action,
                                        const std::string &body, int timeout_ms) {
    return do_http_request(url, "POST", soap_action, body, timeout_ms);
}

Json UpnpStatus::to_json() const {
    Json j = Json::make_object();
    j["state"] = state;
    j["error"] = error;
    j["http_status"] = http_status;
    j["soap_fault_code"] = soap_fault_code;
    j["soap_fault_string"] = soap_fault_string;
    j["gateway_hint"] = gateway_hint;
    j["external_ip"] = external_ip;
    j["internal_ip"] = internal_ip;
    j["port"] = port;
    j["udp_enabled"] = udp_enabled;
    j["udp_mapped"] = udp_mapped;
    j["lease_seconds"] = lease_seconds;
    j["cgnat_suspected"] = cgnat_suspected;
    j["mapped_at_epoch"] = mapped_at_epoch;
    return j;
}

UpnpManager::UpnpManager(std::shared_ptr<UpnpTransport> transport)
    : transport_(transport ? transport : std::make_shared<RealUpnpTransport>()) {}

UpnpManager::~UpnpManager() { shutdown(); }

void UpnpManager::configure(int port, bool enabled, bool udp_enabled,
                            int lease_seconds, int renew_before_seconds,
                            const std::string &gateway_hint) {
    std::lock_guard<std::mutex> lock(mutex_);
    port_ = port;
    enabled_ = enabled;
    udp_enabled_ = udp_enabled;
    lease_seconds_ = lease_seconds;
    renew_before_seconds_ = renew_before_seconds;
    if (!gateway_hint.empty()) gateway_hint_ = gateway_hint;
    status_.port = port;
    status_.udp_enabled = udp_enabled;
    status_.lease_seconds = lease_seconds;
    if (!enabled) {
        status_.state = "disabled";
        status_.error.clear();
        status_.cgnat_suspected = false;
    }
}

UpnpStatus UpnpManager::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

std::string UpnpManager::extract_xml_tag(const std::string &xml, const std::string &tag) {
    size_t colon = tag.find(':');
    std::string local = colon == std::string::npos ? tag : tag.substr(colon + 1);
    std::string open = "<" + local + ">";
    std::string close = "</" + local + ">";
    size_t a = xml.find(open);
    if (a == std::string::npos) {
        /* SOAP faults commonly use a namespace prefix, e.g. <s:faultcode>. */
        std::string needle = ":" + local + ">";
        size_t hit = xml.find(needle);
        if (hit != std::string::npos) {
            size_t lt = xml.rfind('<', hit);
            if (lt != std::string::npos) {
                std::string ns = xml.substr(lt + 1, hit - lt - 1);
                if (!ns.empty() && ns.find('<') == std::string::npos) {
                    open = "<" + ns + needle;
                    close = "</" + ns + local + ">";
                    a = xml.find(open);
                }
            }
        }
    }
    if (a == std::string::npos) return "";
    a += open.size();
    size_t b = xml.find(close, a);
    if (b == std::string::npos) return "";
    return trim(xml.substr(a, b - a));
}

std::string UpnpManager::resolve_url(const std::string &base, const std::string &path) {
    if (path.compare(0, 7, "http://") == 0) return path;
    std::string host;
    int port = 80;
    std::string base_path;
    if (!parse_url(base, host, port, base_path)) return "";
    std::string dir = base_path.substr(0, base_path.rfind('/') + 1);
    std::string clean = path;
    while (clean.compare(0, 2, "./") == 0) clean = clean.substr(2);
    if (!clean.empty() && clean[0] == '/') return "http://" + host + ":" + std::to_string(port) + clean;
    return "http://" + host + ":" + std::to_string(port) + dir + clean;
}

bool UpnpManager::is_rfc1918_or_cgnat(const std::string &ip) {
    unsigned a = 0, b = 0;
    if (std::sscanf(ip.c_str(), "%u.%u", &a, &b) != 2) return true;
    if (a == 10 || a == 127 || a == 0) return true;
    if (a == 172 && b >= 16 && b <= 31) return true;
    if (a == 192 && b == 168) return true;
    if (a == 169 && b == 254) return true;
    if (a == 100 && b >= 64 && b <= 127) return true; /* RFC 6598 CGNAT */
    return false;
}

void UpnpManager::set_error(const std::string &state, const std::string &message,
                            int http_status, const std::string &fault_code,
                            const std::string &fault_string) {
    status_.state = state;
    status_.error = message;
    status_.http_status = http_status;
    status_.soap_fault_code = fault_code;
    status_.soap_fault_string = fault_string;
    status_.cgnat_suspected = false;
    status_.udp_mapped = false;
}

bool UpnpManager::attempt_mapping(bool delete_first) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!enabled_) return false;
    status_.state = "mapping";
    status_.error.clear();
    status_.http_status = 0;
    status_.soap_fault_code.clear();
    status_.soap_fault_string.clear();
    status_.cgnat_suspected = false;

    std::vector<std::string> locations = transport_->discover_gateways(2500);
    if (locations.empty()) {
        set_error("timeout", "SSDP M-SEARCH timed out: no IGD gateway responded", 0, "", "");
        return false;
    }

    std::string description;
    std::string location;
    for (const auto &candidate : locations) {
        SoapResult get = transport_->http_get(candidate, 3000);
        if (!get.transport_error.empty() || get.http_status != 200) continue;
        if (get.body.find("WANIPConnection") != std::string::npos) {
            description = get.body;
            location = candidate;
            break;
        }
    }
    if (description.empty()) {
        set_error("error", "No WANIPConnection service found in gateway description", 0, "", "");
        return false;
    }

    std::string host;
    int hport = 80;
    std::string hpath;
    parse_url(location, host, hport, hpath);
    status_.gateway_hint = host;
    if (status_.internal_ip.empty()) status_.internal_ip = local_ip_towards(location);

    /* Locate the WANIPConnection service block and its controlURL. */
    size_t svc = description.find("WANIPConnection");
    std::string tail = svc == std::string::npos ? description : description.substr(svc);
    size_t cu = tail.find("<controlURL>");
    if (cu == std::string::npos) cu = tail.find("<controlURL ");
    std::string control_path;
    if (cu != std::string::npos) {
        size_t open_end = tail.find('>', cu);
        size_t close = tail.find("</controlURL>", open_end);
        if (open_end != std::string::npos && close != std::string::npos) {
            control_path = trim(tail.substr(open_end + 1, close - open_end - 1));
        }
    }
    if (control_path.empty()) {
        set_error("error", "WANIPConnection controlURL missing from gateway XML", 0, "", "");
        return false;
    }
    control_url_ = resolve_url(location, control_path);

    const std::string service_type = "urn:schemas-upnp-org:service:WANIPConnection:1";
    auto soap_call = [&](const std::string &action, const std::string &inner) {
        return transport_->http_post(control_url_, service_type + "#" + action,
                                     soap_envelope(action, inner), 4000);
    };

    auto report_fault = [&](const SoapResult &r, const std::string &action) -> bool {
        if (!r.transport_error.empty()) {
            bool timed_out = r.transport_error.find("timed out") != std::string::npos;
            set_error(timed_out ? "timeout" : "error",
                      action + ": " + r.transport_error, r.http_status, "", "");
            return false;
        }
        if (r.http_status < 200 || r.http_status >= 300) {
            std::string code = extract_xml_tag(r.body, "faultcode");
            std::string str = extract_xml_tag(r.body, "faultstring");
            std::string upnp_code = extract_xml_tag(r.body, "errorCode");
            std::string upnp_desc = extract_xml_tag(r.body, "errorDescription");
            std::string msg = "SOAP " + action + " failed: HTTP " + std::to_string(r.http_status);
            if (!code.empty()) msg += " " + code;
            if (!str.empty()) msg += " (" + str + ")";
            if (!upnp_code.empty()) msg += " UPnPError " + upnp_code;
            if (!upnp_desc.empty()) msg += ": " + upnp_desc;
            set_error("error", msg, r.http_status, code,
                      str.empty() ? upnp_desc : str);
            return false;
        }
        return true;
    };

    if (delete_first) {
        auto delete_inner = [&](const std::string &protocol) {
            return "<NewRemoteHost></NewRemoteHost>"
                   "<NewExternalPort>" + std::to_string(port_) + "</NewExternalPort>"
                   "<NewProtocol>" + protocol + "</NewProtocol>";
        };
        (void)soap_call("DeletePortMapping", delete_inner("TCP"));
        if (udp_enabled_) (void)soap_call("DeletePortMapping", delete_inner("UDP"));
    }

    auto add_mapping = [&](const std::string &protocol) -> bool {
        std::string inner =
            "<NewRemoteHost></NewRemoteHost>"
            "<NewExternalPort>" + std::to_string(port_) + "</NewExternalPort>"
            "<NewProtocol>" + protocol + "</NewProtocol>"
            "<NewInternalPort>" + std::to_string(port_) + "</NewInternalPort>"
            "<NewInternalClient>" + xml_escape(status_.internal_ip) + "</NewInternalClient>"
            "<NewEnabled>1</NewEnabled>"
            "<NewPortMappingDescription>Jailpanion</NewPortMappingDescription>"
            "<NewLeaseDuration>" + std::to_string(lease_seconds_) + "</NewLeaseDuration>";
        SoapResult add = soap_call("AddPortMapping", inner);
        if (!report_fault(add, "AddPortMapping (" + protocol + ")")) return false;
        std::string verify =
            "<NewRemoteHost></NewRemoteHost>"
            "<NewExternalPort>" + std::to_string(port_) + "</NewExternalPort>"
            "<NewProtocol>" + protocol + "</NewProtocol>";
        SoapResult check = soap_call("GetSpecificPortMappingEntry", verify);
        if (!report_fault(check, "GetSpecificPortMappingEntry (" + protocol + ")")) return false;
        std::string mapped_client = extract_xml_tag(check.body, "NewInternalClient");
        if (!mapped_client.empty() && mapped_client != status_.internal_ip) {
            set_error("error", "Port mapping points to a different internal client",
                      check.http_status, "", "");
            return false;
        }
        return true;
    };

    if (!add_mapping("TCP")) return false;
    status_.udp_mapped = false;
    if (udp_enabled_) {
        if (!add_mapping("UDP")) return false;
        status_.udp_mapped = true;
    }

    SoapResult ext = soap_call("GetExternalIPAddress", "");
    if (!report_fault(ext, "GetExternalIPAddress")) return false;
    status_.external_ip = extract_xml_tag(ext.body, "NewExternalIPAddress");
    if (status_.external_ip.empty() ||
        status_.external_ip == status_.internal_ip ||
        is_rfc1918_or_cgnat(status_.external_ip)) {
        status_.cgnat_suspected = true;
        status_.state = "error";
        status_.udp_mapped = false;
        status_.error = "UPnP reported an external address behind NAT/CGNAT (" +
                        (status_.external_ip.empty() ? "empty" : status_.external_ip) +
                        "); local port mapping cannot bypass carrier-grade NAT or double NAT";
        status_.http_status = ext.http_status;
        return false;
    }

    status_.state = "mapped";
    status_.error.clear();
    status_.mapped_at_epoch = static_cast<int64_t>(std::time(nullptr));
    return true;
}

bool UpnpManager::enable() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        enabled_ = true;
    }
    bool ok = attempt_mapping(false);
    /* Keep the renewal/retry loop alive even when the initial mapping failed
     * (e.g. SSDP timeout), so mappings recover without a client-triggered retry. */
    if (!renewing_) {
        renewing_ = true;
        renew_thread_ = std::thread(&UpnpManager::renew_loop, this);
    }
    return ok;
}

void UpnpManager::disable() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        enabled_ = false;
    }
    renewing_ = false;
    if (renew_thread_.joinable()) {
        renew_thread_.join();
        renew_thread_ = std::thread();
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (status_.state == "mapped" || status_.state == "mapping") {
            auto delete_inner = [&](const std::string &protocol) {
                return "<NewRemoteHost></NewRemoteHost>"
                       "<NewExternalPort>" + std::to_string(port_) + "</NewExternalPort>"
                       "<NewProtocol>" + protocol + "</NewProtocol>";
            };
            if (!control_url_.empty()) {
                SoapResult del = transport_->http_post(
                    control_url_, "urn:schemas-upnp-org:service:WANIPConnection:1#DeletePortMapping",
                    soap_envelope("DeletePortMapping", delete_inner("TCP")), 3000);
                if (udp_enabled_) {
                    (void)transport_->http_post(
                        control_url_, "urn:schemas-upnp-org:service:WANIPConnection:1#DeletePortMapping",
                        soap_envelope("DeletePortMapping", delete_inner("UDP")), 3000);
                }
                if (!del.transport_error.empty() || del.http_status >= 400) {
                    status_.error = "DeletePortMapping failed: HTTP " +
                                    std::to_string(del.http_status) + " " + del.transport_error;
                }
            }
        }
        status_.state = "disabled";
        status_.udp_mapped = false;
        status_.cgnat_suspected = false;
    }
}

void UpnpManager::shutdown() { disable(); }

void UpnpManager::renew_loop() {
    while (renewing_) {
        int seconds = lease_seconds_ - renew_before_seconds_;
        if (seconds < 1) seconds = 1;
        for (int i = 0; i < seconds && renewing_; ++i) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        if (!renewing_) break;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!enabled_) break;
        }
        (void)attempt_mapping(true);
    }
}

} // namespace jailpanion
