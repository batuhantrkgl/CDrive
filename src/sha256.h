#ifndef CDRIVE_SHA256_H
#define CDRIVE_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t data[64];
    uint32_t datalen;
    uint64_t bitlen;
    uint32_t state[8];
} CDriveSHA256Ctx;

void cdrive_sha256_init(CDriveSHA256Ctx *ctx);
void cdrive_sha256_update(CDriveSHA256Ctx *ctx, const uint8_t *data, size_t len);
void cdrive_sha256_final(CDriveSHA256Ctx *ctx, uint8_t hash[32]);
void cdrive_sha256(const uint8_t *data, size_t len, uint8_t hash[32]);
int cdrive_sha256_file(const char *path, char hex_out[65]);

int cdrive_random_bytes(uint8_t *buf, size_t len);
int cdrive_base64url_encode(const uint8_t *data, size_t len, char *out, size_t out_size);
int cdrive_ct_equal(const char *a, const char *b);

#endif
