# Comparison with other swap strategies

There is no single best swap design. The right choice depends on whether you
care most about latency, disk space, write endurance, hibernation or
operational simplicity.

| Approach | Strength | Weakness | Good fit |
| --- | --- | --- | --- |
| Fixed swap partition | Simple, available at boot, works for hibernation | Sized by guess; hard to resize; wasted disk | Servers with known workloads; hibernation |
| Fixed swap file | Easy to add or resize offline; no repartitioning | Still a fixed size; manual management | Desktops and VMs with a known memory ceiling |
| zram (compressed RAM) | Very fast; no disk I/O; good for small-memory devices | Consumes RAM; cannot hold more than its compressed capacity | Phones, small VMs, read-mostly workloads |
| zswap (compressed cache) | Reduces disk writes; transparent | Still needs a backing swap area; tuning is global | Systems with SSD/NVMe backing swap |
| Dynamic swap manager | Uses disk only while needed; adapts to actual pressure | Adds a daemon; creating files has a cost | Build servers, developer machines, bursty workloads |

## What dynswap adds

- **Pressure, not utilization.** A machine with 95% of RAM in page cache is not
  necessarily in trouble. PSI measures stalls, which is closer to what users
  feel. dynswap uses PSI first and falls back to `MemAvailable` when PSI is not
  available.
- **Prediction with a brake.** An EWMA trend can start growth before the low
  watermark, but cooldowns, a squared target curve and a disk reserve prevent
  overreaction.
- **Warm spares.** Most dynamic managers allocate a file when pressure is
  already high, which is the worst time to do metadata work. dynswap formats a
  spare while the system is calm.
- **Safe draining.** Removing swap is easy to get wrong. dynswap chooses the
  least-used file and refuses to pull back more pages than the remaining RAM can
  comfortably absorb.
- **Crash-safe state.** The filename encodes the size, and `/proc/swaps` is the
  source of truth, so a restart adopts the pool without a private database.
- **No libsystemd dependency.** Native `sd_notify`, plain C, a small binary.

## What dynswap does not do

- It does not replace zram or zswap. They solve different problems and compose
  well: zram/zswap handle hot compressed pages; dynswap provides disk-backed
  capacity for cold pages.
- It does not manage hibernation. Keep a static resume area.
- It does not tune kernel VM sysctls such as `vm.swappiness`. If you need a
  specific reclaim policy, set it separately and document it.
- It does not run inside containers. Swap is a host-level resource.
- It does not create swap on network or overlay filesystems.

## A practical combination

A common desktop or small-server setup is:

1. a small static swap partition or file for hibernation and early boot;
2. zram for compressed anonymous pages;
3. dynswap for extra disk-backed capacity during rare memory spikes.

dynswap counts the static swap and zram toward its target, so it will only add
the remainder. It never touches the static areas.

On a build server with fast NVMe and no hibernation, a simpler setup is:

1. no static swap;
2. dynswap with `max_swap_ratio = 2.0`, `max_file = 8G`, `spare_pool = 4G`.

That keeps disk usage near zero at idle and gives the build a large buffer when
several compilers and linkers peak at once.