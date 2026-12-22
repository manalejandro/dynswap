# Kernel compatibility notes

Last reviewed: **2026-12-21** against Linux **7.4** (released 2026-12-20) and
the **6.18 LTS** series (6.18.70 at the time of writing).

dynswap is intentionally a **userspace-only** swap manager. It does not load a
module, patch the kernel, or parse kernel-private data structures. This page
records the interfaces it relies on and the recent kernel work that was checked
while designing it.

## Interfaces used

| Interface | Since | Use |
| --- | --- | --- |
| `swapon(2)` / `swapoff(2)` | 2.0 | Activate and deactivate swap areas. |
| `/proc/swaps` | 2.0 | Discover active areas, size, used bytes and priority. |
| `/proc/meminfo` | 2.0 | `MemTotal`, `MemAvailable`, swap counters, dirty/writeback. |
| `MemAvailable` | 3.14 | Primary free-memory signal, with a fallback for older kernels. |
| `/proc/pressure/memory` | 4.20 (CONFIG_PSI) | `some`/`full` stall percentages and cumulative stall time. |
| `/proc/pressure/io` | 4.20 (CONFIG_PSI) | Avoid growing aggressively while the storage path is stalled. |
| `/proc/vmstat` | 2.0 | `pswpin`, `pswpout`, `pgmajfault`, direct reclaim. |
| `fallocate(2)` | 2.6.23 | Metadata-only allocation on ext4/xfs/f2fs. |
| `FS_IOC_SETFLAGS` + `FS_NOCOW_FL` | 2.6.18 / btrfs | Required for btrfs swap files. |
| `statvfs(2)` | POSIX | Free space and reserve checks. |

All of these are stable userspace ABI. The kernel's internal swap structures
have changed repeatedly, but the syscall and procfs surface has not.

## What changed in recent kernels

### Swap table (6.18, 7.0, 7.1, 7.2)

The swap subsystem used to keep a static `swap_map` (one byte per swap slot)
plus an XArray-backed swap cache. Kairui Song's swap-table series replaces this
with a per-cluster table:

- **Linux 6.18 — phase I:** the swap table becomes the swap-cache backend.
  The XArrays and the arrays of `address_space` structures are removed.
  Reported gains are roughly 5–20% in throughput, RPS or build time.
- **Linux 7.0 — phase II:** removes the swap-cache bypass for fast devices
  (`SWP_SYNCHRONOUS_IO`), unifies swap-in paths and simplifies synchronization.
- **Linux 7.1 — phase III:** removes the static `swap_map`; reference counts
  move into the swap table. About 30% of swap metadata memory is saved
  (for example, 256 MiB for a 1 TiB swap area).
- **Linux 7.2 — phase IV:** unifies anonymous and shmem swap allocation and
  charging, further reducing static metadata.
- **Linux 7.4 — current:** carries the phase IV code; no new userspace ABI.

**Impact on dynswap:** none at the ABI level. `swapon`, `swapoff`, the swap
header format and `/proc/swaps` are unchanged. dynswap benefits automatically
from the lower metadata overhead and better scalability. There is no
`#ifdef` on the kernel version and no attempt to inspect `swap_info_struct`.

Sources:

- Linux 6.18 changelog / KernelNewbies 6.18:
  <https://kernelnewbies.org/Linux_6.18>
- LWN, “Modernizing swapping: introducing the swap table”:
  <https://lwn.net/Articles/1056405/>
- LWN, “Modernizing swapping: the end of the swap map”:
  <https://lwn.net/Articles/1057102/>
- Kernel documentation, “Swap Table”:
  <https://docs.kernel.org/mm/swap-table.html>
- KernelNewbies 7.0, 7.1 and 7.2:
  <https://kernelnewbies.org/Linux_7.0>,
  <https://kernelnewbies.org/Linux_7.1>,
  <https://kernelnewbies.org/Linux_7.2>

### Multi-size transparent huge pages (6.10+)

mTHP allows anonymous memory to be backed by order-2 through order-8 folios.
Swap-out and swap-in of large folios were extended in 6.10 and refined in 6.17
and later. This is transparent to dynswap: it changes how the kernel packs
pages into swap slots, not how many bytes a swap file contains.

Large folios can make `pswpout` counters move in larger increments, so dynswap
computes rates in bytes per second rather than “number of pages”.

Source: <https://kernel-internals.org/mm/mthp>

