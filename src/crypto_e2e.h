#ifndef CDRIVE_CRYPTO_E2E_H
#define CDRIVE_CRYPTO_E2E_H

#include <stddef.h>
#include <stdint.h>

void cdrive_secure_zero(void *ptr, size_t len);

/* RFC 2104 HMAC-SHA256 */
void cdrive_hmac_sha256(const uint8_t *key, size_t key_len,
                        const uint8_t *msg, size_t msg_len,
                        uint8_t out[32]);

/* RFC 6070 PBKDF2-HMAC-SHA256 */
void cdrive_pbkdf2_sha256(const uint8_t *pass, size_t pass_len,
                          const uint8_t *salt, size_t salt_len,
                          uint32_t iterations,
                          uint8_t *dk, size_t dk_len);

/* RFC 8439 ChaCha20-Poly1305 AEAD */
void cdrive_chacha20_poly1305_encrypt(
    const uint8_t key[32],
    const uint8_t nonce[12],
    const uint8_t *aad, size_t aad_len,
    const uint8_t *pt, size_t pt_len,
    uint8_t *ct,
    uint8_t tag[16]);

int cdrive_chacha20_poly1305_decrypt(
    const uint8_t key[32],
    const uint8_t nonce[12],
    const uint8_t *aad, size_t aad_len,
    const uint8_t *ct, size_t ct_len,
    const uint8_t tag[16],
    uint8_t *pt);

/* Chunked authenticated file encryption/decryption (CDRVENC1 envelope) */
int cdrive_encrypt_file(const char *in_path, const char *out_path, const char *passphrase);
int cdrive_decrypt_file(const char *in_path, const char *out_path, const char *passphrase);
int cdrive_prompt_passphrase(char *out, size_t out_size, int confirm);

#endif
