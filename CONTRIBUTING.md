# Contributing to CDrive

Thanks for helping improve CDrive!

## Prerequisites

- C99 compiler (`gcc` or `clang`) and `make`
- `libcurl` and `json-c` development headers (`pkg-config`)
- `python3` (for automated tests)

## Building & Testing

```bash
# Strict build (zero warnings allowed)
make clean && make CFLAGS="-Wall -Wextra -Werror -std=c99 -O2"

# Run full test suite (crypto vectors, CLI contract, safety guards)
make test-full
```

## Code Guidelines

- Keep **zero extra runtime dependencies** beyond `libcurl`, `json-c`, `pthread`, and `libm`.
- Stay portable across **Linux, macOS, and Windows (MinGW-w64)**.
- Do not introduce `system()` calls — use native APIs or `execvp` / `_spawnvp`.
- Serialize all `--json` outputs through `json-c` (never raw `printf` interpolation).
- Route errors and warnings to `stderr` so piped stdout/JSON stays clean.
- Respect `g_no_color` (`cdrive_color(...)`) and `g_quiet`.

## Submitting Changes

1. Fork the repository and create a branch from `master`.
2. Make focused changes following the module layout under `src/` (`api.c`, `auth.c`, `cli.c`, `config.c`, `download.c`, `files.c`, `main.c`, `md5.c`, `path.c`, `perms.c`, `sha256.c`, `spinner.c`, `sync.c`, `upload.c`, `version.c`).
3. Verify `make CFLAGS="-Wall -Wextra -Werror -std=c99 -O2"` and `make test-full` pass.
4. Open a pull request describing what changed and why.
