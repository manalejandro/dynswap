## Summary

<!-- What changes, and why? -->

## Tests

<!-- Paste the commands you ran. -->

- [ ] `make test`
- [ ] `make check` (when cppcheck is available)
- [ ] sanitizer build, if the change touches memory or parsing
- [ ] manually tested on a real system, if the change touches `swapon`/`swapoff`

## Checklist

- [ ] New config keys have defaults, validation, tests, docs and a man page entry
- [ ] Policy changes include a unit test with a concrete input
- [ ] No kernel-version `#ifdef`s were added
- [ ] Paths are validated and symlinks are not followed
- [ ] `CHANGELOG.md` updated for user-visible changes
- [ ] No unrelated refactoring in this pull request