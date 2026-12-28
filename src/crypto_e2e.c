#define _GNU_SOURCE
#include "crypto_e2e.h"
#include "sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
    #include <conio.h>
#else
    #include <termios.h>
    #include <unistd.h>
#endif

#define CDRV_MAGIC "CDRVENC1"
#define CDRV_MAGIC_LEN 8
#define CDRV_PBKDF2_ITERS 100000U
#define CDRV_SALT_LEN 16
#define CDRV_NONCE_LEN 12
#define CDRV_TAG_LEN 16
#define CDRV_CHUNK_SIZE 65536U

void cdrive_secure_zero(void *ptr, size_t len) {
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (len--) *p++ = 0;
}

static uint32_t load32_le(const uint8_t *p) {
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void store32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}

static void store64_le(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)((v >> (i * 8)) & 0xff);
}

static void store32_be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xff);
    p[1] = (uint8_t)((v >> 16) & 0xff);
    p[2] = (uint8_t)((v >> 8) & 0xff);
    p[3] = (uint8_t)(v & 0xff);
}

static uint32_t load32_be(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | ((uint32_t)p[3]);
}

static void store64_be(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[7 - i] = (uint8_t)((v >> (i * 8)) & 0xff);
}

/* ---------- HMAC-SHA256 & PBKDF2-HMAC-SHA256 ---------- */

void cdrive_hmac_sha256(const uint8_t *key, size_t key_len,
                        const uint8_t *msg, size_t msg_len,
                        uint8_t out[32]) {
    uint8_t k_pad[64];
    memset(k_pad, 0, sizeof(k_pad));
    if (key_len > 64) {
        cdrive_sha256(key, key_len, k_pad);
    } else if (key_len > 0) {
        memcpy(k_pad, key, key_len);
    }

    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; i++) {
        ipad[i] = (uint8_t)(k_pad[i] ^ 0x36);
        opad[i] = (uint8_t)(k_pad[i] ^ 0x5c);
    }

    uint8_t inner[32];
    CDriveSHA256Ctx ctx;
    cdrive_sha256_init(&ctx);
    cdrive_sha256_update(&ctx, ipad, 64);
    if (msg_len > 0) cdrive_sha256_update(&ctx, msg, msg_len);
    cdrive_sha256_final(&ctx, inner);

    cdrive_sha256_init(&ctx);
    cdrive_sha256_update(&ctx, opad, 64);
    cdrive_sha256_update(&ctx, inner, 32);
    cdrive_sha256_final(&ctx, out);

    cdrive_secure_zero(k_pad, sizeof(k_pad));
    cdrive_secure_zero(ipad, sizeof(ipad));
    cdrive_secure_zero(opad, sizeof(opad));
    cdrive_secure_zero(inner, sizeof(inner));
}

void cdrive_pbkdf2_sha256(const uint8_t *pass, size_t pass_len,
                          const uint8_t *salt, size_t salt_len,
                          uint32_t iterations,
                          uint8_t *dk, size_t dk_len) {
    uint32_t blocks = (uint32_t)((dk_len + 31) / 32);
    size_t sb_len = salt_len + 4;
    uint8_t *salt_block = malloc(sb_len);
    if (!salt_block) return;
    if (salt_len > 0) memcpy(salt_block, salt, salt_len);

    uint8_t u[32], t[32];
    for (uint32_t b = 1; b <= blocks; b++) {
        store32_be(salt_block + salt_len, b);
        cdrive_hmac_sha256(pass, pass_len, salt_block, sb_len, u);
        memcpy(t, u, 32);
        for (uint32_t it = 1; it < iterations; it++) {
            uint8_t next[32];
            cdrive_hmac_sha256(pass, pass_len, u, 32, next);
            memcpy(u, next, 32);
            for (int j = 0; j < 32; j++) t[j] ^= u[j];
            cdrive_secure_zero(next, sizeof(next));
        }
        size_t off = (size_t)(b - 1) * 32;
        size_t take = (dk_len - off < 32) ? (dk_len - off) : 32;
        memcpy(dk + off, t, take);
    }

    cdrive_secure_zero(u, sizeof(u));
    cdrive_secure_zero(t, sizeof(t));
    cdrive_secure_zero(salt_block, sb_len);
    free(salt_block);
}

/* ---------- ChaCha20 (RFC 8439) ---------- */

