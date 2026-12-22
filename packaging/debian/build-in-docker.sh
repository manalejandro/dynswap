#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Build a .deb with Docker.  The source is copied into a Debian trixie image,
# so the host does not need debhelper or a matching distribution.
#
# Usage:
#   packaging/debian/build-in-docker.sh [platform] [version]
#
# Examples:
#   packaging/debian/build-in-docker.sh
#   packaging/debian/build-in-docker.sh linux/arm64
#   packaging/debian/build-in-docker.sh linux/amd64 0.1.0
#
# Cross-architecture builds need binfmt/QEMU support.  On GitHub Actions the
# release workflow sets this up with docker/setup-qemu-action.

set -eu

root=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
platform=${1:-}
version=${2:-}
dist="$root/dist"

mkdir -p "$dist"

if [ -n "$version" ]; then
    "$root/packaging/debian/set-version.sh" "$version"
fi

if [ -n "$platform" ]; then
    if ! docker buildx version >/dev/null 2>&1; then
        echo "docker buildx is required for --platform builds" >&2
        exit 1
    fi
    docker buildx build --platform "$platform" --load \
        -f "$root/packaging/debian/Dockerfile" \
        -t dynswap-deb:local "$root"
    docker run --rm --platform "$platform" \
        -v "$dist:/out" \
        dynswap-deb:local
else
    docker build \
        -f "$root/packaging/debian/Dockerfile" \
        -t dynswap-deb:local "$root"
    docker run --rm \
        -v "$dist:/out" \
        dynswap-deb:local
fi

echo "Packages written to $dist"