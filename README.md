# deck

The Omnipha mobile shell: home screen, lock screen, quick settings, notifications and app launcher for Omnipha phones.

Part of [Omnipha](https://github.com/omnipha): kernels and userspace for current phones, running Debian. deck is an independent fork of [phosh](https://gitlab.gnome.org/World/Phosh/phosh) (v0.59.0) and is developed here from now on. It is not affiliated with or endorsed by the upstream project.

deck is part of a three-repo set: deck (shell), [keel](https://github.com/omnipha/keel) (compositor), [rudder](https://github.com/omnipha/rudder) (on-screen keyboard).

## Status

- Renamed from upstream `phosh` to `deck` (`omnipha/deck#1`).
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
../keel/_build/run -C ./data/keel.ini -E _build/run
```

On an installed system: `systemctl start deck` (runs as uid 1000).

## Layout

- `src/` shell code, `plugins/` shell plugins, `data/` schemas and assets, `contrib/console-ui/` shared mobile Chromium setup, `debian/` packaging.
- Requires meson >= 1.7.0.

## Shared browser setup (`console-ui`)

`deck`, `keel`, and `rudder` ship no browser; devices running the `console-ui` stack install Debian's `chromium` as the sole browser and apply the shared mobile configuration in [`contrib/console-ui/`](contrib/console-ui/README.md) (Wayland + `zwp_text_input_v3` OSK, touch UI, loopback CDP on `127.0.0.1:9222` with shared profile, mobile User-Agent, `WebRtcPipeWireCamera`, desktop entry, MIME handlers, recommended policies, and GSchema overrides):

```sh
sudo apt-get update && sudo apt-get install -y --no-install-recommends chromium
sudo ./contrib/console-ui/install-console-ui-browser
```

## License

Mainly GPL-3.0-or-later. Individual files carry other licenses; see `COPYING` (GPL-3.0), `debian/copyright` (per-file licenses of bundled protocols and subprojects). Copyright notices in source files are unchanged.

## Credits

Based on the work of the Phosh authors and contributors (Purism SPC, the GNOME community and others).

## Contributing

See [AGENTS.md](AGENTS.md) and the [org conventions](https://github.com/omnipha/.github). English only, one fix per PR, sign commits (`git commit -s`).