#define ROTL32(x, n) (((x) << (n)) | ((x) >> (32 - (n))))

#define QROUND(a, b, c, d) \
    a += b; d ^= a; d = ROTL32(d, 16); \
    c += d; b ^= c; b = ROTL32(b, 12); \
    a += b; d ^= a; d = ROTL32(d, 8);  \
    c += d; b ^= c; b = ROTL32(b, 7);

static void chacha20_block(const uint8_t key[32], uint32_t counter,
                           const uint8_t nonce[12], uint8_t out[64]) {
    uint32_t s[16], x[16];
    s[0]  = 0x61707865;
    s[1]  = 0x3320646e;
    s[2]  = 0x79622d32;
    s[3]  = 0x6b206574;
    for (int i = 0; i < 8; i++) s[4 + i] = load32_le(key + i * 4);
    s[12] = counter;
    s[13] = load32_le(nonce);
    s[14] = load32_le(nonce + 4);
    s[15] = load32_le(nonce + 8);

    memcpy(x, s, sizeof(x));
    for (int i = 0; i < 10; i++) {
        QROUND(x[0], x[4], x[8],  x[12]);
        QROUND(x[1], x[5], x[9],  x[13]);
        QROUND(x[2], x[6], x[10], x[14]);
        QROUND(x[3], x[7], x[11], x[15]);
        QROUND(x[0], x[5], x[10], x[15]);
        QROUND(x[1], x[6], x[11], x[12]);
        QROUND(x[2], x[7], x[8],  x[13]);
        QROUND(x[3], x[4], x[9],  x[14]);
    }
    for (int i = 0; i < 16; i++) store32_le(out + i * 4, x[i] + s[i]);
    cdrive_secure_zero(s, sizeof(s));
    cdrive_secure_zero(x, sizeof(x));
}

static void chacha20_xor(const uint8_t key[32], uint32_t counter,
                         const uint8_t nonce[12],
                         const uint8_t *in, uint8_t *out, size_t len) {
    uint8_t ks[64];
    size_t off = 0;
    while (off < len) {
        chacha20_block(key, counter++, nonce, ks);
        size_t chunk = (len - off < 64) ? (len - off) : 64;
        for (size_t i = 0; i < chunk; i++) out[off + i] = (uint8_t)(in[off + i] ^ ks[i]);
        off += chunk;
    }
    cdrive_secure_zero(ks, sizeof(ks));
}

/* ---------- Poly1305 (RFC 8439, 5x26-bit limbs) ---------- */

typedef struct {
    uint32_t r[5];
    uint32_t h[5];
    uint32_t pad[4];
    uint8_t buf[16];
    size_t leftover;
} Poly1305Ctx;

static void poly1305_init(Poly1305Ctx *st, const uint8_t key[32]) {
    st->r[0] = (load32_le(key + 0)) & 0x3ffffff;
    st->r[1] = (load32_le(key + 3) >> 2) & 0x3ffff03;
    st->r[2] = (load32_le(key + 6) >> 4) & 0x3ffc0ff;
    st->r[3] = (load32_le(key + 9) >> 6) & 0x3f03fff;
    st->r[4] = (load32_le(key + 12) >> 8) & 0x00fffff;

    memset(st->h, 0, sizeof(st->h));
    st->pad[0] = load32_le(key + 16);
    st->pad[1] = load32_le(key + 20);
    st->pad[2] = load32_le(key + 24);
    st->pad[3] = load32_le(key + 28);
    st->leftover = 0;
}

