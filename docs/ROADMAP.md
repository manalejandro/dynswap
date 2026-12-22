# Roadmap and ideas

dynswap is intentionally small. These are ideas that fit the design without
turning it into a general-purpose memory manager. Nothing here is a promise.

## Near term

- **cgroup v2 pressure source.** Read `memory.pressure` from a configured
  cgroup so dynswap can react to a container's stalls rather than only the
  host's. This is useful for build containers with a hard memory limit.
- **Per-file allocation latency metrics.** Report how long `fallocate`,
  header writing and `swapon` take, so users can see the value of the warm pool.
- **Prometheus histogram for action latency.** Complements the current counters
  and gauges.
- **More filesystem probes.** Detect ZFS, bcachefs and unusual network
  filesystems before `swapon` and give a precise diagnostic.
- **`dynswap tune`.** A guided, non-destructive helper that prints a suggested
  configuration from the last N minutes of samples.

## Medium term

- **Multi-filesystem pool.** Allow more than one swap directory, with per-path
  reserves and priorities. The pool would choose the path with the best free
  space/latency trade-off.
- **Priority handoff.** Give a newly activated file a slightly higher priority
  and lower older files over time, so the kernel naturally drains cold files
  first. This must be done without rewriting active priorities, which the
  kernel does not allow.
- **Hibernation awareness.** Detect the resume device and refuse to drain a
  managed file that could be part of the hibernation path. The current behavior
  is documented and safe only if the user keeps a static resume area.
- **Optional zram coordination.** If a zram device has free capacity, reduce
  disk-backed growth further. This needs careful accounting: zram is RAM, not
  disk, and its effective capacity depends on compressibility.

## Long term / research

- **Virtual swap (`vswap`).** If the kernel's virtual-swap series lands and
  exposes a stable sysctl/ABI, dynswap could account for compressed-only pages
  that consume no disk slot. Until then, dynswap does not depend on it.
- **BPF-assisted stall attribution.** Attribute memory stalls to cgroups or
  processes to decide *whether* adding swap will help. This is a research
  project, not a default behavior: BPF adds privileges and complexity.
- **Reclaim-aware sizing.** Use `pgscan_direct`, refault distance and MGLRU
  generation counters to distinguish “cold cache pressure” from “anonymous
  working set pressure”. The current policy already uses direct reclaim and
  major faults, but a more formal model could reduce unnecessary growth.
- **Adaptive growth factor.** Learn the allocation and activation cost of the
  underlying filesystem and adjust `growth_factor`/`spare_pool` automatically.

## Explicit non-goals

- Managing hibernation resume devices.
- Tuning `vm.swappiness` or other global sysctls behind the administrator's
  back.
- Running inside containers without host privileges.
- Replacing zram, zswap or a static swap partition. dynswap composes with them.
- Parsing kernel-private structures or shipping a kernel module.