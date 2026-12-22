# Security policy

dynswap runs as root and manipulates swap, so security reports are taken
seriously.

## Reporting a vulnerability

Please **do not open a public issue** for a security problem.

Use GitHub's private vulnerability reporting:

<https://github.com/manalejandro/dynswap/security/advisories/new>

Include:

- affected version or commit;
- a description of the impact;
- reproduction steps or a proof of concept;
- any suggested fix or mitigation.

You can expect an initial acknowledgement within a few days. Please allow time
for a fix and coordinated disclosure before publishing details.

## Scope

Examples of in-scope issues:

- path traversal or symlink attacks in the swap pool;
- deleting or modifying files outside the configured swap directory;
- privilege escalation or sandbox escape through the daemon or systemd unit;
- unsafe handling of a hostile configuration file or `/proc` content;
- `swapoff` decisions that can reliably cause an OOM condition;
- symlink or TOCTOU problems in pid, lock or metrics files.

Examples of out-of-scope issues:

- running dynswap inside a container without `CAP_SYS_ADMIN` (it is expected to
  fail);
- hibernation breaking because dynswap is not a resume-device manager;
- disk exhaustion caused by a deliberately huge `max_swap` / `max_file`;
- kernel bugs unrelated to dynswap.

## Hardening notes

- The swap directory is created with mode `0700`; files are `0600` and owned by
  root.
- New files use `O_EXCL | O_NOFOLLOW`; scans use `AT_SYMLINK_NOFOLLOW`.
- The daemon refuses to delete active swap files.
- The systemd unit uses `NoNewPrivileges`, `ProtectSystem=strict`,
  `ProtectHome`, `PrivateTmp`, `PrivateDevices`, `MemoryDenyWriteExecute` and a
  minimal capability set.
- Only `CAP_SYS_ADMIN`, `CAP_DAC_OVERRIDE`, `CAP_CHOWN`, `CAP_FOWNER` and
  `CAP_LINUX_IMMUTABLE` are retained. If you find a way to remove one of them
  without breaking normal operation, please send a patch.

## Supported versions

The latest release receives security fixes. Before 1.0, fixes are issued on the
`main` branch and in a patch release when practical.