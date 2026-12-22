# SPDX-License-Identifier: MIT
#
# Reproducible Debian package build environment.  The image is intentionally
# based on the current Debian stable/testing toolchain and contains no
# project-specific runtime state.

FROM debian:trixie-slim

ENV DEBIAN_FRONTEND=noninteractive
ENV LC_ALL=C.UTF-8
ENV LANG=C.UTF-8

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential \
        ca-certificates \
        debhelper \
        dpkg-dev \
        fakeroot \
        lintian \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . /src

CMD ["/src/packaging/debian/build-deb.sh"]