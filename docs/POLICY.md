# Policy and tuning

dynswap is a feedback controller with hysteresis. It is intentionally not a
“keep swap at X% of RAM” rule: it reacts to *stalls* and to the *trend* of
available memory, and it releases swap slowly when the system is calm.

All formulas below are implemented in `src/policy.c`. The code is the normative
reference; this page explains the intent and the tuning knobs.

## Inputs

| Input | Source |
| --- | --- |
| `MemTotal`, `MemAvailable` | `/proc/meminfo` |
| `SwapTotal`, `SwapFree` | `/proc/meminfo` |
| `some10`, `some60`, `full10`, `full60` | `/proc/pressure/memory` |
| `io_some10`, `io_full10` | `/proc/pressure/io` |
| `pswpout`, `pswpin`, `pgmajfault`, `pgscan_direct` rates | `/proc/vmstat` deltas |
| Managed active/used bytes, spare bytes, file counts | pool + `/proc/swaps` |
| Disk free/total and reserve | `statvfs(2)` |
| Unmanaged swap | `SwapTotal - managed_active_bytes` |

`unmanaged_swap_bytes` includes static partitions, swap files configured
outside dynswap, zram and any other active area. This is how dynswap coexists
with a pre-existing swap setup.

## Desire

Let:

```text
avail      = MemAvailable / MemTotal
swap_used  = (SwapTotal - SwapFree) / SwapTotal
psi_some   = max(some10, some60 * 0.8)
psi_full   = max(full10, full60 * 0.8)
points     = max(psi_some, psi_full * 4)
norm       = clamp((points - psi_some_high) / (100 - psi_some_high), 0, 1)
pswp_score = clamp(pswpout_MiB_per_s / pswpout_high, 0, 1)
fault_score= clamp(pgmajfault_per_s / 2000, 0, 1)
```

Start with `desire = 0` and add:

| Condition | Contribution |
| --- | --- |
| PSI pressure | `0.60 * norm` |
| `psi_full > psi_full_high` | `+0.15` |
| `avail < low_watermark` | `+0.80 * (low - avail) / low` |
| `swap_used > 0.75` | `+0.15 * (swap_used - 0.75) / 0.25` |
| Swap-out rate | `+0.15 * pswp_score` |
| Major fault rate | `+0.10 * fault_score` |
| Memory trend predicts the low watermark within `lookahead` | `+0.20 * (1 - time_to_low / lookahead)` |
| I/O full pressure above `io_caution` | `-0.10 * (io_full10 - io_caution) / 100` |
| No PSI and `avail < 0.10` | `+0.25` |

Then:

- If `avail <= 0.02` or `psi_full >= psi_full_critical`, the decision is an
  **emergency** and `desire = 1`.
- If swap is completely full (`SwapFree == 0`) while swap exists, add `0.15`.
- Clamp to `[0, 1]`.

### Trend prediction

The monitor keeps a simple exponentially weighted moving average of the change
in `avail` per second:

```text
instant   = (avail_now - avail_previous) / seconds
trend     = alpha * instant + (1 - alpha) * trend
```

When `trend < 0`, dynswap estimates:

```text
time_to_low = (avail - low_watermark) / (-trend)
```

If that is less than `lookahead`, the prediction term raises desire. This is
what lets dynswap start adding a file *before* the system reaches hard reclaim,
without reacting to a single noisy sample: the EWMA must be negative and the
estimate must be inside the window.

## Target

The target is a **managed** swap ceiling, not a per-cycle allocation:

```text
if desire < grow_threshold:
    total_target = min_swap
else:
    total_target = min_swap
                 + (max_swap - min_swap) * desire^2

managed_target = max(0, total_target - unmanaged_swap_bytes)
managed_target = max(managed_target, min_swap)
managed_target = min(managed_target, max_swap)
```

The square makes the controller conservative at the threshold: a desire of
`0.30` asks for 9% of the range, not 30%. The pool still grows in small steps
(see below), so the target is a direction, not an instant jump.

If pressure is high and the current active bytes already exceed the computed
target, the target is raised to the current active size. That prevents a
remove decision while the system is under pressure.

## Actions

At most one action is applied per sample.

### Add

An add is considered when:

- `desire >= grow_threshold`, or the decision is an emergency, or
  `managed_active_bytes < min_swap`;
