# Changelog

All notable changes to dynswap are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/).

## [0.1.0] - 2026-12-21

### Added

- Pressure-adaptive swap controller using PSI, `MemAvailable`, swap fill,
  swap-out rate, major faults and an EWMA trend estimate.
- Warm pool of preallocated, formatted swap files.
- Filesystem-aware allocation with `fallocate`, zero-fill fallback and btrfs
  `NOCOW` handling.
- Crash-safe pool adoption from `/proc/swaps`; self-describing file names.
- Safe drain policy with per-file usage limits and cooldowns.
- `run`, `status`, `plan`, `files`, `check`, `cleanup`, `reload` and `version`
  commands, including JSON output.
- Prometheus textfile metrics and native `sd_notify` support.
- Hardened systemd unit, SysV init script, sample configuration and man pages.
- Unit tests for configuration, procfs parsing, swap-header construction,
  pool scanning, policy decisions, rate calculation and metrics.
- GitHub Actions CI with GCC, Clang, ASan/UBSan and CodeQL.
- Debian packaging (`debian/`) with a conffile, systemd integration,
  autopkgtest smoke test, lintian overrides and isolated state directories.
- Reproducible Debian package builds in a trixie Docker image, for amd64 and
  arm64, plus `make deb` / `make deb-arm64`.
- Release workflow publishes the source tarball and both `.deb` architectures
  to the matching GitHub tag.

[0.1.0]: https://github.com/manalejandro/dynswap/releases/tag/v0.1.0