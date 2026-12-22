# Troubleshooting

Start with:

```sh
sudo dynswap check
dynswap status --verbose
journalctl -u dynswap -b --no-pager
```

`check` covers the common environment problems. The daemon logs every decision
at `info` level and every action with its reason. For more detail:

```sh
sudo dynswap --log-level debug run
```

## “dynswap must run as root”

`swapon(2)` and `swapoff(2)` require `CAP_SYS_ADMIN`. Run the daemon as root.
`status`, `plan` and `files` work as a normal user if they can read the pool
directory; `check` reports root as a failure.

## Swap directory unavailable

The default is `/var/lib/dynswap/swap`. The daemon creates it with mode `0700`
when it starts, but the parent path must be writable by root. If you changed
`swap_dir`, make sure it is an absolute path with no whitespace and that it is
on a local filesystem. `dynswap check` prints the resolved path and the
filesystem type.

## btrfs errors

Typical kernel messages:

```text
BTRFS warning: swapfile must not be copy-on-write
BTRFS warning: swapfile must not be nodatacow
```

dynswap sets `FS_NOCOW_FL` on the directory and on each file before allocating
data. If the directory is on a multi-device or multi-profile btrfs filesystem,
the kernel may still reject the file. The btrfs subvolume containing an active
swap file cannot be snapshotted. Use a dedicated subvolume on a single-device,
single-profile filesystem.

## “swapon failed: Invalid argument” / “has holes”

The file was not allocated contiguously enough for the kernel, or the
filesystem interpreted the preallocation as holes. dynswap retries once with a
zero-filled file when `allocation = auto`. To force the portable path:

```ini
allocation = zero
```

For a manual check:

```sh
filefrag -v /var/lib/dynswap/swap/*.swap
dmesg | tail -20
```

## “No space left on device”

dynswap keeps a reserve (`disk_reserve` plus `disk_reserve_percent`). It will
not fill the filesystem. Reduce `max_file`, `max_swap`, or `spare_pool`, or move
`swap_dir` to a filesystem with more room. The policy reports
`state=degraded` with a disk-space reason.

## PSI is not available

`/proc/pressure` requires `CONFIG_PSI` and a kernel with PSI enabled (4.20+).
dynswap still works using `MemAvailable`, swap fill, swap-out rate and major
faults; it simply has less signal. `dynswap check` shows a warning. Some
containers hide `/proc/pressure`; run dynswap on the host.

## The daemon is not running

```sh
systemctl status dynswap
journalctl -u dynswap -n 100 --no-pager
```

Common causes:

- another instance holds `/run/dynswap/dynswap.lock`;
- the swap directory is on an unsupported filesystem;
- the systemd sandbox blocks a path (check `ReadWritePaths` if you changed
  `swap_dir`);
- the binary was installed somewhere other than the path in the unit.

After changing a unit or config path:

```sh
sudo systemctl daemon-reload
sudo systemctl restart dynswap
```

## “refusing to drain” / swapoff fails

`swapoff` must copy every used page back into RAM. dynswap refuses when a file's
used bytes exceed `max_swapoff_used_ratio * MemAvailable`. This is intentional:
draining under pressure can trigger the OOM killer. Wait for the system to
settle, add RAM, or raise the limit if you understand the risk. A kernel
`swapoff` can also fail with `ENOMEM`; the file stays active and dynswap backs
off.

To inspect usage:

```sh
dynswap status -v
cat /proc/swaps
```

## Hibernation stopped working

Hibernation needs a resume device. dynswap does not manage one. Keep a static
swap partition or file configured in `/sys/power/resume` and exclude it from the
managed pool. `dynswap check` warns when a resume device is configured.

## zram / zswap interaction

zram appears as unmanaged swap and counts toward the target. If a large zram
device is already providing compressed swap, dynswap may add little or no disk
swap; this is expected. zswap is a compressed cache in front of real swap and
does not replace the need for a backing area. dynswap does not tune either one.

## High I/O while growing

Creating a large swap file can be I/O-heavy. The warm pool avoids this after
the first file. On slow or contended storage:

- lower `max_file`;
- keep `spare_pool` at least `max_file`;
- raise `io_caution` or `grow_threshold`;
- use `allocation = fallocate` on ext4/xfs to avoid writing zeroes.

`discard = pages` can add background discard I/O; `none` or `once` is usually a
better default.

## Metrics are missing

Check `metrics = yes` and `metrics_path`. The daemon writes atomically; the
directory must exist and be writable. `dynswap status` works even when metrics
are disabled.

## Cleanup refuses to run

`dynswap cleanup` refuses if the daemon is running or if an active file holds
too many pages. Stop the daemon first:

```sh
sudo systemctl stop dynswap
sudo dynswap cleanup
```

Use `--force` only when you accept that `swapoff` may need to pull a large
amount of data into RAM.

## SELinux or AppArmor

The daemon needs to create and unlink files in `swap_dir`, write to `run_dir`,
and call `swapon`/`swapoff`. A confined service may need a local policy. The
provided systemd unit is a starting point; audit denials with
`ausearch -m avc -ts recent` (SELinux) or `dmesg | grep -i apparmor`.