- `managed_active_bytes` is at least `min_file` below the target;
- active file count is below `max_files`;
- the growth cooldown has elapsed;
- free disk space above the reserve is at least `min_file`.

The requested size is:

```text
need      = target - active
first add = min(need, min_file)
later add = min(need, max(min_file, active * (growth_factor - 1)))
size      = min(size, max_file)
size      = min(size, disk_free - reserve)
size      = align_down(size, 1 MiB)
```

The first file is intentionally small. If pressure persists, the pool doubles
its step: 256 MiB, 512 MiB, 1 GiB, 2 GiB, capped by `max_file`. This avoids
allocating a huge file in response to a short spike.

Emergency adds skip the cooldown and use up to `max_file` immediately.

### Remove

A remove is considered when:

- `desire <= shrink_threshold`;
- active bytes exceed the target (and, when the target is non-zero, by at
  least `min_file`, to avoid undershooting);
- at least `settle_time` has passed since the last add;
- the shrink cooldown has elapsed;
- the selected file's used bytes are at most
  `MemAvailable * max_swapoff_used_ratio`.

The victim is the active managed file with the **lowest used bytes**; ties go
to the larger file, which frees more disk. `swapoff` copies the pages back into
RAM, so the safety limit is essential: dynswap will not drain a file that holds
too much of the remaining memory.

After a successful `swapoff`, the file becomes a warm spare. If the spare pool is
already full, the oldest spare is deleted to make room.

## Warm pool

When `warm_pool = yes`, dynswap preallocates up to `spare_files` files totalling
at most `spare_pool` bytes. A spare is fully formatted (`SWAPSPACE2` header) and
ready to activate. Growth is then a `swapon()` rather than a multi-second
allocation, which matters most during a pressure spike.

Spares are created only when:

- desire is below `grow_threshold`;
- the pool is not already at its spare limits;
- disk free space above the reserve can hold the file.

`spare_ttl` can expire old spares (`0` disables expiry). Spares are also trimmed
when `warm_pool` is disabled or disk space falls below the reserve.

## Defaults

| Key | Default | Meaning |
| --- | --- | --- |
| `grow_threshold` | `0.30` | Desire needed to start growing. |
| `shrink_threshold` | `0.08` | Desire below which draining is allowed. |
| `low_watermark` | `0.15` | Available-memory fraction treated as low. |
| `psi_some_high` | `20.0` | Some-pressure percent where PSI starts to count. |
| `psi_full_high` | `5.0` | Full-pressure percent that adds urgency. |
| `psi_full_critical` | `15.0` | Full-pressure percent for emergency mode. |
| `pswpout_high` | `16.0` | MiB/s considered heavy swap-out. |
| `io_caution` | `25.0` | I/O full pressure above which growth is damped. |
| `grow_cooldown` | `15s` | Minimum gap between adds. |
| `shrink_cooldown` | `60s` | Minimum gap between removes. |
| `settle_time` | `120s` | Quiet period after an add before shrinking. |
| `lookahead` | `45s` | Prediction horizon. |
| `ewma_alpha` | `0.30` | Trend smoothing. |
| `growth_factor` | `2.0` | Step multiplier. |
| `max_swap_ratio` | `1.0` | Automatic ceiling as a multiple of RAM. |
| `max_file` | `4G` | Largest single managed file. |
| `min_file` | `256M` | Smallest single managed file / first step. |

## Tuning recipes

### Laptop with 16 GiB RAM and a slow disk

Keep the write amplification low:

```ini
max_swap_ratio = 0.5
max_file = 1G
spare_pool = 512M
grow_threshold = 0.40
shrink_threshold = 0.05
settle_time = 5m
```

### Build server with 64 GiB RAM and NVMe

React earlier and allow a larger ceiling:

```ini
max_swap_ratio = 2.0
max_file = 8G
min_file = 1G
spare_pool = 4G
spare_files = 2
grow_threshold = 0.25
low_watermark = 0.12
```

### Machine with a large static swap partition

dynswap will count the static swap toward the target. You can lower the ceiling
or make dynswap a pure emergency backstop:

```ini
max_swap_ratio = 0.25
grow_threshold = 0.50
```

### Debugging the policy

```sh
dynswap plan
dynswap status --json
cat /run/dynswap/metrics.prom
```

`plan` shows the current desire, target, action and reason for one instant. To
watch a live system, use `status` in a loop or scrape the metrics file.