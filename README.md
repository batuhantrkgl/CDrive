<div align="center">

# CDrive

**A lightweight, high-performance command-line interface for Google Drive written in pure C.**

[![Fedora COPR](https://img.shields.io/badge/Fedora%20COPR-batuhantrkgl%2Fcdrive-blue?logo=fedora)](https://copr.fedorainfracloud.org/coprs/batuhantrkgl/cdrive/)
[![Copr build status](https://copr.fedorainfracloud.org/coprs/batuhantrkgl/cdrive/package/cdrive/status_image/last_build.png)](https://copr.fedorainfracloud.org/coprs/batuhantrkgl/cdrive/)
[![Version](https://img.shields.io/badge/version-1.4.0-brightgreen)](https://github.com/batuhantrkgl/CDrive/releases)
[![GitHub Downloads](https://img.shields.io/github/downloads/batuhantrkgl/CDrive/total?label=downloads&color=brightgreen)](https://github.com/batuhantrkgl/CDrive/releases)
[![License](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Linux%20%7C%20Windows%20%7C%20macOS-lightgrey)](#cross-compilation)
[![Dependencies](https://img.shields.io/badge/dependencies-libcurl%20%7C%20json--c-orange)](#prerequisites)

<p align="center">
  <a href="#features">Features</a> •
  <a href="#installation">Installation</a> •
  <a href="#quick-start">Quick Start</a> •
  <a href="#command-reference">Commands</a> •
  <a href="#configuration">Configuration</a> •
  <a href="#building-from-source">Building</a> •
  <a href="#support">Support</a> •
  <a href="#license">License</a>
</p>

</div>

<p align="center">
  <img src="assets/demo.gif" alt="CDrive terminal demo" width="840" />
</p>

---

## Features

- **Fast & Resource-Efficient**: Written in standard C99 with near-instant startup time and minimal RAM usage.
- **OAuth2 Authentication**:
  - Local callback server with automatic browser launch.
  - Headless terminal mode (`--no-browser`) for remote servers and SSH sessions.
  - Automatic token refreshing and credential fingerprinting.
  - Native support for standard Google Cloud Console `credentials.json` files.
- **Interactive File Browser**: Navigate Google Drive folders directly from your terminal using arrow keys, breadcrumb navigation, and direct downloads.
- **Resumable Downloads**: Automatic HTTP byte-range resumption with transfer speeds, progress bars, and ETA calculations.
- **Multi-File Uploads**: Supports multiple files, wildcards (`*.pdf`), target destination folders, and outputs direct download and web-view links.
- **File Search**: Name search with safe query escaping for spaces and special characters.
- **Access Sharing**: Share files with custom permissions (`reader`, `writer`, `commenter`, etc.) directly from the CLI.
- **Scripting & Automation Ready**: Global `--json` flag formats all command outputs (`list`, `search`, `upload`, `auth`) into structured JSON for scripting and CI/CD pipelines.
- **Self-Updating**: Automated GitHub release checking and compilation options (`cdrive update`).

---

## Why CDrive?

Most Google Drive CLIs ship tens of megabytes of Go or Python runtime. **CDrive** is pure C99 linked only to `libcurl` and `json-c` — with PKCE OAuth2, resumable transfers, Docs export, safe one-way sync, and clean `--json` output.

| Binary (v1.2.0 release) | Size | TLS Backend |
| :--- | :---: | :--- |
| `cdrive-linux-armhf` | **144 KB** | OpenSSL (system `libcurl`) |
| `cdrive-linux-arm64` | **179 KB** | OpenSSL (system `libcurl`) |
| `cdrive-linux-x86_64` | **185 KB** | OpenSSL (system `libcurl`) |
| `cdrive-linux-i386` | **218 KB** | OpenSSL (system `libcurl`) |
| `cdrive-darwin-x86_64` | **765 KB** | Native macOS Secure Transport |
| `cdrive-darwin-arm64` | **839 KB** | Native macOS Secure Transport |
| `cdrive-windows-i386.exe` | **1.9 MB** | Native Windows Schannel |
| `cdrive-windows-x86_64.exe` | **2.0 MB** | Native Windows Schannel |

| Feature | CDrive | rclone | gdrive / Python CLIs |
| :--- | :---: | :---: | :---: |
| Linux binary size | **~185 KB** | ~60 MB | ~15–50 MB (or runtime) |
| Zero extra runtime deps | Yes | Yes | Varies |
| OAuth2 PKCE + `state` CSRF | Yes | Yes | Often missing |
| Resumable uploads & downloads | Yes | Yes | Partial |
| Workspace Docs/Sheets/Slides export | Yes | Yes | Partial |
| Opt-in `path:/...` + raw IDs | Yes | Paths only | IDs only |
| `--json` output + shell completions | Yes | Partial | Varies |

---

## Installation

### One-Line Installer (Linux & macOS)

Downloads the right release binary and verifies its SHA-256 against `checksums.txt`:

```bash
curl -fsSL https://raw.githubusercontent.com/batuhantrkgl/CDrive/master/install.sh | sh
```

### One-Line Installer (Windows PowerShell)

```powershell
irm https://raw.githubusercontent.com/batuhantrkgl/CDrive/master/install.ps1 | iex
```

### Homebrew (macOS & Linux)

```bash
brew install batuhantrkgl/tap/cdrive
```

### Scoop (Windows)

```powershell
scoop bucket add batuhantrkgl https://github.com/batuhantrkgl/scoop-bucket
scoop install cdrive
```

### Arch Linux (AUR Template)

PKGBUILD template: [`packaging/aur/PKGBUILD`](packaging/aur/PKGBUILD)

### Debian / Ubuntu / Mint (`.deb`)

Download the matching `.deb` from [Releases](https://github.com/batuhantrkgl/CDrive/releases) (`amd64`, `arm64`, `armhf`, `i386`):

```bash
sudo apt install ./cdrive_*_amd64.deb
```

### Nix / NixOS

```bash
nix run github:batuhantrkgl/CDrive
```

### Alpine Linux

`APKBUILD` template: [`packaging/alpine/APKBUILD`](packaging/alpine/APKBUILD)

### openSUSE / Alma / Rocky / Fedora (direct `.rpm`)

Pre-built `.rpm` packages are attached to releases as an alternative to COPR:

```bash
sudo dnf install ./cdrive-*.x86_64.rpm
```

### Fedora / RHEL / CentOS (Fedora COPR)

CDrive is packaged and hosted on [Fedora COPR](https://copr.fedorainfracloud.org/coprs/batuhantrkgl/cdrive/):

```bash
# Enable the COPR repository
sudo dnf copr enable batuhantrkgl/cdrive

# Install CDrive
sudo dnf install cdrive
```

---

### Pre-Built Binaries (Linux, macOS, Windows)

Download standalone binaries for your platform from the [GitHub Releases](https://github.com/batuhantrkgl/CDrive/releases) page:

#### Linux & macOS
```bash
# Extract the archive
tar -xzf cdrive-<platform>.tar.gz

# Move to system PATH
sudo mv cdrive /usr/local/bin/
sudo chmod +x /usr/local/bin/cdrive
```

#### Windows
Download `cdrive-windows-x86_64.zip`, extract `cdrive.exe`, and add its folder to your system `PATH`.

---

### Build from Source

```bash
git clone https://github.com/batuhantrkgl/CDrive.git
cd CDrive
make
sudo make install
```

---

## Quick Start

### 1. Authenticate

```bash
# Standard browser-assisted authentication
cdrive auth login

# Headless / SSH remote session authentication
cdrive auth login --no-browser
```

### 2. Basic Operations

```bash
# List files in your Drive root
cdrive list

# Create a new directory
cdrive mkdir "Backups"

# Upload files to a specific folder
cdrive upload report.pdf 1BxiMVs...pU

# Upload multiple files using wildcards
cdrive upload documents/*.pdf

# Search files by name
cdrive search "Finance"

# Download a file by its ID (fetches remote filename automatically)
cdrive pull 1BxiMVs...pU

# Browse and select files interactively
cdrive pull
```

---

## Command Reference

### Authentication (`auth`)

```bash
cdrive auth login              # Authenticate via browser callback (port 8080)
cdrive auth login --no-browser # Headless authorization code copy-paste
cdrive auth status             # Display active token fingerprint and status
cdrive auth logout             # Revoke and erase saved OAuth tokens
```

### File Management

| Command | Syntax | Description |
| :--- | :--- | :--- |
| **`list`** (`ls`) | `cdrive list [folder] [-l] [--sort name\|size\|date] [--reverse] [--limit N] [--shared-with-me] [--trashed] [--drive <id>]` | List, sort, and filter files (supports long format & Shared Drives) |
| **`tree`** | `cdrive tree [folder] [--depth N]` | Display folder hierarchy |
| **`du`** | `cdrive du [folder]` | Calculate recursive folder size and item counts |
| **`info`** (`stat`) | `cdrive info <ref>` | Show full metadata (size, timestamps, MD5, links) |
| **`open`** | `cdrive open <ref>` | Open a file or folder in your default browser |
| **`mkdir`** | `cdrive mkdir <folder_name> [parent]` | Create a new directory |
| **`mv`** | `cdrive mv <ref> [--name <n>] [--to <folder>]` | Rename or move a file/folder |
| **`cp`** | `cdrive cp <ref> [new_name] [--to <folder>]` | Copy a file |
| **`rm`** | `cdrive rm <ref> [--permanent] [--yes]` | Move to trash (or permanently delete with confirmation) |
| **`restore`** | `cdrive restore <ref>` | Restore a trashed item |
| **`empty-trash`** | `cdrive empty-trash [--yes]` | Permanently delete all trashed files |
| **`upload`** | `cdrive upload [-r] [--resumable] [--encrypt] [--to <folder>] <files...\|-> [--name <n>]` | Upload files, globs, directories, or stdin (optional E2E ChaCha20-Poly1305) |
| **`pull`** | `cdrive pull [-r] [--format <ext>] [--decrypt] [ref] [out]` | Download, decrypt, export Workspace docs, recurse, or open interactive TUI |
| **`cat`** | `cdrive cat <ref> [--format <ext>]` | Stream file or exported doc contents to stdout |
| **`sync`** | `cdrive sync push\|pull <src> <dst> [--dry-run] [--delete] [--yes] [--exclude <glob>] [--watch [secs]]` | MD5-verified one-way sync with `.cdriveignore` & watch polling |
| **`drives`** | `cdrive drives` | List all Shared Drives with IDs |
| **`revisions`** | `cdrive revisions list\|pull\|rm <ref> [rev_id]` | Inspect, download, or delete version history |
| **`star` / `unstar`** | `cdrive star <ref>` / `cdrive unstar <ref>` | Toggle starred flag (list with `ls --starred`) |
| **`verify`** | `cdrive verify <local_file> <ref>` | Verify local file MD5 against Drive `md5Checksum` |
| **`shortcut`** | `cdrive shortcut <target_ref> [--name <n>] [--to <folder>]` | Create a Google Drive shortcut |
| **`config`** | `cdrive config [show \| get <k> \| set <k> <v>]` | Manage persistent defaults in `~/.cdrive/config.json` |
| **`search`** | `cdrive search [query] [--type <t>] [--in <folder>] [--trashed] [--shared-with-me] [--drive <id>]` | Filtered search |
| **`share`** | `cdrive share <ref> (--email <e> \| --anyone) [--role <r>]` | Share with a user or create a public link |
| **`permissions`** | `cdrive permissions list <ref> \| revoke <ref> <perm_id>` | List or revoke permissions |
| **`about`** (`quota`) | `cdrive about` | Show account info and storage quota |
| **`completion`** | `cdrive completion <bash\|zsh\|fish>` | Generate shell completion script |

Every `<ref>` accepts either a raw Drive ID or an opt-in path like `path:/Docs/report.pdf`.

### Global Flags & Environment Variables

| Flag / Env | Description |
| :--- | :--- |
| `--json` | Machine-readable JSON output |
| `--no-color` / `NO_COLOR` | Disable ANSI colors |
| `-q`, `--quiet` | Suppress informational messages |
| `--profile <name>` | Store/load credentials under `~/.cdrive/profiles/<name>/` |
| `--port <port>` | Custom OAuth callback port (default: `8080`) |
| `CDRIVE_ACCESS_TOKEN` | Authenticate directly via env var token |
| `CDRIVE_TOKEN_FILE` | Override `token.json` path |

### Recipes

```bash
# Stream a database backup straight to Drive (no local temp file needed on your side)
pg_dump mydb | gzip | cdrive upload - --name "mydb-$(date +%F).sql.gz" --to path:/Backups

# Find the 5 largest files in a folder
cdrive ls path:/Projects -l --sort size --reverse --limit 5

# Export a Google Doc to Markdown or pipe it to stdout
cdrive pull <doc_id> --format md
cdrive cat <doc_id> --format txt | head -n 40

# Use separate work/personal accounts
cdrive --profile work auth login
cdrive --profile work ls

# CI / headless upload using an ephemeral token
CDRIVE_ACCESS_TOKEN="$TOKEN" cdrive upload dist/*.tar.gz --to <folder_id> --json | jq -r '.web_link'

# Enable shell completions
cdrive completion bash | sudo tee /etc/bash_completion.d/cdrive >/dev/null
```

### Scripting & JSON Mode

Pass `--json` anywhere to receive machine-readable JSON:

```bash
# JSON file listing
cdrive list root --json

# JSON search results
cdrive search "invoice" --json

# JSON upload response (status, file ID, download link, web link)
cdrive upload photo.jpg --json
```

### Updates & Maintenance

```bash
cdrive version          # Show current version and check for new releases
cdrive update --check   # Force an update check bypassing the 4-hour cache
cdrive update --auto    # Download and replace binary with the latest release
cdrive update --compile # Show instructions to fetch latest source and compile locally
```

---

## Configuration

### Google Cloud OAuth Setup

1. Open the [Google Cloud Console](https://console.cloud.google.com/).
2. Create or select a project.
3. Enable the **Google Drive API** under **APIs & Services > Library**.
4. Navigate to **APIs & Services > Credentials** and click **Create Credentials > OAuth client ID**.
   - **Application Type**: `Desktop app`
   - **Name**: `CDrive`
5. Download your credentials JSON.
6. Either enter the Client ID and Secret when prompted by `cdrive auth login`, or save the JSON file directly:
   ```bash
   mkdir -p ~/.cdrive
   cp credentials.json ~/.cdrive/client_id.json
   ```

### Configuration Storage

CDrive stores configuration files under `~/.cdrive/`:

| Path | Purpose |
| :--- | :--- |
| `~/.cdrive/client_id.json` | OAuth2 Client ID and Client Secret |
| `~/.cdrive/token.json` | Access & Refresh tokens (managed automatically) |
| `~/.cdrive/update_cache.json` | Release check cache (expires every 4 hours) |

---

## Building & Cross-Compilation

### Prerequisites

| Distro / OS | Command |
| :--- | :--- |
| **Fedora / RHEL** | `sudo dnf install gcc make libcurl-devel json-c-devel` |
| **Ubuntu / Debian** | `sudo apt install build-essential libcurl4-openssl-dev libjson-c-dev` |
| **Arch Linux** | `sudo pacman -S base-devel curl json-c` |
| **macOS** | `brew install curl json-c` |

### Makefile Targets

```bash
make                 # Build native binary into out/dist/cdrive
make clean           # Remove build artifacts
make install         # Install binary (supports PREFIX=/usr DESTDIR=...)
make srpm            # Generate Source RPM for Fedora COPR / packaging
make release         # Package release tarballs for distribution
make test            # Smoke test built executable
```

### Supported Cross-Compilation Targets

CDrive includes cross-compilation rules in the `Makefile`:

- **Linux**: `linux-x86_64`, `linux-i386`, `linux-arm64`, `linux-armv7`
- **Windows**: `windows-x86_64`, `windows-i386` (MinGW-w64)
- **macOS**: `darwin-x86_64`, `darwin-arm64` (OSXCross)

To cross-compile for a specific platform:
```bash
make windows-x86_64
make linux-arm64
```

---

## Support

If CDrive makes your workflow easier and you would like to support ongoing development:

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-batuhantrkgl-yellow?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/batuhantrkgl)

You can sponsor or buy a coffee at [buymeacoffee.com/batuhantrkgl](https://buymeacoffee.com/batuhantrkgl).

---

## License

This project is licensed under the **MIT License**. See the [LICENSE](LICENSE) file for details.

---

<div align="center">
  <sub>Maintained by <a href="https://github.com/batuhantrkgl">Batuhan Türkoğlu</a></sub>
</div>
