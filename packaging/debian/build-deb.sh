#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Run inside the build container.  The source tree is at /src and the host
# output directory is mounted at /out.

set -eu

cd /src
rm -rf build
dpkg-buildpackage -us -uc -b

mkdir -p /out
for package in ../dynswap_*.deb; do
    [ -f "$package" ] || continue
    cp -v "$package" /out/
    if command -v lintian >/dev/null 2>&1; then
        lintian --fail-on error "$package"
    fi
done

ls -l /out