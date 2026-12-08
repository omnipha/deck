# Origin and credits

deck is an independent fork of **phosh** (mobile Wayland shell).

- Upstream: https://gitlab.gnome.org/World/Phosh/phosh
- Imported version: v0.59.0
- Upstream commit: d587ead710b22c3f318df60ac457f44684ae0493
- Import: single commit without upstream history. The full history is at upstream up to the commit above.
- License: GPL-3.0-or-later for the project as a whole. Some files use other licenses: `COPYING` (GPL-3.0), `debian/copyright` (per-file licenses of bundled protocols and subprojects). Copyright notices in source files are unchanged.
- Credits: the Phosh authors and contributors (Purism SPC, the GNOME community and others).

The name Phosh belongs to the upstream project. This project is not affiliated with or endorsed by upstream.

## Deviations from upstream

- `src/libphosh-abi.dump` is present in the tree. Upstream excludes it from release archives via `.gitattributes`.
- README, `DOWNSTREAM.md`, `AGENTS.md` are Omnipha-specific.
- No functional code changes yet. Record every future deviation here.

## Following upstream

Upstream is not merged automatically. Look at upstream releases and security fixes, and port what is needed by hand. Note the upstream version or commit in the commit message.
