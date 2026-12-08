# deck

The Omnipha mobile shell: home screen, lock screen, quick settings, notifications and app launcher for Omnipha phones.

Part of [Omnipha](https://github.com/omnipha): kernels and userspace for current phones, running Debian. deck is an independent fork of [phosh](https://gitlab.gnome.org/World/Phosh/phosh) (v0.59.0) and is developed here from now on. It is not affiliated with or endorsed by the upstream project.

deck is part of a three-repo set: deck (shell), [keel](https://github.com/omnipha/keel) (compositor), [rudder](https://github.com/omnipha/rudder) (on-screen keyboard).

## Status

- Imported from upstream v0.59.0 as a single commit, no code changes yet.
- Source, binary and package names are still the upstream names (`phosh`); renaming is planned.
- Origin, credits and deviations: [DOWNSTREAM.md](DOWNSTREAM.md).

## Build

```sh
sudo apt -y install build-essential
sudo apt -y build-dep .
meson setup _build
meson compile -C _build
xvfb-run meson test --no-suite screenshots -C _build
```

## Run

Start the compositor ([keel](https://github.com/omnipha/keel)), then the shell:

```sh
_build/run
# or, with keel built in ../keel:
../keel/_build/run -C ./data/phoc.ini -E _build/run
```

On an installed system: `systemctl start phosh` (runs as uid 1000).

## Layout

- `src/` shell code, `plugins/` shell plugins, `data/` schemas and assets, `debian/` packaging.
- Requires meson >= 1.7.0.

## License

Mainly GPL-3.0-or-later. Individual files carry other licenses; see `COPYING` (GPL-3.0), `debian/copyright` (per-file licenses of bundled protocols and subprojects). Copyright notices in source files are unchanged.

## Credits

Based on the work of the Phosh authors and contributors (Purism SPC, the GNOME community and others).

## Contributing

See [AGENTS.md](AGENTS.md) and the [org conventions](https://github.com/omnipha/.github). English only, one fix per PR, sign commits (`git commit -s`).
