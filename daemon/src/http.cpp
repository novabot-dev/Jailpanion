#include "http.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <netinet/in.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace jailpanion {
namespace {

constexpr size_t kMaxBodyBytes = 64 * 1024 * 1024;
constexpr size_t kMaxWsPayload = 8 * 1024 * 1024;
const char *kWsGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

std::string to_lower(std::string s) {
    for (char &c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

uint32_t rol(uint32_t v, unsigned n) { return (v << n) | (v >> (32 - n)); }

std::array<uint8_t, 20> sha1_bytes(const std::string &data) {
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    uint64_t bitlen = static_cast<uint64_t>(data.size()) * 8;
    std::string padded = data;
    padded.push_back(static_cast<char>(0x80));
    while (padded.size() % 64 != 56) padded.push_back('\0');
    for (int i = 7; i >= 0; --i) {
        padded.push_back(static_cast<char>((bitlen >> (i * 8)) & 0xFF));
    }
    for (size_t offset = 0; offset < padded.size(); offset += 64) {
        uint32_t w[80];
        for (unsigned i = 0; i < 16; ++i) {
            const uint8_t *b = reinterpret_cast<const uint8_t *>(padded.data() + offset + i * 4);
            w[i] = (static_cast<uint32_t>(b[0]) << 24) | (static_cast<uint32_t>(b[1]) << 16) |
                   (static_cast<uint32_t>(b[2]) << 8) | static_cast<uint32_t>(b[3]);
        }
        for (unsigned i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (unsigned i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | ((~b) & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            uint32_t temp = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = temp;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::array<uint8_t, 20> out{};
    for (unsigned i = 0; i < 5; ++i) {
        out[i * 4] = static_cast<uint8_t>(h[i] >> 24);
        out[i * 4 + 1] = static_cast<uint8_t>(h[i] >> 16);
        out[i * 4 + 2] = static_cast<uint8_t>(h[i] >> 8);
        out[i * 4 + 3] = static_cast<uint8_t>(h[i]);
    }
    return out;
}

std::string base64(const uint8_t *data, size_t len) {
    static const char *alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
        if (i + 2 < len) v |= static_cast<uint32_t>(data[i + 2]);
        out.push_back(alphabet[(v >> 18) & 0x3F]);
        out.push_back(alphabet[(v >> 12) & 0x3F]);
        out.push_back(i + 1 < len ? alphabet[(v >> 6) & 0x3F] : '=');
        out.push_back(i + 2 < len ? alphabet[v & 0x3F] : '=');
    }
    return out;
}

int base64_digit(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* RFC 6455 requires a 16-byte nonce encoded as 24 base64 characters ending in "==". */
bool decode_websocket_key(const std::string &key, std::array<uint8_t, 16> &out) {
    if (key.size() != 24 || key[22] != '=' || key[23] != '=') return false;
    for (size_t i = 0; i < 22; ++i) {
        if (base64_digit(key[i]) < 0) return false;
    }
    for (size_t i = 0; i < 16; ++i) {
        size_t q = i / 3 * 4;
        auto digit = [](char c) -> uint32_t {
            int d = base64_digit(c);
            return d < 0 ? 0u : static_cast<uint32_t>(d);
        };
        uint32_t v = (digit(key[q]) << 18) | (digit(key[q + 1]) << 12) |
                     (digit(key[q + 2]) << 6) | digit(key[q + 3]);
        out[i] = static_cast<uint8_t>((v >> (16 - (i % 3) * 8)) & 0xFF);
    }
    return true;
}

bool recv_exact(int fd, char *buf, size_t n) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = ::recv(fd, buf + got, n - got, 0);
        if (r < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (r == 0) return false;
        got += static_cast<size_t>(r);
    }
    return true;
}

bool send_all(int fd, const char *buf, size_t n) {
    size_t sent = 0;
    while (sent < n) {
        ssize_t w = ::send(fd, buf + sent, n - sent, MSG_NOSIGNAL);
        if (w < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        sent += static_cast<size_t>(w);
    }
    return true;
}

std::string http_status_reason(int status) {
    switch (status) {
        case 200: return "OK";
        case 201: return "Created";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 408: return "Request Timeout";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        case 502: return "Bad Gateway";
        default: return "Status";
    }
}

} // namespace

HttpServer::~HttpServer() { stop(); }

bool HttpServer::start(int port, const HttpHandlers &handlers) {
    handlers_ = handlers;
    listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ < 0) return false;
    int yes = 1;
    ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes));

    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<uint16_t>(port));
    if (::bind(listen_fd_, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        ::close(listen_fd_);
        listen_fd_ = -1;
        return false;
    }
    if (::listen(listen_fd_, 64) != 0) {
        ::close(listen_fd_);
        listen_fd_ = -1;
        return false;
    }
    port_ = port;
    running_ = true;
    accept_thread_ = std::thread(&HttpServer::accept_loop, this);
    return true;
}

void HttpServer::stop() {
    if (!running_.exchange(false)) return;
    if (listen_fd_ >= 0) {
        ::shutdown(listen_fd_, SHUT_RDWR);
        ::close(listen_fd_);
        listen_fd_ = -1;
    }
    if (accept_thread_.joinable()) accept_thread_.join();
    {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        for (const auto &kv : ws_clients_) ::shutdown(kv.first, SHUT_RDWR);
    }
    for (auto &t : client_threads_) {
        if (t.joinable()) t.join();
    }
    client_threads_.clear();
}

void HttpServer::accept_loop() {
    while (running_) {
        int fd = ::accept(listen_fd_, nullptr, nullptr);
        if (fd < 0) {
            if (!running_) break;
            if (errno == EINTR) continue;
            break;
        }
        timeval tv{15, 0};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        client_threads_.emplace_back(&HttpServer::handle_client, this, fd);
    }
}

void HttpServer::close_client(int fd) {
    {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        auto it = ws_clients_.find(fd);
        if (it != ws_clients_.end()) {
            ws_clients_.erase(it);
            if (handlers_.on_ws_close) handlers_.on_ws_close(fd);
        }
    }
    ::shutdown(fd, SHUT_RDWR);
    ::close(fd);
}

void HttpServer::handle_client(int fd) {
    std::string head;
    char ch = 0;
    while (head.size() < 65536) {
        if (!recv_exact(fd, &ch, 1)) { close_client(fd); return; }
        head.push_back(ch);
        if (head.size() >= 4 && head.compare(head.size() - 4, 4, "\r\n\r\n") == 0) break;
    }
    if (head.size() >= 65536 || head.compare(head.size() - 4, 4, "\r\n\r\n") != 0) {
        close_client(fd);
        return;
    }

    std::istringstream lines(head);
    std::string request_line;
    std::getline(lines, request_line);
    if (!request_line.empty() && request_line.back() == '\r') request_line.pop_back();
    std::istringstream rl(request_line);
    std::string method, target, version;
    rl >> method >> target >> version;
    if (method.empty() || target.empty()) { close_client(fd); return; }

    HttpRequest req;
    req.method = method;
    size_t qpos = target.find('?');
    if (qpos == std::string::npos) {
        req.path = target;
    } else {
        req.path = target.substr(0, qpos);
        req.query = target.substr(qpos + 1);
    }
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        req.headers[to_lower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
    }

    size_t content_length = 0;
    try {
        content_length = static_cast<size_t>(std::stoul(req.header("content-length", "0")));
    } catch (...) {
        content_length = 0;
    }
    if (content_length > kMaxBodyBytes) {
        std::string resp = "HTTP/1.1 413 Payload Too Large\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
        (void)send_all(fd, resp.data(), resp.size());
        close_client(fd);
        return;
    }
    req.body.resize(content_length);
    if (content_length > 0 && !recv_exact(fd, &req.body[0], content_length)) {
        close_client(fd);
        return;
    }

    std::array<uint8_t, 16> ws_nonce{};
    bool is_ws = to_lower(req.header("upgrade")) == "websocket" &&
                 to_lower(req.header("connection")).find("upgrade") != std::string::npos &&
                 req.header("sec-websocket-version") == "13" &&
                 decode_websocket_key(req.header("sec-websocket-key"), ws_nonce);
    if (is_ws) {
        req.websocket_upgrade = true;
        if (!handlers_.on_ws_authenticate || !handlers_.on_ws_authenticate(req)) {
            std::string resp = "HTTP/1.1 401 Unauthorized\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
            (void)send_all(fd, resp.data(), resp.size());
            close_client(fd);
            return;
        }
        auto digest = sha1_bytes(req.header("sec-websocket-key") + kWsGuid);
        std::string accept = base64(digest.data(), digest.size());
        std::string resp =
            "HTTP/1.1 101 Switching Protocols\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Accept: " + accept + "\r\n\r\n";
        if (!send_all(fd, resp.data(), resp.size())) { close_client(fd); return; }
        {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            ws_clients_[fd] = std::make_shared<std::mutex>();
        }
        int opcode = 0;
        std::string payload;
        while (running_ && read_websocket_frame(fd, opcode, payload)) {
            if (opcode == 0x8) break; /* close */
            if (opcode == 0x9) { (void)send_websocket_frame(fd, 0xA, payload); continue; } /* ping -> pong */
            if (opcode == 0x1 && handlers_.on_ws_message) handlers_.on_ws_message(fd, payload);
        }
        close_client(fd);
        return;
    }

    HttpResponse resp = handlers_.on_request
                            ? handlers_.on_request(req)
                            : HttpResponse::json(404, "{\"error\":\"not_found\"}");
    std::string out = "HTTP/1.1 " + std::to_string(resp.status) + " " +
                      http_status_reason(resp.status) + "\r\n" +
                      "Content-Type: " + resp.content_type + "\r\n" +
                      "Content-Length: " + std::to_string(resp.body.size()) + "\r\n" +
                      "Cache-Control: no-store\r\n";
    for (const auto &kv : resp.extra_headers) {
        out += kv.first + ": " + kv.second + "\r\n";
    }
    out += "Connection: close\r\n\r\n";
    out += resp.body;
    (void)send_all(fd, out.data(), out.size());
    close_client(fd);
}

bool HttpServer::read_websocket_frame(int fd, int &opcode, std::string &payload) {
    uint8_t hdr[2];
    if (!recv_exact(fd, reinterpret_cast<char *>(hdr), 2)) return false;
    if (!(hdr[0] & 0x80) || (hdr[0] & 0x70) != 0) return false; /* FIN + RSV bits */
    opcode = hdr[0] & 0x0F;
    bool masked = (hdr[1] & 0x80) != 0;
    if (!masked) return false; /* RFC 6455: client frames must be masked */
    uint64_t len = hdr[1] & 0x7F;
    if ((opcode == 0x8 || opcode == 0x9 || opcode == 0xA) && len > 125) return false;
    if (len == 126) {
        uint8_t ext[2];
        if (!recv_exact(fd, reinterpret_cast<char *>(ext), 2)) return false;
        len = (static_cast<uint64_t>(ext[0]) << 8) | ext[1];
    } else if (len == 127) {
        uint8_t ext[8];
        if (!recv_exact(fd, reinterpret_cast<char *>(ext), 8)) return false;
        len = 0;
        for (int i = 0; i < 8; ++i) len = (len << 8) | ext[i];
    }
    if (len > kMaxWsPayload) return false;
    uint8_t mask[4] = {0, 0, 0, 0};
    if (masked && !recv_exact(fd, reinterpret_cast<char *>(mask), 4)) return false;
    payload.resize(static_cast<size_t>(len));
    if (len > 0 && !recv_exact(fd, &payload[0], static_cast<size_t>(len))) return false;
    if (masked) {
        for (size_t i = 0; i < payload.size(); ++i) {
            payload[i] = static_cast<char>(payload[i] ^ mask[i % 4]);
        }
    }
    return true;
}

bool HttpServer::send_websocket_frame(int fd, int opcode, const std::string &payload) {
    std::shared_ptr<std::mutex> lock;
    {
        std::lock_guard<std::mutex> guard(clients_mutex_);
        auto it = ws_clients_.find(fd);
        if (it == ws_clients_.end()) return false;
        lock = it->second;
    }
    std::lock_guard<std::mutex> frame_lock(*lock);
    std::string frame;
    frame.push_back(static_cast<char>(0x80 | (opcode & 0x0F)));
    size_t n = payload.size();
    if (n < 126) {
        frame.push_back(static_cast<char>(n));
    } else if (n < 65536) {
        frame.push_back(126);
        frame.push_back(static_cast<char>((n >> 8) & 0xFF));
        frame.push_back(static_cast<char>(n & 0xFF));
    } else {
        frame.push_back(127);
        for (int i = 7; i >= 0; --i) frame.push_back(static_cast<char>((n >> (i * 8)) & 0xFF));
    }
    frame += payload;
    return send_all(fd, frame.data(), frame.size());
}

void HttpServer::broadcast_ws(const std::string &text) {
    std::vector<std::pair<int, std::shared_ptr<std::mutex>>> targets;
    {
        std::lock_guard<std::mutex> guard(clients_mutex_);
        for (const auto &kv : ws_clients_) targets.emplace_back(kv.first, kv.second);
    }
    for (const auto &t : targets) {
        std::lock_guard<std::mutex> frame_lock(*t.second);
        std::string frame;
        frame.push_back(static_cast<char>(0x81));
        size_t n = text.size();
        if (n < 126) frame.push_back(static_cast<char>(n));
        else if (n < 65536) {
            frame.push_back(126);
            frame.push_back(static_cast<char>((n >> 8) & 0xFF));
            frame.push_back(static_cast<char>(n & 0xFF));
        } else {
            frame.push_back(127);
            for (int i = 7; i >= 0; --i) frame.push_back(static_cast<char>((n >> (i * 8)) & 0xFF));
        }
        frame += text;
        (void)send_all(t.first, frame.data(), frame.size());
    }
}

} // namespace jailpanion
