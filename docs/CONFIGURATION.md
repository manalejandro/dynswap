# Configuration reference

dynswap reads a simple `key = value` file. The default is
`/etc/dynswap/dynswap.conf`; pass `--config PATH` to use another file. A missing
file is not an error: built-in defaults are used. Unknown keys and invalid
values are rejected with the file name and line number.

- **Sizes:** `B`, `K`/`KB`/`KiB`, `M`/`MB`/`MiB`, `G`/`GB`/`GiB`,
  `T`/`TB`/`TiB`. All are binary (1024-based). Decimals are accepted
  (`1.5G`).
- **Durations:** `ms`, `s`, `m`, `h`, `d`. A bare number means seconds.
- **Booleans:** `yes`/`no`, `true`/`false`, `on`/`off`, `1`/`0`.
- **Comments:** `#` at the start of a line, or after whitespace.
- **Indentation and blank lines** are ignored.

## Paths

| Key | Default | Description |
| --- | --- | --- |
| `swap_dir` | `/var/lib/dynswap/swap` | Root-only directory for managed swap files. Must be on a local filesystem that supports swap files. |
| `run_dir` | `/run/dynswap` | Runtime directory for the pid file, lock, metrics and future control files. |
| `metrics_path` | `/run/dynswap/metrics.prom` | Prometheus textfile output. Must be absolute. |

`swap_dir` and `run_dir` cannot be changed by `SIGHUP`; restart the daemon after
changing them. `metrics_path` can be changed at runtime.

## Sampling and logging

| Key | Default | Range | Description |
| --- | --- | --- | --- |
| `interval` | `5s` | 1s–1h | Sampling and control period. |
| `log_level` | `info` | `error`, `warn`, `info`, `debug`, `trace` | Log verbosity. `-v` and `-q` override it. |

## Sizing

| Key | Default | Description |
| --- | --- | --- |
| `min_swap` | `0` | Baseline managed swap kept active even when idle. |
| `max_swap` | `auto` | Absolute managed-swap ceiling. `auto` uses `max_swap_ratio * MemTotal`. |
| `max_swap_ratio` | `1.0` | Ceiling multiplier when `max_swap = auto`. |
| `min_file` | `256M` | Smallest managed file and first growth step. Minimum 4 MiB. |
| `max_file` | `4G` | Largest single file. |
| `max_files` | `8` | Maximum active managed files (1–32). The kernel supports at most 32 swap areas. |
| `priority` | `100` | Swap priority (0–32767; higher is preferred). |
| `discard` | `none` | `none`, `once` or `pages`. `pages` can add I/O and SSD wear; test before enabling. |
| `allocation` | `auto` | `auto`, `fallocate` or `zero`. See below. |

### Allocation modes

- `auto` — try `fallocate(2)` first. If the filesystem accepts it but
  `swapon(2)` rejects the extents, dynswap retries once with a zero-filled file.
  If `fallocate` is unsupported, it falls back to zero-filling.
- `fallocate` — require `fallocate`; fail if it is unsupported or rejected.
- `zero` — write zeroes explicitly. Portable and guaranteed to create data
  extents, but slow for large files.

On btrfs, dynswap sets `NOCOW` on the swap directory and on each new file
before allocating data, regardless of the allocation mode.

## Policy

| Key | Default | Description |
| --- | --- | --- |
| `grow_threshold` | `0.30` | Desire needed to grow. |
| `shrink_threshold` | `0.08` | Desire below which draining is allowed. Must be ≤ `grow_threshold`. |
| `low_watermark` | `0.15` | Available-memory fraction treated as low. |
| `psi_some_high` | `20.0` | Some-pressure percentage where PSI starts to count (0–99). |
| `psi_full_high` | `5.0` | Full-pressure percentage that adds urgency. |
| `psi_full_critical` | `15.0` | Full-pressure percentage for emergency mode. Must be ≥ `psi_full_high`. |
| `pswpout_high` | `16.0` | Swap-out rate in MiB/s considered heavy. |
| `io_caution` | `25.0` | I/O full-pressure percentage above which growth is damped. |
| `grow_cooldown` | `15s` | Minimum gap between adds. |
| `shrink_cooldown` | `60s` | Minimum gap between removes. |
| `settle_time` | `120s` | Quiet period after an add before shrinking. |
| `lookahead` | `45s` | Trend prediction horizon. |
| `ewma_alpha` | `0.30` | Trend smoothing (0.01–1.0). Higher reacts faster and is noisier. |
| `growth_factor` | `2.0` | Growth step multiplier (1.0–16.0). |

See [POLICY.md](POLICY.md) for the equations and tuning recipes.

## Disk reserve

| Key | Default | Description |
| --- | --- | --- |
| `disk_reserve` | `1G` | Absolute free-space floor on the swap filesystem. |
| `disk_reserve_percent` | `5.0` | Percentage of the filesystem to keep free (0–50). |

The effective reserve is the larger of the two. dynswap will not create a file
that would push free space below the reserve.

## Warm pool

| Key | Default | Description |
| --- | --- | --- |
| `warm_pool` | `yes` | Preallocate and format spare files while calm. |
| `spare_pool` | `1G` | Total bytes of warm spares. |
| `spare_files` | `1` | Maximum number of warm spares (≤ `max_files`). |
| `spare_ttl` | `0` | Expire spares older than this. `0` means never. |

Warm spares are deleted when `warm_pool` is disabled, when the count or byte
limit is exceeded, or when free space falls below the reserve.

## Safety and reporting

| Key | Default | Description |
| --- | --- | --- |
| `max_swapoff_used_ratio` | `0.50` | Refuse to drain a file whose used pages exceed this fraction of `MemAvailable`. |
| `metrics` | `yes` | Write the Prometheus textfile. |
| `notify` | `yes` | Send `READY`, `STATUS` and `STOPPING` to `NOTIFY_SOCKET`. |
| `dry_run` | `no` | Never create, activate, deactivate or delete swap. `plan` is also dry-run. |

`--dry-run` on the command line forces `dry_run = yes`. It cannot be turned off
by a config reload; restart without `--dry-run`.

## Complete example

```ini
swap_dir = /var/lib/dynswap/swap
run_dir = /run/dynswap
interval = 5s
log_level = info

min_swap = 0
max_swap = auto
max_swap_ratio = 1.0
min_file = 256M
max_file = 4G
max_files = 8
priority = 100
discard = none
allocation = auto

grow_threshold = 0.30
shrink_threshold = 0.08
low_watermark = 0.15
psi_some_high = 20.0
psi_full_high = 5.0
psi_full_critical = 15.0
pswpout_high = 16.0
io_caution = 25.0

grow_cooldown = 15s
shrink_cooldown = 60s
settle_time = 120s
lookahead = 45s
ewma_alpha = 0.30
growth_factor = 2.0

disk_reserve = 1G
disk_reserve_percent = 5.0

warm_pool = yes
spare_pool = 1G
spare_files = 1
spare_ttl = 0

max_swapoff_used_ratio = 0.50
metrics = yes
notify = yes
dry_run = no
```

## Validation

Run:

```sh
dynswap --config /etc/dynswap/dynswap.conf check
```

`check` validates the file, the swap directory, the filesystem type, PSI
availability, permissions, hibernation configuration and zram/zswap presence.