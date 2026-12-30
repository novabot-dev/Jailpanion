#ifndef JAILPANION_HTTP_HPP
#define JAILPANION_HTTP_HPP

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace jailpanion {

struct HttpRequest {
    std::string method;
    std::string path;      /* path only, without query */
    std::string query;
    std::string body;
    std::map<std::string, std::string> headers; /* lowercased keys */
    bool websocket_upgrade = false;

    std::string header(const std::string &name, const std::string &fallback = "") const {
        auto it = headers.find(name);
        return it == headers.end() ? fallback : it->second;
    }
};

struct HttpResponse {
    int status = 200;
    std::string reason = "OK";
    std::string content_type = "application/json; charset=utf-8";
    std::string body;
    std::map<std::string, std::string> extra_headers;

    static HttpResponse json(int status, const std::string &body) {
        HttpResponse r;
        r.status = status;
        r.body = body;
        return r;
    }
};

struct HttpHandlers {
    std::function<HttpResponse(const HttpRequest &)> on_request;
    std::function<bool(const HttpRequest &)> on_ws_authenticate;
    std::function<void(int, const std::string &)> on_ws_message;
    std::function<void(int)> on_ws_close;
};

class HttpServer {
public:
    HttpServer() = default;
    ~HttpServer();

    bool start(int port, const HttpHandlers &handlers);
    void stop();
    void broadcast_ws(const std::string &text);
    int port() const { return port_; }

private:
    void accept_loop();
    void handle_client(int fd);
    bool read_websocket_frame(int fd, int &opcode, std::string &payload);
    bool send_websocket_frame(int fd, int opcode, const std::string &payload);
    void close_client(int fd);

    int listen_fd_ = -1;
    int port_ = 0;
    std::atomic<bool> running_{false};
    HttpHandlers handlers_;
    std::thread accept_thread_;
    std::mutex clients_mutex_;
    std::unordered_map<int, std::shared_ptr<std::mutex>> ws_clients_;
    std::vector<std::thread> client_threads_;
};

} // namespace jailpanion

#endif // JAILPANION_HTTP_HPP
