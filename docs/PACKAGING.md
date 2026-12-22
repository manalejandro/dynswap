# Debian packaging and release builds

The Debian source package lives in `debian/`. It builds the `dynswap` binary
package and an automatic `dynswap-dbgsym` package.

## Build locally with Docker

The host does not need Debian packaging tools. The build runs in
`debian:trixie-slim` and writes the `.deb` to `dist/`.

```sh
make deb
# or
packaging/debian/build-in-docker.sh linux/amd64
```

For arm64 on an amd64 host, enable binfmt/QEMU first:

```sh
docker run --privileged --rm tonistiigi/binfmt --install arm64
make deb-arm64
# or
packaging/debian/build-in-docker.sh linux/arm64
```

Both packages can coexist in `dist/`:

```text
dist/dynswap_0.1.0-1_amd64.deb
dist/dynswap_0.1.0-1_arm64.deb
```

The Docker image contains `build-essential`, `debhelper`, `dpkg-dev`,
`fakeroot` and `lintian`. `lintian --fail-on error` runs on each binary
package.

## Build without Docker

On a Debian or Ubuntu system with the build dependencies:

```sh
sudo apt-get install build-essential debhelper dpkg-dev fakeroot
dpkg-buildpackage -us -uc -b
```

The resulting `../dynswap_<version>_<arch>.deb` is identical in layout to the
Docker build.

## Versioning

`debian/changelog` is the source of the Debian package version. The release
workflow maps a tag such as `v0.2.0` to `0.2.0-1` using
`packaging/debian/set-version.sh`. If a tag already contains a Debian revision
(`v0.2.0-1`), it is used verbatim.

Update `debian/changelog` before tagging a release, or let the workflow update
the working tree before building the packages.

## What the package contains

- `/usr/sbin/dynswap`
- `/etc/dynswap/dynswap.conf` (conffile)
- `/usr/lib/systemd/system/dynswap.service`
- `/usr/share/man/man8/dynswap.8`
- `/usr/share/man/man5/dynswap.conf.5`
- bash, zsh and fish completions
- `/usr/share/doc/dynswap/` with the README, policy, architecture, kernel and
  troubleshooting documents
- `/var/lib/dynswap/` and `/var/lib/dynswap/swap/`, both mode `0700`

The service is **enabled but not started** during installation. This is
deliberate: installing a package should not immediately change the host's swap
configuration. Enable it explicitly:

```sh
sudo systemctl enable --now dynswap
```

## Maintainer scripts

- `postinst` creates the root-only state directories and lets
  `dh_installsystemd` enable the unit.
- `postrm` removes only empty state/config directories on purge. Non-empty swap
  pools are preserved; run `dynswap cleanup` first if you want to remove them.
- The swap pool is never deleted by the package manager while active.

## Release workflow

`.github/workflows/release.yml` runs on `v*` tags:

1. Builds and tests the source tree.
2. Updates the Debian version, creates the source tarball and a SHA-256 file.
3. Builds `.deb` packages for `amd64` and `arm64` in Debian trixie using
   Docker. The arm64 job uses `docker/setup-qemu-action`.
4. Publishes the tarball, checksum and both `.deb` files to the GitHub release
   for that tag.

The normal CI workflow (`.github/workflows/ci.yml`) also builds an amd64 `.deb`,
inspects it, installs it in a clean `debian:trixie-slim` container and runs
`dynswap version` as a smoke test.

## Autopkgtest

`debian/tests/control` defines a smoke test:

```text
Test-Command: dynswap version
```

It does not require root and does not touch swap.

## Lintian

The only remaining lintian warning on a fresh package is
`initial-upload-closes-no-bugs`, which is expected for an initial upload.
Directory permission warnings are suppressed in
`debian/dynswap.lintian-overrides` because the swap pool must remain `0700`.