### zram and zswap

- **zram** is a compressed block device used as swap. dynswap sees it as a
  normal swap area in `/proc/swaps` and `MemInfo`, and does not touch it.
  Because unmanaged swap counts toward the target, a machine with a large zram
  device needs less disk-backed swap.
- **zswap** is a compressed cache in front of a real swap device. It needs a
  backing swap area, so dynswap's disk-backed files remain useful. dynswap
  reads the optional `Zswap`/`Zswapped` fields for reporting but does not tune
  zswap.
- In Linux 6.18 the zpool layer was removed and zswap talks to zsmalloc
  directly. The `zswap.zpool` parameter no longer exists. This does not affect
  dynswap.

### Virtual swap (`vswap`) — in progress

A patch series under review (v6 posted in October 2026) introduces a virtual
swap entry so zswap and zero-filled pages can be swapped without reserving a
physical disk slot. It may add a runtime sysctl such as `vm.vswap_enabled`.
As of Linux 7.4 it is **not merged** and dynswap has no dependency on it.

If it lands, the `swapon`/`swapoff` model still applies; dynswap will continue
to manage disk-backed swap for cold pages.

Source: <https://lwn.net/Articles/1072657/>

## Swap file rules that dynswap must respect

These rules come from the kernel's swap-file activation path, not from
dynswap:

1. **No holes.** Sparse files created with `truncate` or `cp` are rejected.
   Preallocated files from `fallocate` are accepted on ext4 and, since Linux
   4.18, on xfs. dynswap uses `fallocate` first and can zero-fill as a fallback.
2. **The file must not be copy-on-write.** btrfs requires `NOCOW`
   (`chattr +C`). dynswap sets `FS_NOCOW_FL` on the directory and on each new
   file before allocating data.
3. **btrfs must be single-device and single-profile** for the swap file's
   extents. dynswap cannot guarantee this; `swapon` reports an error if the
   filesystem layout is unsuitable. The btrfs subvolume containing an active
   swap file cannot be snapshotted.
4. **No encryption** (`fscrypt`) on the swap file. The kernel rejects it.
5. **No NFS, CIFS, FUSE, tmpfs, ramfs or overlayfs.** dynswap rejects these
   early with a diagnostic.
6. **The first page is the swap header.** The header is version 1:
   `bootbits[1024]`, `version`, `last_page`, `nr_badpages`, UUID, label,
   padding and bad-page list; the magic `SWAPSPACE2` is the last 10 bytes of
   the first page. `last_page` is `file_pages - 1`.
7. **At most 32 swap areas** are supported by the kernel, and a single area is
   limited by the 32-bit `last_page` field (about 16 TiB at 4 KiB pages).
   dynswap defaults to at most 8 files and 4 GiB per file.
8. **`swapon` opens the file with `O_EXCL`** and marks the inode `S_SWAPFILE`
   while active. Do not write to an active swap file.

Sources:

- `swapon(8)` and `mkswap(8)` manual pages.
- Btrfs documentation, “Swapfile”:
  <https://btrfs.readthedocs.io/en/latest/Swapfile.html>
- Linux source, `mm/swapfile.c` (7.4):
  <https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git/tree/mm/swapfile.c?h=v7.4>

## Hibernation

Hibernation writes the image to a swap area and needs the same area at resume
time. dynswap **does not manage resume devices** and may swap off an area that
was configured for hibernation. If you hibernate, keep a static swap partition
or swap file configured in `/sys/power/resume` and exclude it from dynswap.
`dynswap check` warns when `/sys/power/resume` is not `0:0`.

## Tested matrix

| Kernel | Result | Notes |
| --- | --- | --- |
| 6.12 LTS | development/test host | PSI, ext4, no swap-table code. |
| 6.18 LTS | intended | Swap table phase I; ABI unchanged. |
| 7.0–7.3 | intended | Swap table phases II–IV; ABI unchanged. |
| 7.4 | reviewed | Current mainline; ABI unchanged. |

“Intended” means the interfaces are the same and no version-specific code is
present. It is not a claim of hardware testing on every release. The CI matrix
builds and runs the unit tests on the distribution kernel provided by the CI
image.

## Design rule

If a future kernel changes `swapon`/`swapoff`, `/proc/swaps`, the swap header or
the pressure files, dynswap must adapt at that boundary. It will not parse
kernel-private structures or depend on a particular swap allocator
implementation.