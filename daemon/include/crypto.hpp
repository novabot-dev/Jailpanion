#ifndef JAILPANION_CRYPTO_HPP
#define JAILPANION_CRYPTO_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace jailpanion {

std::array<uint8_t, 32> sha256(const uint8_t *data, size_t len);
std::array<uint8_t, 32> hmac_sha256(const std::string &key, const std::string &message);
std::string to_hex(const uint8_t *data, size_t len);
std::string hmac_sha256_hex(const std::string &key, const std::string &message);
bool constant_time_equal(const std::string &a, const std::string &b);
std::string random_hex(size_t bytes);

/* Canonical signing string shared with the iOS client. */
std::string canonical_request(const std::string &method, const std::string &path,
                              const std::string &timestamp, const std::string &body);

} // namespace jailpanion

#endif // JAILPANION_CRYPTO_HPP