static void poly1305_blocks(Poly1305Ctx *st, const uint8_t *m, size_t bytes, int is_final) {
    const uint32_t hibit = is_final ? 0U : (1U << 24);
    uint32_t r0 = st->r[0], r1 = st->r[1], r2 = st->r[2], r3 = st->r[3], r4 = st->r[4];
    uint32_t s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5;
    uint32_t h0 = st->h[0], h1 = st->h[1], h2 = st->h[2], h3 = st->h[3], h4 = st->h[4];

    while (bytes >= 16) {
        h0 += (load32_le(m + 0)) & 0x3ffffff;
        h1 += (load32_le(m + 3) >> 2) & 0x3ffffff;
        h2 += (load32_le(m + 6) >> 4) & 0x3ffffff;
        h3 += (load32_le(m + 9) >> 6) & 0x3ffffff;
        h4 += (load32_le(m + 12) >> 8) | hibit;

        uint64_t d0 = (uint64_t)h0*r0 + (uint64_t)h1*s4 + (uint64_t)h2*s3 + (uint64_t)h3*s2 + (uint64_t)h4*s1;
        uint64_t d1 = (uint64_t)h0*r1 + (uint64_t)h1*r0 + (uint64_t)h2*s4 + (uint64_t)h3*s3 + (uint64_t)h4*s2;
        uint64_t d2 = (uint64_t)h0*r2 + (uint64_t)h1*r1 + (uint64_t)h2*r0 + (uint64_t)h3*s4 + (uint64_t)h4*s3;
        uint64_t d3 = (uint64_t)h0*r3 + (uint64_t)h1*r2 + (uint64_t)h2*r1 + (uint64_t)h3*r0 + (uint64_t)h4*s4;
        uint64_t d4 = (uint64_t)h0*r4 + (uint64_t)h1*r3 + (uint64_t)h2*r2 + (uint64_t)h3*r1 + (uint64_t)h4*r0;

        uint32_t c;
        c = (uint32_t)(d0 >> 26); h0 = (uint32_t)d0 & 0x3ffffff; d1 += c;
        c = (uint32_t)(d1 >> 26); h1 = (uint32_t)d1 & 0x3ffffff; d2 += c;
        c = (uint32_t)(d2 >> 26); h2 = (uint32_t)d2 & 0x3ffffff; d3 += c;
        c = (uint32_t)(d3 >> 26); h3 = (uint32_t)d3 & 0x3ffffff; d4 += c;
        c = (uint32_t)(d4 >> 26); h4 = (uint32_t)d4 & 0x3ffffff; h0 += c * 5;
        c = h0 >> 26; h0 &= 0x3ffffff; h1 += c;

        m += 16;
        bytes -= 16;
    }

    st->h[0] = h0; st->h[1] = h1; st->h[2] = h2; st->h[3] = h3; st->h[4] = h4;
}

static void poly1305_update(Poly1305Ctx *st, const uint8_t *m, size_t bytes) {
    if (st->leftover > 0) {
        size_t want = 16 - st->leftover;
        if (want > bytes) want = bytes;
        memcpy(st->buf + st->leftover, m, want);
        bytes -= want;
        m += want;
        st->leftover += want;
        if (st->leftover < 16) return;
        poly1305_blocks(st, st->buf, 16, 0);
        st->leftover = 0;
    }
    if (bytes >= 16) {
        size_t want = bytes & ~((size_t)15);
        poly1305_blocks(st, m, want, 0);
        m += want;
        bytes -= want;
    }
    if (bytes > 0) {
        memcpy(st->buf, m, bytes);
        st->leftover = bytes;
    }
}

static void poly1305_finish(Poly1305Ctx *st, uint8_t mac[16]) {
    if (st->leftover > 0) {
        st->buf[st->leftover++] = 1;
        while (st->leftover < 16) st->buf[st->leftover++] = 0;
        poly1305_blocks(st, st->buf, 16, 1);
    }

    uint32_t h0 = st->h[0], h1 = st->h[1], h2 = st->h[2], h3 = st->h[3], h4 = st->h[4];
    uint32_t c;
    c = h1 >> 26; h1 &= 0x3ffffff; h2 += c;
    c = h2 >> 26; h2 &= 0x3ffffff; h3 += c;
    c = h3 >> 26; h3 &= 0x3ffffff; h4 += c;
    c = h4 >> 26; h4 &= 0x3ffffff; h0 += c * 5;
    c = h0 >> 26; h0 &= 0x3ffffff; h1 += c;

    uint32_t g0 = h0 + 5; c = g0 >> 26; g0 &= 0x3ffffff;
    uint32_t g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffff;
    uint32_t g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffff;
    uint32_t g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffff;
    uint32_t g4 = h4 + c - (1U << 26);

    uint32_t mask = (g4 >> 31) - 1;
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask;
    mask = ~mask;
    h0 = (h0 & mask) | g0;
    h1 = (h1 & mask) | g1;
    h2 = (h2 & mask) | g2;
    h3 = (h3 & mask) | g3;
    h4 = (h4 & mask) | g4;

    h0 = (h0 | (h1 << 26)) & 0xffffffff;
    h1 = ((h1 >> 6) | (h2 << 20)) & 0xffffffff;
    h2 = ((h2 >> 12) | (h3 << 14)) & 0xffffffff;
    h3 = ((h3 >> 18) | (h4 << 8)) & 0xffffffff;

    uint64_t f;
    f = (uint64_t)h0 + st->pad[0]; h0 = (uint32_t)f;
    f = (uint64_t)h1 + st->pad[1] + (f >> 32); h1 = (uint32_t)f;
    f = (uint64_t)h2 + st->pad[2] + (f >> 32); h2 = (uint32_t)f;
    f = (uint64_t)h3 + st->pad[3] + (f >> 32); h3 = (uint32_t)f;

    store32_le(mac + 0, h0);
    store32_le(mac + 4, h1);
    store32_le(mac + 8, h2);
    store32_le(mac + 12, h3);

    cdrive_secure_zero(st, sizeof(*st));
}

