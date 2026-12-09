# AGENTS.md

Org-wide rules: https://github.com/omnipha/.github/blob/main/AGENTS.md. English only, facts and commands, one fix per PR, `git commit -s`, never force-push shared branches.

## What this is
deck: Omnipha fork of phosh v0.59.0 (mobile Wayland shell). Binaries: `deck`, `deck-session` (renamed from `phosh`, `phosh-session`). Build system: meson.

## Build and test
```sh
sudo apt -y install build-essential
sudo apt -y build-dep .
meson setup _build
meson compile -C _build
xvfb-run meson test --no-suite screenshots -C _build
```

## Conventions
- Record every deviation from upstream in `DOWNSTREAM.md`.
- Keep copyright notices and license headers of existing files.
- New files: SPDX header, same license as the project (GPL-3.0-or-later).
- Binaries, meson project, library (`libdeck-0.45`), session/systemd units, and Debian packages renamed to `deck` (`omnipha/deck#1`).
- No history from upstream is kept; do not force-push `main`.
