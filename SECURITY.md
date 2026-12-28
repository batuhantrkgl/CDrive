# Security Policy

## Supported Versions

| Version | Supported |
| :--- | :--- |
| `1.2.x` | Yes |
| `1.1.x` | Security fixes only |
| `<= 1.0.x` | No |

## Security Design

- **OAuth2 PKCE (S256) + `state` CSRF validation** on interactive login.
- **Strict callback parsing**: only the `GET` request-line query string is parsed (never HTTP headers/referers).
- **Least-exposure local storage**: `~/.cdrive/client_id.json` and `~/.cdrive/token.json` are created with mode `0600` inside `0700` directories.
- **TLS enforced everywhere**: all API, OAuth, and updater requests require TLS verification (`libcurl` on Linux, native Schannel on Windows, native Secure Transport on macOS).
- **Verified self-updates**: `cdrive update --auto` checks SHA-256 digests against `checksums.txt` using constant-time comparison.
- **No shell execution**: zero `system()` calls anywhere in the codebase (`fork`+`execvp` / native directory APIs).
- **Safe deletion**: `cdrive rm` moves items to trash by default; `--permanent` and `empty-trash` require confirmation or `--yes`.

## Reporting a Vulnerability

Please report security issues privately by emailing **batuhanturkoglu37@gmail.com** rather than opening a public issue. Include:

- Affected version and OS/architecture
- Steps to reproduce or proof of concept
- Potential impact

You can expect an acknowledgment within 48 hours and a fix/advisory as quickly as possible.
