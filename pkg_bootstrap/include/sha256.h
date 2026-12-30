#ifndef JAILPANION_SHA256_H
#define JAILPANION_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t buffer[64];
    size_t buflen;
} jp_sha256_ctx;

void jp_sha256_init(jp_sha256_ctx *ctx);
void jp_sha256_update(jp_sha256_ctx *ctx, const uint8_t *data, size_t len);
void jp_sha256_final(jp_sha256_ctx *ctx, uint8_t digest[32]);
/* Lowercase hex, 65 bytes including NUL. */
void jp_sha256_hex(const uint8_t *data, size_t len, char out[65]);

#endif /* JAILPANION_SHA256_H */