static void poly1305_aead_tag(const uint8_t poly_key[32],
                              const uint8_t *aad, size_t aad_len,
                              const uint8_t *ct, size_t ct_len,
                              uint8_t tag[16]) {
    Poly1305Ctx p;
    uint8_t zeros[16] = {0};
    uint8_t lens[16];
    poly1305_init(&p, poly_key);

    if (aad_len > 0) {
        poly1305_update(&p, aad, aad_len);
        size_t rem = aad_len % 16;
        if (rem) poly1305_update(&p, zeros, 16 - rem);
    }
    if (ct_len > 0) {
        poly1305_update(&p, ct, ct_len);
        size_t rem = ct_len % 16;
        if (rem) poly1305_update(&p, zeros, 16 - rem);
    }
    store64_le(lens, (uint64_t)aad_len);
    store64_le(lens + 8, (uint64_t)ct_len);
    poly1305_update(&p, lens, 16);
    poly1305_finish(&p, tag);
}

void cdrive_chacha20_poly1305_encrypt(
    const uint8_t key[32],
    const uint8_t nonce[12],
    const uint8_t *aad, size_t aad_len,
    const uint8_t *pt, size_t pt_len,
    uint8_t *ct,
    uint8_t tag[16]) {
    uint8_t block0[64];
    chacha20_block(key, 0, nonce, block0);
    chacha20_xor(key, 1, nonce, pt, ct, pt_len);
    poly1305_aead_tag(block0, aad, aad_len, ct, pt_len, tag);
    cdrive_secure_zero(block0, sizeof(block0));
}

int cdrive_chacha20_poly1305_decrypt(
    const uint8_t key[32],
    const uint8_t nonce[12],
    const uint8_t *aad, size_t aad_len,
    const uint8_t *ct, size_t ct_len,
    const uint8_t tag[16],
    uint8_t *pt) {
    uint8_t block0[64];
    uint8_t expected[16];
    chacha20_block(key, 0, nonce, block0);
    poly1305_aead_tag(block0, aad, aad_len, ct, ct_len, expected);

    unsigned char diff = 0;
    for (int i = 0; i < 16; i++) diff |= (unsigned char)(expected[i] ^ tag[i]);
    cdrive_secure_zero(expected, sizeof(expected));
    if (diff != 0) {
        cdrive_secure_zero(block0, sizeof(block0));
        return -1;
    }

    chacha20_xor(key, 1, nonce, ct, pt, ct_len);
    cdrive_secure_zero(block0, sizeof(block0));
    return 0;
}

/* ---------- Chunked File Envelope (CDRVENC1) ---------- */

static void derive_chunk_nonce(const uint8_t base[12], uint64_t idx, uint8_t out[12]) {
    memcpy(out, base, 12);
    for (int i = 0; i < 8; i++) {
        out[4 + i] ^= (uint8_t)((idx >> (i * 8)) & 0xff);
    }
}

