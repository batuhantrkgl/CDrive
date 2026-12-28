#ifndef CDRIVE_MD5_H
#define CDRIVE_MD5_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[4];
    uint64_t count;
    uint8_t buffer[64];
} CDriveMD5Ctx;

void cdrive_md5_init(CDriveMD5Ctx *ctx);
void cdrive_md5_update(CDriveMD5Ctx *ctx, const uint8_t *data, size_t len);
void cdrive_md5_final(CDriveMD5Ctx *ctx, uint8_t digest[16]);
void cdrive_md5(const uint8_t *data, size_t len, uint8_t digest[16]);
int cdrive_md5_file(const char *path, char hex_out[33]);

#endif
