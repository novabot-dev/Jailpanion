#include "storage.hpp"
#include "crypto.hpp"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fstream>
#include <iterator>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

#if defined(JP_USE_SQLITE)
#include <sqlite3.h>
#endif

#if defined(JP_CONSOLE_TARGET) && JP_CONSOLE_TARGET
/* Weak console SDK hooks: resolved by the target SDK when present, otherwise
 * safe no-ops so host builds and toolchains with different SDK layouts compile. */
extern "C" int scePowerRequestColdReset(void) __attribute__((weak));
extern "C" int scePowerRequestSuspend(void) __attribute__((weak));
extern "C" int scePowerRequestStandby(void) __attribute__((weak));
#endif

namespace jailpanion {
namespace {

std::string iso8601_epoch(int64_t epoch) {
    time_t raw = static_cast<time_t>(epoch);
    struct tm utc;
    gmtime_r(&raw, &utc);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buf;
}

bool ends_with(const std::string &s, const std::string &suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::vector<std::string> list_entries(const std::string &dir) {
    std::vector<std::string> out;
    DIR *d = ::opendir(dir.c_str());
    if (!d) return out;
    while (dirent *e = ::readdir(d)) {
        std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        out.push_back(name);
    }
    ::closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

uint64_t recursive_size(const std::string &path) {
    struct stat st;
    if (::lstat(path.c_str(), &st) != 0) return 0;
    if (!S_ISDIR(st.st_mode)) return static_cast<uint64_t>(st.st_size);
    uint64_t total = 0;
    for (const auto &name : list_entries(path)) {
        total += recursive_size(path + "/" + name);
    }
    return total;
}

void collect_files(const std::string &dir, const std::string &prefix,
                   std::vector<std::pair<std::string, std::string>> &out) {
    for (const auto &name : list_entries(dir)) {
        std::string full = dir + "/" + name;
        std::string rel = prefix.empty() ? name : prefix + "/" + name;
        struct stat st;
        if (::lstat(full.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) collect_files(full, rel, out);
        else if (S_ISREG(st.st_mode)) out.emplace_back(rel, full);
    }
}

std::string file_extension_lower(const std::string &name) {
    size_t dot = name.rfind('.');
    std::string ext = dot == std::string::npos ? "" : name.substr(dot);
    for (char &c : ext) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return ext;
}

std::string xml_tag(const std::string &xml, const std::string &tag, size_t from = 0) {
    std::string open = "<" + tag;
    size_t a = xml.find(open, from);
    if (a == std::string::npos) return "";
    size_t gt = xml.find('>', a);
    if (gt == std::string::npos) return "";
    std::string close = "</" + tag + ">";
    size_t b = xml.find(close, gt);
    if (b == std::string::npos) return "";
    std::string val = xml.substr(gt + 1, b - gt - 1);
    while (!val.empty() && (val.front() == ' ' || val.front() == '\n')) val.erase(val.begin());
    while (!val.empty() && (val.back() == ' ' || val.back() == '\n' || val.back() == '\r')) val.pop_back();
    return val;
}

std::string xml_attr(const std::string &tag_text, const std::string &attr) {
    std::string key = attr + "=\"";
    size_t a = tag_text.find(key);
    if (a == std::string::npos) return "";
    a += key.size();
    size_t b = tag_text.find('"', a);
    return b == std::string::npos ? "" : tag_text.substr(a, b - a);
}

void append_u32(std::string &out, uint32_t v) {
    for (int i = 3; i >= 0; --i) out.push_back(static_cast<char>((v >> (i * 8)) & 0xFF));
}

bool read_u32(const std::string &data, size_t &pos, uint32_t &out) {
    if (pos + 4 > data.size()) return false;
    out = 0;
    for (int i = 0; i < 4; ++i) {
        out = (out << 8) | static_cast<uint8_t>(data[pos + i]);
    }
    pos += 4;
    return true;
}

} // namespace

int64_t uptime_seconds() {
    std::ifstream f("/proc/uptime");
    double seconds = 0.0;
    f >> seconds;
    return static_cast<int64_t>(seconds);
}

double read_thermal_celsius(const std::string &path) {
    std::ifstream f(path);
    double millis = 0.0;
    if (!(f >> millis)) return 0.0;
    return millis / 1000.0;
}

std::string Storage::capture_root() const {
    return config_.media_root + "/captures";
}

Json Storage::library() const {
    Json result = Json::make_object();
    result["schema_version"] = "1.0";
    Json items = Json::make_array();
    Json errors = Json::make_array();

#if defined(JP_USE_SQLITE)
    sqlite3 *db = nullptr;
    if (::sqlite3_open_v2(config_.library_db.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK) {
        sqlite3_stmt *stmt = nullptr;
        const char *sql = "SELECT title_id, name, version, size_bytes FROM installed_titles ORDER BY title_id";
        if (::sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
            while (::sqlite3_step(stmt) == SQLITE_ROW) {
                Json item = Json::make_object();
                const unsigned char *tid = ::sqlite3_column_text(stmt, 0);
                const unsigned char *name = ::sqlite3_column_text(stmt, 1);
                const unsigned char *ver = ::sqlite3_column_text(stmt, 2);
                item["title_id"] = tid ? reinterpret_cast<const char *>(tid) : "";
                item["name"] = name ? reinterpret_cast<const char *>(name) : "";
                item["version"] = ver ? reinterpret_cast<const char *>(ver) : "0.0.0";
                item["size_bytes"] = static_cast<long long>(::sqlite3_column_int64(stmt, 3));
                item["category"] = "installed";
                item["launchable"] = true;
                items.push_back(item);
            }
            ::sqlite3_finalize(stmt);
        } else {
            errors.push_back(std::string("app.db query unavailable: ") + ::sqlite3_errmsg(db));
        }
        ::sqlite3_close(db);
    }
#endif

    /* Read-only /user/app/ inspection supplements or replaces the DB view. */
    for (const auto &name : list_entries(config_.user_app)) {
        std::string dir = config_.user_app + "/" + name;
        struct stat st;
        if (::stat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        bool exists = false;
        for (const auto &it : items.array()) {
            if (it.get("title_id").string() == name) { exists = true; break; }
        }
        if (exists) continue;
        Json item = Json::make_object();
        item["title_id"] = name;
        item["name"] = name;
        item["version"] = "0.0.0";
        item["size_bytes"] = static_cast<long long>(recursive_size(dir));
        item["category"] = "homebrew";
        item["launchable"] = true;
        item["installed_at"] = iso8601_epoch(static_cast<int64_t>(st.st_mtime));
        items.push_back(item);
    }

    uint64_t used = recursive_size(config_.user_app) + recursive_size(config_.media_root);
    result["storage"] = Json::make_object();
    result["storage"]["used_bytes"] = static_cast<long long>(used);
    result["storage"]["total_bytes"] = 0;
    result["storage"]["free_bytes"] = 0;
    result["items"] = items;
    result["queue"] = Json::make_array();
    result["read_only_warnings"] = errors;
    return result;
}

Json Storage::trophies() const {
    Json root = Json::make_object();
    root["schema_version"] = "1.0";
    root["local_user_id"] = config_.local_user_id;

    Json tiers = Json::make_array();
    const char *tier_names[] = {"Platinum", "Gold", "Silver", "Bronze"};
    for (const char *name : tier_names) {
        Json t = Json::make_object();
        t["name"] = name;
        t["unlocked"] = 0;
        t["total"] = 0;
        tiers.push_back(t);
    }
    root["tiers"] = tiers;
    Json games = Json::make_array();

    for (const auto &profile : list_entries(config_.trophy_root)) {
        std::string trophy_dir = config_.trophy_root + "/" + profile + "/trophy";
        for (const auto &file : list_entries(trophy_dir)) {
            if (!ends_with(file, ".xml")) continue;
            std::string text = read_file_or_empty(trophy_dir + "/" + file);
            std::string title_id = xml_attr(text.substr(0, std::min<size_t>(text.size(), 4096)), "title_id");
            Json game = Json::make_object();
            game["title_id"] = title_id.empty() ? file : title_id;
            game["title"] = title_id.empty() ? file : title_id;
            Json entries = Json::make_array();
            size_t pos = 0;
            while (true) {
                size_t tag_pos = text.find("<trophy ", pos);
                if (tag_pos == std::string::npos) break;
                size_t tag_end = text.find('>', tag_pos);
                if (tag_end == std::string::npos) break;
                std::string tag = text.substr(tag_pos, tag_end - tag_pos);
                size_t close = text.find("</trophy>", tag_end);
                std::string body_text = close == std::string::npos
                                            ? text.substr(tag_end + 1)
                                            : text.substr(tag_end + 1, close - tag_end - 1);
                Json e = Json::make_object();
                e["id"] = xml_attr(tag, "id");
                e["name"] = xml_tag(body_text, "name");
                std::string grade = xml_tag(body_text, "grade");
                if (!grade.empty() && grade[0] >= 'a' && grade[0] <= 'z') {
                    grade[0] = static_cast<char>(grade[0] - 'a' + 'A');
                }
                e["tier"] = grade.empty() ? "Bronze" : grade;
                std::string unlocked_raw = xml_tag(body_text, "unlocked");
                bool unlocked = unlocked_raw == "1" || unlocked_raw == "true";
                e["unlocked"] = unlocked;
                std::string at = xml_tag(body_text, "unlocked_at");
                e["unlocked_at"] = at.empty() ? Json(nullptr) : Json(at);
                e["description"] = xml_tag(body_text, "description");
                entries.push_back(e);
                pos = close == std::string::npos ? text.size() : close + 9;
            }
            game["entries"] = entries;
            int unlocked_count = 0;
            for (const auto &e : entries.array()) {
                if (e.get("unlocked").boolean(false)) unlocked_count++;
                for (auto &t : tiers.array()) {
                    if (t.get("name").string() == e.get("tier").string()) {
                        t["total"] = t["total"].as_int() + 1;
                        if (e.get("unlocked").boolean(false)) {
                            t["unlocked"] = t["unlocked"].as_int() + 1;
                        }
                    }
                }
            }
            game["unlocked"] = unlocked_count;
            game["total"] = static_cast<int>(entries.size());
            games.push_back(game);
        }
    }
    root["games"] = games;
    return root;
}

Json Storage::captures() const {
    Json root = Json::make_object();
    root["schema_version"] = "1.0";
    Json items = Json::make_array();
    for (const auto &dir : {config_.media_root + "/screenshots",
                            config_.media_root + "/videos",
                            capture_root()}) {
        std::vector<std::pair<std::string, std::string>> files;
        collect_files(dir, "", files);
        for (const auto &kv : files) {
            std::string ext = file_extension_lower(kv.second);
            if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" &&
                ext != ".mp4" && ext != ".webm") continue;
            struct stat st;
            if (::stat(kv.second.c_str(), &st) != 0) continue;
            std::string digest = to_hex(
                reinterpret_cast<const uint8_t *>(kv.second.data()), kv.second.size());
            Json item = Json::make_object();
            item["id"] = digest.substr(0, 16);
            item["kind"] = (ext == ".mp4" || ext == ".webm") ? "clip" : "screenshot";
            item["filename"] = kv.first;
            item["created_at"] = iso8601_epoch(static_cast<int64_t>(st.st_mtime));
            item["size_bytes"] = static_cast<long long>(st.st_size);
            item["media_url"] = "/v1/captures/" + item["id"].string() + "/export";
            items.push_back(item);
        }
    }
    root["items"] = items;
    return root;
}

bool Storage::capture_export(const std::string &id, std::string &out_bytes, std::string &out_mime) const {
    Json all = captures();
    Json items = all.get("items");
    for (const auto &item : items.array()) {
        if (item.get("id").string() != id) continue;
        std::string filename = item.get("filename").string();
        for (const auto &dir : {config_.media_root + "/screenshots",
                                config_.media_root + "/videos",
                                capture_root()}) {
            std::string candidate = dir + "/" + filename;
            struct stat st;
            if (::stat(candidate.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
                std::ifstream f(candidate, std::ios::binary);
                out_bytes.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
                std::string ext = file_extension_lower(filename);
                out_mime = ext == ".png" ? "image/png"
                           : (ext == ".jpg" || ext == ".jpeg") ? "image/jpeg"
                           : ext == ".mp4" ? "video/mp4"
                           : "video/webm";
                return true;
            }
        }
    }
    return false;
}

Json Storage::saves() const {
    Json root = Json::make_object();
    root["schema_version"] = "1.0";
    Json items = Json::make_array();
    for (const auto &name : list_entries(config_.save_root)) {
        std::string dir = config_.save_root + "/" + name;
        struct stat st;
        if (::stat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        size_t count = 0;
        for (const auto &sub : list_entries(dir)) {
            std::vector<std::pair<std::string, std::string>> files;
            collect_files(dir + "/" + sub, "", files);
            count += files.size();
        }
        Json item = Json::make_object();
        item["id"] = name;
        item["title_id"] = name.substr(0, 9);
        item["size_bytes"] = static_cast<long long>(recursive_size(dir));
        item["file_count"] = static_cast<int>(count);
        item["modified_at"] = iso8601_epoch(static_cast<int64_t>(st.st_mtime));
        items.push_back(item);
    }
    root["items"] = items;
    return root;
}

Json Storage::save_backup(const std::string &save_id) const {
    Json err = Json::make_object();
    if (save_id.empty() || save_id.find("..") != std::string::npos || save_id.find('/') != std::string::npos) {
        err["error"] = "invalid_save_id";
        return err;
    }
    std::string dir = config_.save_root + "/" + save_id;
    struct stat st;
    if (::stat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
        err["error"] = "save_not_found";
        return err;
    }
    std::vector<std::pair<std::string, std::string>> files;
    collect_files(dir, "", files);
    std::string archive = "JPSAVE1";
    append_u32(archive, static_cast<uint32_t>(files.size()));
    for (const auto &kv : files) {
        std::ifstream f(kv.second, std::ios::binary);
        std::string content{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
        append_u32(archive, static_cast<uint32_t>(kv.first.size()));
        archive += kv.first;
        append_u32(archive, static_cast<uint32_t>(content.size()));
        archive += content;
    }
    std::string out_path = config_.backups_dir + "/" + save_id + ".jpsave";
    if (!atomic_write_file(out_path, archive, 0600)) {
        err["error"] = "backup_write_failed";
        return err;
    }
    Json ok = Json::make_object();
    ok["archive"] = out_path;
    ok["file_count"] = static_cast<int>(files.size());
    ok["size_bytes"] = static_cast<long long>(archive.size());
    return ok;
}

Json Storage::save_restore(const std::string &archive_path, bool confirm) const {
    Json err = Json::make_object();
    if (!confirm) { err["error"] = "confirmation_required"; return err; }
    if (archive_path.find("..") != std::string::npos) { err["error"] = "invalid_archive_path"; return err; }
    std::string data = read_file_or_empty(archive_path);
    if (data.compare(0, 7, "JPSAVE1") != 0) { err["error"] = "invalid_archive_format"; return err; }
    size_t pos = 7;
    uint32_t count = 0;
    if (!read_u32(data, pos, count)) { err["error"] = "truncated_archive"; return err; }
    std::string temp_dir = config_.backups_dir + "/restore_tmp";
    ::mkdir(config_.backups_dir.c_str(), 0755);
    ::mkdir(temp_dir.c_str(), 0755);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t name_len = 0, content_len = 0;
        if (!read_u32(data, pos, name_len) || pos + name_len > data.size()) {
            err["error"] = "truncated_archive";
            return err;
        }
        std::string rel = data.substr(pos, name_len);
        pos += name_len;
        if (!read_u32(data, pos, content_len) || pos + content_len > data.size()) {
            err["error"] = "truncated_archive";
            return err;
        }
        if (rel.empty() || rel.find("..") != std::string::npos || rel.front() == '/') {
            err["error"] = "unsafe_archive_entry";
            return err;
        }
        std::string out = temp_dir + "/" + rel;
        size_t slash = out.rfind('/');
        if (slash != std::string::npos) {
            std::string parent = out.substr(0, slash);
            std::string cur;
            for (size_t k = 0; k <= parent.size(); ++k) {
                if (k == parent.size() || parent[k] == '/') {
                    if (!cur.empty()) ::mkdir(cur.c_str(), 0755);
                }
                if (k < parent.size()) cur.push_back(parent[k]);
            }
        }
        std::ofstream f(out, std::ios::binary | std::ios::trunc);
        f.write(data.data() + pos, static_cast<std::streamsize>(content_len));
        pos += content_len;
    }
    Json ok = Json::make_object();
    ok["restaged_files"] = static_cast<int>(count);
    ok["staging_dir"] = temp_dir;
    return ok;
}

Json Storage::power(const Json &request) const {
    Json err = Json::make_object();
    std::string action = request.get("action").string();
    if (action != "reboot" && action != "suspend" && action != "shutdown") {
        err["error"] = "unsupported_power_action";
        return err;
    }
    if (!request.get("confirm").boolean(false)) {
        err["error"] = "confirmation_required";
        err["message"] = "Power controls require confirm:true and a signed HMAC request.";
        return err;
    }
#if defined(JP_CONSOLE_TARGET) && JP_CONSOLE_TARGET
    if (action == "reboot") (void)scePowerRequestColdReset();
    else if (action == "suspend") (void)scePowerRequestSuspend();
    else (void)scePowerRequestStandby();
    Json ok = Json::make_object();
    ok["action"] = action;
    ok["dispatched"] = true;
    return ok;
#else
    Json ok = Json::make_object();
    ok["action"] = action;
    ok["confirmed"] = true;
    ok["dispatched"] = false;
    ok["guard"] = "console_hardware_only";
    return ok;
#endif
}

Json Storage::plugins_backup() const {
    std::string ini = read_file_or_empty(config_.plugins_ini);
    std::string path = config_.backups_dir + "/plugins.ini." +
                       std::to_string(static_cast<long long>(std::time(nullptr)));
    if (!atomic_write_file(path, ini, 0644)) {
        Json err = Json::make_object();
        err["error"] = "plugins_backup_failed";
        return err;
    }
    Json ok = Json::make_object();
    ok["backup"] = path;
    ok["bytes"] = static_cast<int>(ini.size());
    return ok;
}

Json Storage::plugins_restore(const std::string &backup_path, bool confirm) const {
    Json err = Json::make_object();
    if (!confirm) { err["error"] = "confirmation_required"; return err; }
    if (backup_path.find("..") != std::string::npos) { err["error"] = "invalid_backup_path"; return err; }
    std::string content = read_file_or_empty(backup_path);
    if (content.empty()) { err["error"] = "backup_not_found"; return err; }
    if (!atomic_write_file(config_.plugins_ini, content, 0644)) {
        err["error"] = "plugins_restore_failed";
        return err;
    }
    Json ok = Json::make_object();
    ok["restored"] = config_.plugins_ini;
    return ok;
}

Json Storage::system_info() const {
    Json j = Json::make_object();
    j["uptime_seconds"] = uptime_seconds();
    j["thermals"] = Json::make_object();
    j["thermals"]["cpu_c"] = read_thermal_celsius("/sys/class/thermal/thermal_zone0/temp");
    j["thermals"]["gpu_c"] = read_thermal_celsius("/sys/class/thermal/thermal_zone1/temp");
    return j;
}

} // namespace jailpanion
