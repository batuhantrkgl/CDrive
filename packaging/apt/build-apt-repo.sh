#!/bin/sh
set -eu

# Build a static APT repository directory from .deb files (suitable for GitHub Pages).
# Usage: packaging/apt/build-apt-repo.sh <deb_dir> <out_repo_dir>
DEB_DIR="${1:?deb_dir required}"
OUT_DIR="${2:?out_repo_dir required}"

mkdir -p "${OUT_DIR}/pool/main/c/cdrive" "${OUT_DIR}/dists/stable/main/binary-amd64" \
  "${OUT_DIR}/dists/stable/main/binary-arm64" "${OUT_DIR}/dists/stable/main/binary-armhf" \
  "${OUT_DIR}/dists/stable/main/binary-i386"

cp "${DEB_DIR}"/*.deb "${OUT_DIR}/pool/main/c/cdrive/"

for arch in amd64 arm64 armhf i386; do
  (
    cd "${OUT_DIR}"
    dpkg-scanpackages --arch "$arch" pool/ > "dists/stable/main/binary-${arch}/Packages"
    gzip -9 -k -f "dists/stable/main/binary-${arch}/Packages"
  )
done

cat > "${OUT_DIR}/dists/stable/Release" << EOF
Origin: CDrive
Label: CDrive
Suite: stable
Codename: stable
Architectures: amd64 arm64 armhf i386
Components: main
Description: APT repository for CDrive
Date: $(date -Ru)
EOF

echo "APT repo generated at ${OUT_DIR}"
