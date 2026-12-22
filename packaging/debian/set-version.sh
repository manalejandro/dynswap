#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Set the Debian package version from a release tag.  A tag such as v0.2.0 is
# mapped to 0.2.0-1; a tag that already contains a Debian revision is used
# verbatim.

set -eu

version=${1:-}
if [ -z "$version" ]; then
    echo "usage: $0 <version-or-tag>" >&2
    exit 2
fi

version=${version#v}
case "$version" in
    *-*) package_version=$version ;;
    *) package_version="$version-1" ;;
esac

cd "$(dirname "$0")/../.."
sed -i "1s/^dynswap ([^)]*)/dynswap ($package_version)/" debian/changelog
if ! head -n 1 debian/changelog | grep -q "dynswap ($package_version)"; then
    echo "failed to set debian/changelog version to $package_version" >&2
    exit 1
fi
echo "Debian package version: $package_version"