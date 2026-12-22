<img src="docs/logo.svg" alt="dynswap logo" width="520">

# dynswap

**Pressure-adaptive swap for Linux.** dynswap grows swap when the kernel is
actually struggling for memory and releases it when the storm passes. It is a
small C daemon with no runtime dependencies beyond libc/libm, designed for
current kernels (6.18 through 7.4) as well as older LTS systems.

[![CI](https://github.com/manalejandro/dynswap/actions/workflows/ci.yml/badge.svg)](https://github.com/manalejandro/dynswap/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![C11](https://img.shields.io/badge/C-C11-informational.svg)](https://en.cppreference.com/w/c/11)

```text
      low pressure                 rising pressure              critical
  ┌─────────────────┐          ┌──────────────────┐        ┌──────────────┐
  │ warm spare pool │  swapon  │  active swap     │  grow  │  emergency   │
  │ 0–1 GiB ready   │ ───────► │  sized to demand │ ─────► │  add now     │
  └─────────────────┘          └──────────────────┘        └──────────────┘
          ▲                             │
          └────────── swapoff ──────────┘
                 after a quiet period
```

## Why

A fixed swap partition is sized for a guess made at install time. Too small and
a short-lived build, browser session or container image can push the machine
into direct reclaim or the OOM killer. Too large and disk space sits idle for
years. dynswap treats swap as a **buffer sized by observed pressure**, not by a
static guess.

It is deliberately conservative:

- It watches **PSI memory pressure**, `MemAvailable`, swap fill, swap-out rate,
  major faults and the trend of available memory.
- It grows in steps, with cooldowns and a target ceiling.
- It never swaps off a file while that file still holds too many pages.
- It keeps a **warm pool** of already formatted files so growth is usually a
  `swapon()` rather than a multi-second allocation.
- It only touches files whose names and directory it owns.

## Features

- **PSI-first policy** with a graceful fallback when `/proc/pressure` is absent.
- **Predictive growth**: an EWMA of the `MemAvailable` trend estimates whether
  the low watermark will be reached within the look-ahead window.
- **Warm spare pool**: preallocated, formatted swap files ready for instant
  activation.
- **Crash-safe adoption**: active files are discovered from `/proc/swaps` after
  a restart; no private database is required. File names encode their size.
- **Filesystem aware**: uses `fallocate()` where it is safe and falls back to
  explicit zero-filling; sets `NOCOW` on btrfs before allocating; rejects
  tmpfs, network, FUSE and overlay filesystems with a clear diagnostic.
- **Safe drain**: chooses the least-used managed file and refuses `swapoff`
  when its used pages exceed a fraction of `MemAvailable`.
- **Prometheus metrics** and native `sd_notify` support, with no libsystemd
  dependency.
- **Dry-run and plan modes** for testing a policy without touching swap.
- **Small and auditable**: ~5k lines of C11, `-Wall -Wextra -Wpedantic`, unit
  tests, sanitizer target and a hardened systemd unit.

## Quick start

Requirements: Linux, a C11 compiler, `make`, and kernel headers. There is no
runtime dependency on `util-linux`; dynswap writes the swap header itself and
calls `swapon(2)`/`swapoff(2)` directly.

```sh
git clone https://github.com/manalejandro/dynswap.git
cd dynswap
make
make test
sudo make install
```

Install the systemd unit and start it:

```sh
sudo systemctl daemon-reload
sudo systemctl enable --now dynswap
dynswap status
```

A sample configuration is installed as
`/etc/dynswap/dynswap.conf.example`. The daemon also works with no configuration
file at all; built-in defaults are used.

To try a policy without making changes:

```sh
dynswap --dry-run plan
sudo dynswap --dry-run run
```

To remove everything dynswap created:

```sh
sudo systemctl stop dynswap
sudo dynswap cleanup
```

## Commands

| Command | Purpose |
| --- | --- |
| `dynswap run` | Run the daemon in the foreground (systemd uses this). |
| `dynswap status` | Show memory, pressure, swap and current policy state. Add `-v` to list files, `-j` for JSON. |
| `dynswap plan` | Evaluate the policy once and show the next action without changing anything. |
| `dynswap files` | List managed files, sizes, active state and modification time. |
| `dynswap check` | Diagnose permissions, PSI, filesystem support, hibernation, zram/zswap and the daemon. |
| `dynswap cleanup` | Swap off and delete all managed files. Refuses if pages are too hot unless `--force` is used. |
| `dynswap reload` | Send `SIGHUP` to a running daemon. |
| `dynswap version` | Print the version. |

Global options: `-c/--config`, `-n/--dry-run`, `-f/--force`, `-j/--json`,
`-v/--verbose`, `-q/--quiet`, `--log-level`.

## How it works

Every sampling interval (5 seconds by default) dynswap reads:

- `/proc/meminfo` — `MemTotal`, `MemAvailable`, swap counters, dirty pages;
- `/proc/pressure/memory` and `/proc/pressure/io` — PSI `some`/`full`;
- `/proc/vmstat` — `pswpin`, `pswpout`, `pgmajfault`, direct reclaim;
- `/proc/swaps` — which files are active, their size, use and priority;
- `statvfs()` on the swap directory — free space and reserve.

Those values produce a **desire** in `[0, 1]`. Desire becomes a **target** for
managed swap, and the target becomes at most one action per cycle:

1. **Add** a warm spare (or allocate one) when desire is above
   `grow_threshold` and the target is not reached.
2. **Remove** the least-used managed file when desire is below
   `shrink_threshold`, the system has been quiet for `settle_time`, and the
   file's pages are safe to pull back into RAM.
3. Otherwise **hold** and wait.

The full policy, including the exact equations, is in
[docs/POLICY.md](docs/POLICY.md). The state machine and data flow are in
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Kernel compatibility

dynswap uses stable userspace interfaces and therefore needs no version-specific
branches:

| Kernel area | dynswap usage |
| --- | --- |
| Swap API | `swapon(2)`, `swapoff(2)`, `/proc/swaps` — unchanged by the swap-table work. |
| Pressure | `/proc/pressure/{memory,io}` since 4.20; optional. |
| Memory | `/proc/meminfo` `MemAvailable`; fallback for older kernels. |
| Swap files | ext4, xfs (preallocated files since 4.18), btrfs (since 5.0, with `NOCOW`), f2fs. |
| New kernels | 6.18 swap table phase I, 7.0 phase II, 7.1 phase III, 7.2 phase IV, current 7.4: all internal to the kernel. |

The swap-table rewrite removes the static swap map and changes how the kernel
tracks swap-cache entries; it does not change the `swapon` ABI or `/proc/swaps`
format. dynswap is therefore compatible with 6.18+ and with older kernels. The
in-progress virtual-swap (`vswap`) series may add a `vm.vswap_enabled` sysctl in
the future; dynswap does not depend on it.

See [docs/KERNEL.md](docs/KERNEL.md) for the research notes, sources and exact
compatibility matrix.

## Safety

- **Run as root.** `swapon(2)` and `swapoff(2)` require `CAP_SYS_ADMIN`.
- **Keep a static swap area if you use hibernation.** Hibernation needs a
  resume device; dynswap deliberately does not manage resume devices.
- **Do not run it inside a container.** Containers share the host kernel and
  cannot normally `swapon`.
- **btrfs constraints:** the swap file must be on a single-device,
  single-profile filesystem, must be `NOCOW`, and its subvolume cannot be
  snapshotted while active. dynswap sets `NOCOW` and reports kernel errors.
- **Disk reserve:** dynswap keeps at least `disk_reserve` (default 1 GiB) or
  `disk_reserve_percent` (default 5%) free.
- **Unmanaged swap is respected.** Static swap and zram count toward the
  pressure target; dynswap only adds the remainder and never touches files it
  does not own.
- **The state directory is root-only** (`0700`) and files are `0600`. dynswap
  refuses symlinks and files not owned by root when running as root.

## Monitoring

When `metrics = yes` (default), dynswap atomically writes a Prometheus textfile
to `/run/dynswap/metrics.prom`. Point `node_exporter`'s textfile collector at
that directory, or read it directly:

```sh
dynswap status --json
cat /run/dynswap/metrics.prom
```

Useful metrics include `dynswap_policy_desire_ratio`,
`dynswap_policy_target_bytes`, `dynswap_managed_active_bytes`,
`dynswap_pressure_memory_full_percent` and
`dynswap_actions_total{action="add",result="ok"}`.

## Building and testing

```sh
make                 # build build/dynswap
make test            # unit tests
make check           # tests + cppcheck, when installed
make clean
```

Sanitizers:

```sh
make clean
make CFLAGS="-O1 -g -fsanitize=address,undefined" \
     LDFLAGS="-fsanitize=address,undefined" test
```

Install paths can be overridden in the usual way:

```sh
make install PREFIX=/usr
make install DESTDIR=/tmp/pkgroot
```

### Debian package

The repository contains a complete `debian/` directory and a reproducible
Docker build that uses the Debian trixie toolchain:

```sh
make deb          # dist/dynswap_<version>_amd64.deb
make deb-arm64    # requires binfmt/QEMU on non-arm64 hosts
```

Or directly:

```sh
packaging/debian/build-in-docker.sh linux/amd64
packaging/debian/build-in-docker.sh linux/arm64 0.1.0
```

Install the resulting package with:

```sh
sudo apt install ./dist/dynswap_*.deb
sudo dynswap check
sudo systemctl enable --now dynswap
```

The package installs the daemon but does not start it automatically. See
`/usr/share/doc/dynswap/README.Debian` after installation.

## Project layout

```text
src/        C11 daemon and CLI
tests/      unit tests and fixtures
docs/       architecture, policy, kernel notes and man pages
debian/     Debian source package and maintainer scripts
packaging/  sample config, systemd unit, SysV init and Docker .deb builds
completions/ bash, zsh and fish completions
```

## Documentation

- [Architecture](docs/ARCHITECTURE.md)
- [Policy and tuning](docs/POLICY.md)
- [Configuration reference](docs/CONFIGURATION.md)
- [Kernel compatibility notes](docs/KERNEL.md)
- [Troubleshooting](docs/TROUBLESHOOTING.md)
- [Comparison with other approaches](docs/COMPARISON.md)
- [Roadmap](docs/ROADMAP.md)
- [Debian packaging and release builds](docs/PACKAGING.md)
- Manual pages: `man dynswap`, `man dynswap.conf`

## Contributing

Bug reports, policy ideas, kernel-compatibility notes and patches are welcome.
Read [CONTRIBUTING.md](CONTRIBUTING.md) and
[CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) first. Security reports should follow
[SECURITY.md](SECURITY.md).

## Credits and license

Maintained by **Manuel Alejandro** <ale@manalejandro.com> (GitHub user
`ale`).

MIT. See [LICENSE](LICENSE).

dynswap is an independent implementation. It is not a fork of, and contains no
code from, any other swap manager.