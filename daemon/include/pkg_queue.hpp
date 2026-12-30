#ifndef JAILPANION_PKG_QUEUE_HPP
#define JAILPANION_PKG_QUEUE_HPP

#include "config.hpp"
#include "json.hpp"

#include <functional>
#include <mutex>
#include <string>

namespace jailpanion {

class PkgQueue {
public:
    using EventFn = std::function<void(const std::string &, const Json &)>;

    PkgQueue(const Config &config, EventFn on_event);

    Json list() const;
    Json push(const std::string &filename, const std::string &bytes);
    Json install(const std::string &id, bool confirm);
    Json remove(const std::string &id, bool confirm);

private:
    void persist_locked();
    void emit(const std::string &type, const Json &payload) const;
    Config config_;
    EventFn on_event_;
    mutable std::mutex mutex_;
    Json entries_ = Json::make_array();
};

} // namespace jailpanion

#endif // JAILPANION_PKG_QUEUE_HPP
