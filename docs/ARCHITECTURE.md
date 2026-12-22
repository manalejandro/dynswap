# Architecture

dynswap is a single-threaded, event-driven daemon. It samples the kernel, runs
a deterministic policy, applies at most one swap change per cycle, and writes
metrics. There are no worker threads and no external services.

```text
                 ┌────────────────────────────────────────────┐
                 │                 dynswap                    │
                 │                                            │
  /proc/meminfo  │  proc.c ──► monitor.c ──► policy.c         │
  /proc/pressure │      │           │            │            │
  /proc/vmstat   │      │           │            ▼            │
  /proc/swaps    │      │           │      decision (add/     │
                 │      │           │       remove/hold)      │
                 │      ▼           ▼            │            │
                 │  runtime.c   pool.c ◄─────────┘            │
                 │                 │  │                       │
                 │                 │  └──► swapfile.c          │
                 │                 │       fallocate/mkswap/   │
                 │                 │       swapon/swapoff      │
                 │                 ▼                           │
                 │              metrics.c ──► /run/dynswap/    │
                 │              notify.c  ──► NOTIFY_SOCKET    │
                 └────────────────────────────────────────────┘
```

## Modules

| Module | Responsibility |
| --- | --- |
| `main.c` | CLI parsing and command dispatch. |
| `daemon.c` | Locking, signals, sampling loop, reload, apply actions. |
| `config.c` | Strict key/value configuration parser and validation. |
| `proc.c` | Parsers for `/proc/meminfo`, `/proc/pressure/*`, `/proc/vmstat`, `/proc/swaps`. |
| `monitor.c` | Counter deltas and rates between samples. |
| `policy.c` | Pure, deterministic desire/target/action computation. |
| `runtime.c` | Glue that turns a sample plus pool state into policy input. |
| `swapfile.c` | Swap header construction, safe file creation, `swapon`/`swapoff`. |
| `pool.c` | Directory scan, adoption, naming, victim selection, warm pool, trimming. |
| `metrics.c` | Prometheus textfile writer. |
| `notify.c` | Minimal `sd_notify` protocol implementation. |
| `status.c` | `status`, `plan`, `files`, `check`, `cleanup` and `reload`. |
| `util.c` | Units, atomic file writes, permissions, UUIDs, path safety. |

The policy is a pure function of its input plus a small amount of history
(previous sample, cooldown timestamps, failure backoff). This makes it easy to
test without root, swap or a running kernel.

## Control loop

1. **Sample** the kernel. If `/proc/pressure` is missing, PSI values are marked
   unavailable and the policy falls back to `MemAvailable`, swap fill, major
   faults and swap-out rate.
2. **Refresh pool state** from `/proc/swaps`. This adopts files left active by a
   previous daemon instance and notices files removed by an administrator.
3. **Compute rates** from counter deltas (`pswpin`, `pswpout`, `pgmajfault`,
   direct reclaim).
4. **Evaluate the policy** to get a state, desire, target and at most one
   action.
5. **Apply the action**:
   - add: prefer a warm spare of a suitable size; otherwise allocate one;
     activate with the configured priority and discard flags;
   - remove: choose the least-used active file, check the drain safety limit,
     then `swapoff`.
6. **Maintain the pool**: delete excess or expired spares, and preallocate one
   spare only while the system is calm and disk space allows.
7. **Publish** metrics and a systemd status line.
8. **Wait** for the sampling interval or a signal.

Signals are consumed through a `signalfd`, so the loop has a single wait point:

| Signal | Effect |
| --- | --- |
| `SIGTERM`, `SIGINT` | Stop. Active swap files are left in place. |
| `SIGHUP` | Reload thresholds and policy settings. Paths and `dry_run` require a restart. |
| `SIGUSR1` | Log the current state to the journal. |

## State machine

```text
                 desire < shrink_threshold
        ┌──────────────────────────────────────────┐
        │                                          ▼
     ┌──────┐   low pressure    ┌───────┐   add   ┌───────┐
     │ idle │ ────────────────► │ watch │ ──────► │ grow  │
     └──────┘                   └───────┘         └───────┘
        ▲                           │                 │
        │                           │ high pressure   │ target reached
        │                           ▼                 ▼
        │                      ┌─────────┐        ┌──────┐
        │                      │ cooldown│        │ hold │
        │                      └─────────┘        └──────┘
        │                           │
        │        safe to drain      ▼
        │                      ┌─────────┐
        └───────────────────── │ shrink  │
                               └─────────┘

     critical memory pressure ─────────────► emergency (add immediately)
     action failed ────────────────────────► degraded (exponential backoff)
```

The published state is diagnostic. The actual action is always derived from the
current sample and the cooldown/backoff timestamps; dynswap does not rely on a
state variable to decide whether it is allowed to act.

## Managed files

The swap directory is root-only (`0700`). Files are named:

```text
dynswap-<serial>-<size-in-bytes>.swap
```

For example, `dynswap-0007-1073741824.swap` is a 1 GiB file. The name is
self-describing, so a restart does not need a database:

- **Scan:** `pool.c` lists the directory, parses names, rejects symlinks,
  checks ownership and mode, and verifies the encoded size against `stat`.
- **Adopt:** any managed path that appears in `/proc/swaps` is marked active and
  its used bytes are taken from the kernel.
- **Spare:** a managed file not in `/proc/swaps` is inactive and ready to be
  activated.
- **Delete:** only inactive files can be unlinked. The pool never deletes an
  active file.

A file with a malformed name, wrong size, wrong owner or unsafe mode is ignored
and logged. dynswap never scans the whole filesystem for swap files and never
touches unmanaged areas.

## Failure handling

- **Allocation failure:** the partial file is removed; the policy enters
  `degraded` and retries with exponential backoff (15 s up to 15 min).
- **`swapon` rejects a preallocated file (`EINVAL`):** when allocation mode is
  `auto`, dynswap deletes it and retries once with an explicitly zero-filled
  file. This covers filesystems that accept `fallocate` but reject the resulting
  extents for swap.
- **`swapoff` failure:** the file stays active; the daemon does not delete it
  and backs off before trying another removal.
- **Pool directory disappears:** the daemon keeps running and reports a
  degraded pool rather than crashing. Existing active swap is left alone.
- **Configuration reload fails:** the old configuration stays in effect.
- **Metrics write fails:** logged at debug level; the control loop continues.

## Concurrency and locking

There is one process and one thread. A `flock` on
`/run/dynswap/dynswap.lock` prevents a second daemon from managing the same
pool. The pid file is written atomically and is advisory only; the lock is the
source of truth.

`/proc/swaps` is the kernel's source of truth for active areas. dynswap updates
its in-memory pool after every action and re-reads `/proc/swaps` on the next
cycle, so external changes (for example, an administrator running `swapoff`)
are observed.

## Security model

- The daemon runs as root with `CAP_SYS_ADMIN`, because that is what
  `swapon`/`swapoff` require.
- The swap directory is `0700`; files are `0600` and owned by root.
- New files are created with `O_EXCL | O_NOFOLLOW`, and scanned files are
  checked with `fstatat(..., AT_SYMLINK_NOFOLLOW)`.
- The daemon refuses to follow symlinks in the pool and never deletes a path it
  did not parse as a managed name.
- Config paths are validated as absolute, whitespace-free paths without `.` or
  `..` components.
- The systemd unit sets `NoNewPrivileges`, `ProtectSystem=strict`,
  `ProtectHome`, `PrivateTmp`, `PrivateDevices`, `MemoryDenyWriteExecute` and a
  minimal capability set.

See [SECURITY.md](../SECURITY.md) for the reporting process.