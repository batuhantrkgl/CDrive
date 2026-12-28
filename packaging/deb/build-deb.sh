#!/bin/sh
set -eu

# Usage: packaging/deb/build-deb.sh <version> <deb_arch> <binary_path> <out_dir>
VERSION="${1:?version required}"
DEB_ARCH="${2:?deb_arch required (amd64|i386|arm64|armhf)}"
BIN_PATH="${3:?binary_path required}"
OUT_DIR="${4:?out_dir required}"

CLEAN_VER="$(printf '%s' "$VERSION" | sed 's/^v//')"
PKG_DIR="$(mktemp -d)"
trap 'rm -rf "$PKG_DIR"' EXIT

mkdir -p \
  "${PKG_DIR}/DEBIAN" \
  "${PKG_DIR}/usr/bin" \
  "${PKG_DIR}/usr/share/man/man1" \
  "${PKG_DIR}/usr/share/doc/cdrive"
chmod 0755 "${PKG_DIR}" "${PKG_DIR}/DEBIAN" "${PKG_DIR}/usr" \
  "${PKG_DIR}/usr/bin" "${PKG_DIR}/usr/share" "${PKG_DIR}/usr/share/man" \
  "${PKG_DIR}/usr/share/man/man1" "${PKG_DIR}/usr/share/doc" "${PKG_DIR}/usr/share/doc/cdrive"

install -m 755 "$BIN_PATH" "${PKG_DIR}/usr/bin/cdrive"
if [ -f man/cdrive.1 ]; then
  gzip -9 -c man/cdrive.1 > "${PKG_DIR}/usr/share/man/man1/cdrive.1.gz"
  chmod 644 "${PKG_DIR}/usr/share/man/man1/cdrive.1.gz"
fi
if [ -f LICENSE ]; then
  install -m 644 LICENSE "${PKG_DIR}/usr/share/doc/cdrive/copyright"
fi

INSTALLED_KB="$(du -sk "${PKG_DIR}/usr" | awk '{print $1}')"

cat > "${PKG_DIR}/DEBIAN/control" << EOF
Package: cdrive
Version: ${CLEAN_VER}
Section: utils
Priority: optional
Architecture: ${DEB_ARCH}
Installed-Size: ${INSTALLED_KB}
Depends: libcurl4, libjson-c5 | libjson-c4
Maintainer: Batuhan Turkoglu <batuhanturkoglu37@gmail.com>
Homepage: https://github.com/batuhantrkgl/CDrive
Description: Ultra-lightweight pure C99 CLI for Google Drive
 Fast, minimal command-line client for Google Drive with OAuth2 PKCE,
 resumable downloads and chunked uploads, Google Workspace document
 exports, safe one-way sync, path addressing, and JSON output.
EOF

mkdir -p "$OUT_DIR"
DEB_FILE="${OUT_DIR}/cdrive_${CLEAN_VER}_${DEB_ARCH}.deb"
dpkg-deb --build --root-owner-group "$PKG_DIR" "$DEB_FILE"
echo "Created ${DEB_FILE}"
