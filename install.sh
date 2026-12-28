#!/bin/sh
set -eu

REPO="batuhantrkgl/CDrive"
INSTALL_DIR="${CDRIVE_INSTALL_DIR:-/usr/local/bin}"
VERSION="${CDRIVE_VERSION:-latest}"

OS="$(uname -s | tr '[:upper:]' '[:lower:]')"
ARCH="$(uname -m)"

case "$OS" in
  linux)  PLATFORM="linux" ;;
  darwin) PLATFORM="darwin" ;;
  *)
    echo "error: unsupported OS: $OS" >&2
    exit 1
    ;;
esac

case "$ARCH" in
  x86_64|amd64)   TARGET_ARCH="x86_64" ;;
  i386|i686)      TARGET_ARCH="i386" ;;
  arm64|aarch64)  TARGET_ARCH="arm64" ;;
  armv7l|armhf)   TARGET_ARCH="armhf" ;;
  *)
    echo "error: unsupported architecture: $ARCH" >&2
    exit 1
    ;;
esac

ASSET="cdrive-${PLATFORM}-${TARGET_ARCH}"
if [ "$VERSION" = "latest" ]; then
  BASE_URL="https://github.com/${REPO}/releases/latest/download"
else
  BASE_URL="https://github.com/${REPO}/releases/download/${VERSION}"
fi

TMPDIR_WORK="$(mktemp -d)"
trap 'rm -rf "$TMPDIR_WORK"' EXIT

echo "Downloading ${ASSET} from ${BASE_URL}..."
curl -fsSL "${BASE_URL}/${ASSET}" -o "${TMPDIR_WORK}/${ASSET}"
curl -fsSL "${BASE_URL}/checksums.txt" -o "${TMPDIR_WORK}/checksums.txt"

EXPECTED="$(awk -v f="$ASSET" '$2 == f || $2 == "*"f {print $1}' "${TMPDIR_WORK}/checksums.txt")"
if [ -z "$EXPECTED" ]; then
  echo "error: checksum entry not found for ${ASSET}" >&2
  exit 1
fi

if command -v sha256sum >/dev/null 2>&1; then
  ACTUAL="$(sha256sum "${TMPDIR_WORK}/${ASSET}" | awk '{print $1}')"
elif command -v shasum >/dev/null 2>&1; then
  ACTUAL="$(shasum -a 256 "${TMPDIR_WORK}/${ASSET}" | awk '{print $1}')"
else
  echo "error: neither sha256sum nor shasum found" >&2
  exit 1
fi

if [ "$EXPECTED" != "$ACTUAL" ]; then
  echo "error: SHA-256 mismatch for ${ASSET}!" >&2
  echo "  expected: $EXPECTED" >&2
  echo "  actual:   $ACTUAL" >&2
  exit 1
fi
echo "SHA-256 verified."

chmod 0755 "${TMPDIR_WORK}/${ASSET}"

if [ ! -d "$INSTALL_DIR" ]; then
  if [ -w "$(dirname "$INSTALL_DIR")" ]; then
    mkdir -p "$INSTALL_DIR"
  else
    sudo mkdir -p "$INSTALL_DIR"
  fi
fi

if [ -w "$INSTALL_DIR" ]; then
  mv "${TMPDIR_WORK}/${ASSET}" "${INSTALL_DIR}/cdrive"
else
  echo "Installing to ${INSTALL_DIR}/cdrive (sudo required)..."
  sudo mv "${TMPDIR_WORK}/${ASSET}" "${INSTALL_DIR}/cdrive"
  sudo chmod 0755 "${INSTALL_DIR}/cdrive"
fi

echo "Installed cdrive to ${INSTALL_DIR}/cdrive"
"${INSTALL_DIR}/cdrive" version --no-color || true
