#include "crypto.hpp"

#include <cstdio>
#include <fcntl.h>
#include <stdexcept>
#include <unistd.h>

namespace jailpanion {
namespace {

const uint32_t K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

inline uint32_t rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

struct Sha256Ctx {
    uint32_t h[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                     0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    uint64_t bits = 0;
    uint8_t buf[64] = {};
    size_t len = 0;

    void block(const uint8_t b[64]) {
        uint32_t w[64];
        for (unsigned i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(b[i * 4]) << 24) |
                   (static_cast<uint32_t>(b[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(b[i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(b[i * 4 + 3]);
        }
        for (unsigned i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b0 = h[1], c = h[2], d = h[3];
        uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
        for (unsigned i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b0) ^ (a & c) ^ (b0 & c);
            uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b0; b0 = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b0; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    void update(const uint8_t *data, size_t n) {
        for (size_t i = 0; i < n; ++i) {
            buf[len++] = data[i];
            if (len == 64) { block(buf); bits += 512; len = 0; }
        }
    }

    std::array<uint8_t, 32> final() {
        size_t pad = len < 56 ? (56 - len) : (120 - len);
        uint8_t zeros[64] = {};
        zeros[0] = 0x80;
        update(zeros, pad);
        bits += static_cast<uint64_t>(len) * 8;
        uint8_t tail[8];
        for (unsigned i = 0; i < 8; ++i) tail[i] = static_cast<uint8_t>(bits >> (56 - i * 8));
        update(tail, 8);
        std::array<uint8_t, 32> out{};
        for (unsigned i = 0; i < 8; ++i) {
            out[i * 4] = static_cast<uint8_t>(h[i] >> 24);
            out[i * 4 + 1] = static_cast<uint8_t>(h[i] >> 16);
            out[i * 4 + 2] = static_cast<uint8_t>(h[i] >> 8);
            out[i * 4 + 3] = static_cast<uint8_t>(h[i]);
        }
        return out;
    }
};

} // namespace

std::array<uint8_t, 32> sha256(const uint8_t *data, size_t len) {
    Sha256Ctx ctx;
    ctx.update(data, len);
    return ctx.final();
}

std::array<uint8_t, 32> hmac_sha256(const std::string &key, const std::string &message) {
    std::string k = key;
    if (k.size() > 64) {
        auto hashed = sha256(reinterpret_cast<const uint8_t *>(k.data()), k.size());
        k.assign(reinterpret_cast<const char *>(hashed.data()), hashed.size());
    }
    k.resize(64, '\0');
    uint8_t ipad[64], opad[64];
    for (unsigned i = 0; i < 64; ++i) {
        ipad[i] = static_cast<uint8_t>(k[i]) ^ 0x36;
        opad[i] = static_cast<uint8_t>(k[i]) ^ 0x5c;
    }
    Sha256Ctx inner;
    inner.update(ipad, 64);
    inner.update(reinterpret_cast<const uint8_t *>(message.data()), message.size());
    auto inner_digest = inner.final();
    Sha256Ctx outer;
    outer.update(opad, 64);
    outer.update(inner_digest.data(), inner_digest.size());
    return outer.final();
}

std::string to_hex(const uint8_t *data, size_t len) {
    static const char *hex = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(hex[data[i] >> 4]);
        out.push_back(hex[data[i] & 0x0f]);
    }
    return out;
}

std::string hmac_sha256_hex(const std::string &key, const std::string &message) {
    auto digest = hmac_sha256(key, message);
    return to_hex(digest.data(), digest.size());
}

bool constant_time_equal(const std::string &a, const std::string &b) {
    if (a.size() != b.size()) return false;
    uint8_t diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<uint8_t>(a[i]) ^ static_cast<uint8_t>(b[i]);
    }
    return diff == 0;
}

std::string random_hex(size_t bytes) {
    std::string out;
    int fd = ::open("/dev/urandom", O_RDONLY);
    if (fd < 0) throw std::runtime_error("cannot open /dev/urandom");
    std::string buf(bytes, '\0');
    size_t got = 0;
    while (got < bytes) {
        ssize_t n = ::read(fd, &buf[got], bytes - got);
        if (n <= 0) { ::close(fd); throw std::runtime_error("cannot read /dev/urandom"); }
        got += static_cast<size_t>(n);
    }
    ::close(fd);
    return to_hex(reinterpret_cast<const uint8_t *>(buf.data()), buf.size());
}

std::string canonical_request(const std::string &method, const std::string &path,
                              const std::string &timestamp, const std::string &body) {
    auto body_hash = sha256(reinterpret_cast<const uint8_t *>(body.data()), body.size());
    return method + "\n" + path + "\n" + timestamp + "\n" + to_hex(body_hash.data(), body_hash.size());
}

} // namespace jailpanion