int cdrive_encrypt_file(const char *in_path, const char *out_path, const char *passphrase) {
    if (!in_path || !out_path || !passphrase || !passphrase[0]) return -1;

    FILE *fin = fopen(in_path, "rb");
    if (!fin) return -1;
    FILE *fout = fopen(out_path, "wb");
    if (!fout) {
        fclose(fin);
        return -1;
    }

    uint8_t header[CDRV_MAGIC_LEN + 4 + CDRV_SALT_LEN + CDRV_NONCE_LEN];
    memcpy(header, CDRV_MAGIC, CDRV_MAGIC_LEN);
    store32_be(header + CDRV_MAGIC_LEN, CDRV_PBKDF2_ITERS);
    uint8_t *salt = header + CDRV_MAGIC_LEN + 4;
    uint8_t *base_nonce = salt + CDRV_SALT_LEN;

    if (cdrive_random_bytes(salt, CDRV_SALT_LEN) != 0 ||
        cdrive_random_bytes(base_nonce, CDRV_NONCE_LEN) != 0) {
        fclose(fin);
        fclose(fout);
        remove(out_path);
        return -1;
    }

    uint8_t key[32];
    cdrive_pbkdf2_sha256((const uint8_t *)passphrase, strlen(passphrase),
                         salt, CDRV_SALT_LEN, CDRV_PBKDF2_ITERS, key, sizeof(key));

    if (fwrite(header, 1, sizeof(header), fout) != sizeof(header)) {
        cdrive_secure_zero(key, sizeof(key));
        fclose(fin);
        fclose(fout);
        remove(out_path);
        return -1;
    }

    uint8_t *pt = malloc(CDRV_CHUNK_SIZE);
    uint8_t *ct = malloc(CDRV_CHUNK_SIZE);
    if (!pt || !ct) {
        free(pt); free(ct);
        cdrive_secure_zero(key, sizeof(key));
        fclose(fin); fclose(fout);
        remove(out_path);
        return -1;
    }

    uint8_t aad[sizeof(header) + 8 + 1];
    memcpy(aad, header, sizeof(header));
    uint64_t chunk_idx = 0;
    int ok = 1;

    while (1) {
        size_t n = fread(pt, 1, CDRV_CHUNK_SIZE, fin);
        if (ferror(fin)) { ok = 0; break; }

        int next_ch = fgetc(fin);
        uint8_t is_final = (next_ch == EOF) ? 1 : 0;
        if (next_ch != EOF) ungetc(next_ch, fin);

        uint8_t nonce[12];
        derive_chunk_nonce(base_nonce, chunk_idx, nonce);
        store64_be(aad + sizeof(header), chunk_idx);
        aad[sizeof(header) + 8] = is_final;

        uint8_t tag[CDRV_TAG_LEN];
        cdrive_chacha20_poly1305_encrypt(key, nonce, aad, sizeof(aad), pt, n, ct, tag);

        uint8_t len_be[4];
        store32_be(len_be, (uint32_t)n);
        if (fwrite(len_be, 1, 4, fout) != 4 ||
            (n > 0 && fwrite(ct, 1, n, fout) != n) ||
            fwrite(tag, 1, CDRV_TAG_LEN, fout) != CDRV_TAG_LEN) {
            ok = 0;
            break;
        }
        chunk_idx++;
        if (is_final) break;
    }

    cdrive_secure_zero(key, sizeof(key));
    cdrive_secure_zero(pt, CDRV_CHUNK_SIZE);
    free(pt);
    free(ct);
    fclose(fin);
    if (fclose(fout) != 0) ok = 0;
    if (!ok) remove(out_path);
    return ok ? 0 : -1;
}

