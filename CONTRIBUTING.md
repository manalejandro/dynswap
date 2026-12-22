# Contributing to dynswap

Thanks for taking the time to improve dynswap. The project is small on purpose:
a focused daemon, a pure policy, and tests that run without root or swap.

## Before you start

- Read [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and
  [docs/POLICY.md](docs/POLICY.md).
- For kernel-facing changes, read [docs/KERNEL.md](docs/KERNEL.md).
- Check open issues and pull requests to avoid duplicate work.

## Build and test

```sh
make
make test
make check
```

Sanitizers:

```sh
make clean
make CFLAGS="-O1 -g -fsanitize=address,undefined" \
     LDFLAGS="-fsanitize=address,undefined" test
```

The tests must pass without root. Do not add tests that call `swapon` or
`swapoff` unless they are skipped when not privileged.

## Coding style

- C11, POSIX/Linux, no external runtime dependencies beyond libc and `-lm`.
- Tabs for indentation, 8-column tab stops, braces on the same line.
- Keep functions small and give every module a header.
- Use the existing type and naming conventions (`ds_` prefix, snake_case).
- No kernel-version `#ifdef`s. Use runtime feature detection.
- Every new configuration key needs:
  1. a default in `config.c`;
  2. validation;
  3. a unit test;
  4. documentation in `docs/CONFIGURATION.md` and the sample config;
  5. a man page entry when user-visible.
- Every policy change needs a test with a concrete input and a comment
  explaining the intent.

## Security-sensitive code

Changes to path handling, file creation, `swapon`/`swapoff`, `NOCOW`, or the
systemd unit deserve extra care. Keep the invariants from
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md):

- only touch files in the configured directory with the `dynswap-` prefix;
- never follow symlinks in the pool;
- never delete an active file;
- never drain more pages than `MemAvailable` can absorb;
- keep the swap directory `0700` and files `0600`.

## Commits and pull requests

- Write a concise subject line and explain *why* in the body.
- Separate refactoring from behavior changes.
- Include the test command you ran.
- Update `CHANGELOG.md` for user-visible changes.
- Keep pull requests focused; one topic per PR is easier to review.

## Reporting bugs

Include:

- kernel version (`uname -r`), distribution and filesystem type;
- `dynswap check` output;
- `dynswap status --json` and `dynswap plan --json`;
- relevant `journalctl -u dynswap` lines and `dmesg` output;
- whether zram, zswap, hibernation or a static swap area is in use;
- steps to reproduce, including memory pressure conditions if possible.

Please remove secrets, hostnames and personal paths from logs.

## License

By contributing, you agree that your contribution is licensed under the MIT
license in [LICENSE](LICENSE).