int cdrive_decrypt_file(const char *in_path, const char *out_path, const char *passphrase) {
    if (!in_path || !out_path || !passphrase || !passphrase[0]) return -1;

    FILE *fin = fopen(in_path, "rb");
    if (!fin) return -1;

    uint8_t header[CDRV_MAGIC_LEN + 4 + CDRV_SALT_LEN + CDRV_NONCE_LEN];
    if (fread(header, 1, sizeof(header), fin) != sizeof(header) ||
        memcmp(header, CDRV_MAGIC, CDRV_MAGIC_LEN) != 0) {
        fclose(fin);
        return -1;
    }

    uint32_t iters = load32_be(header + CDRV_MAGIC_LEN);
    if (iters < 1000 || iters > 5000000U) {
        fclose(fin);
        return -1;
    }
    const uint8_t *salt = header + CDRV_MAGIC_LEN + 4;
    const uint8_t *base_nonce = salt + CDRV_SALT_LEN;

    FILE *fout = fopen(out_path, "wb");
    if (!fout) {
        fclose(fin);
        return -1;
    }

    uint8_t key[32];
    cdrive_pbkdf2_sha256((const uint8_t *)passphrase, strlen(passphrase),
                         salt, CDRV_SALT_LEN, iters, key, sizeof(key));

    uint8_t *ct = malloc(CDRV_CHUNK_SIZE);
    uint8_t *pt = malloc(CDRV_CHUNK_SIZE);
    if (!ct || !pt) {
        free(ct); free(pt);
        cdrive_secure_zero(key, sizeof(key));
        fclose(fin); fclose(fout);
        remove(out_path);
        return -1;
    }

    uint8_t aad[sizeof(header) + 8 + 1];
    memcpy(aad, header, sizeof(header));
    uint64_t chunk_idx = 0;
    int ok = 1;

    while (1) {
        uint8_t len_be[4];
        size_t lr = fread(len_be, 1, 4, fin);
        if (lr != 4) { ok = 0; break; }
        uint32_t clen = load32_be(len_be);
        if (clen > CDRV_CHUNK_SIZE) { ok = 0; break; }
        if (clen > 0 && fread(ct, 1, clen, fin) != clen) { ok = 0; break; }
        uint8_t tag[CDRV_TAG_LEN];
        if (fread(tag, 1, CDRV_TAG_LEN, fin) != CDRV_TAG_LEN) { ok = 0; break; }

        int next_ch = fgetc(fin);
        uint8_t is_final = (next_ch == EOF) ? 1 : 0;
        if (next_ch != EOF) ungetc(next_ch, fin);

        uint8_t nonce[12];
        derive_chunk_nonce(base_nonce, chunk_idx, nonce);
        store64_be(aad + sizeof(header), chunk_idx);
        aad[sizeof(header) + 8] = is_final;

        if (cdrive_chacha20_poly1305_decrypt(key, nonce, aad, sizeof(aad), ct, clen, tag, pt) != 0) {
            ok = 0;
            break;
        }
        if (clen > 0 && fwrite(pt, 1, clen, fout) != clen) {
            ok = 0;
            break;
        }
        chunk_idx++;
        if (is_final) break;
    }

    cdrive_secure_zero(key, sizeof(key));
    cdrive_secure_zero(pt, CDRV_CHUNK_SIZE);
    free(ct);
    free(pt);
    fclose(fin);
    if (fclose(fout) != 0) ok = 0;
    if (!ok) remove(out_path);
    return ok ? 0 : -1;
}

static int read_hidden_line(const char *prompt, char *out, size_t out_size) {
    fprintf(stderr, "%s", prompt);
    fflush(stderr);
#ifdef _WIN32
    size_t i = 0;
    int c;
    while ((c = _getch()) != '\r' && c != '\n' && c != EOF) {
        if (c == '\b' && i > 0) i--;
        else if (i < out_size - 1 && c >= 32) out[i++] = (char)c;
    }
    out[i] = '\0';
    fprintf(stderr, "\n");
    return i > 0 ? 0 : -1;
#else
    struct termios old_t, new_t;
    int is_tty = isatty(STDIN_FILENO);
    if (is_tty) {
        tcgetattr(STDIN_FILENO, &old_t);
        new_t = old_t;
        new_t.c_lflag &= ~(unsigned int)ECHO;
        tcsetattr(STDIN_FILENO, TCSANOW, &new_t);
    }
    int ok = (fgets(out, (int)out_size, stdin) != NULL);
    if (is_tty) {
        tcsetattr(STDIN_FILENO, TCSANOW, &old_t);
        fprintf(stderr, "\n");
    }
    if (!ok) return -1;
    out[strcspn(out, "\r\n")] = '\0';
    return out[0] ? 0 : -1;
#endif
}

int cdrive_prompt_passphrase(char *out, size_t out_size, int confirm) {
    const char *env_pw = getenv("CDRIVE_PASSPHRASE");
    if (env_pw && env_pw[0]) {
        snprintf(out, out_size, "%s", env_pw);
        return 0;
    }
    if (read_hidden_line("Encryption passphrase: ", out, out_size) != 0) return -1;
    if (confirm) {
        char check[256];
        if (read_hidden_line("Confirm passphrase: ", check, sizeof(check)) != 0 ||
            strcmp(out, check) != 0) {
            cdrive_secure_zero(check, sizeof(check));
            cdrive_secure_zero(out, out_size);
            return -1;
        }
        cdrive_secure_zero(check, sizeof(check));
    }
    return 0;
}
