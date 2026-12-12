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
- `debian/control`: allow `libevince-dev | libevince-gtk3-dev` for Debian trixie build-dep compatibility.
- `meson.build`: relax `dconf` dependency from `>= 0.49` to `>= 0.40` (Debian trixie ships `0.40.0`).
- `meson.options`, `plugins/meson.build`, `plugins/ticket-box/meson.build`, `meson.build`: add `-Dticket-box-plugin=auto|enabled|disabled` (default `auto`) so the `ticket-box` lockscreen plugin is skipped when `evince-document-3.0` / `evince-view-3.0` are absent.
- `src/util.h`: check `g_settings_schema_has_key()` in `PHOSH_UTIL_BUILD_KEYBINDING` so missing GNOME 49 `org.gnome.shell.keybindings` keys (e.g. `screen-brightness-up`) do not abort on GNOME 48 / Debian trixie.
- `tests/meson.build`: include `@datadir@/glib-2.0/schemas` in `GSETTINGS_SCHEMA_DIR` so compositor-backed unit/integration tests find `mobi.phosh.phoc` when built against prefix `/opt/omnipha`.
- Coordinated rename (`omnipha/deck#1`): renamed meson project (`deck`), binaries (`deck`, `deck-session`, `deck-searchd`, `deck-calendar-server`), shared/bindings library (`libdeck-0.45`), session/desktop/systemd units (`deck.session`, `wayland-sessions/deck.desktop`, `deck.service`, `deck.target`, `gnome-session@deck.target.d/session.conf` with symlinks for `mobi.phosh.Shell.service`/`target`), compositor config (`keel.ini` with `/etc/phosh/phoc.ini` and `phoc.ini` symlink fallbacks), compositor default (`keel`), docs, `.gitlab-ci.yml`, and Debian packages (`deck`, `deck-common`, `deck-dev`, `deck-doc`, `deck-mobile-tweaks`, `deck-plugins`, `libdeck-0.45-0`, `libdeck-0.45-dev`, `gir1.2-deck-0-dev` with `Provides/Replaces/Conflicts`).
- **Kept external ABI IDs & upstream metadata** (compatibility with `keel`, `rudder`, `gnome-session`, plugins, D-Bus, and attribution): `app_id = 'mobi.phosh.Shell'` (`mobi.phosh.Shell.desktop`, `mobi.phosh.Shell.Portal`, `mobi.phosh.Shell.Search`, `mobi.phosh.Shell.CalendarServer`), `mobi.phosh.OSK.target`, `XDG_CURRENT_DESKTOP=Phosh:GNOME` (`phosh-portals.conf`), GSettings schema IDs (`mobi.phosh.shell*`, `mobi.phosh.plugins.*`), public C symbol/GIR/header API (`libphosh.h`, `phosh_*`, `Phosh-0.gir`), and copyright/license headers, upstream URLs, and commit SHA.
- `meson.options`, `data/`: add `-Dunlocked=true|false` option (default `false`) to append `--unlocked` in `mobi.phosh.Shell.desktop` and `deck.service` (`mobi.phosh.Shell.service`).
- `src/monitor-manager.c`: skip `phosh_monitor_set_color_temp()` in `on_gsd_color_temperature_changed()` when `!phosh_monitor_has_gamma (monitor)` (`omnipha/deck#5`).
- `tests/meson.build`: link `test-shell` and manager integration tests with `phosh_export_sym_link_arg` so installed quick-setting plugins resolve `phosh_*` symbols.
- `src/emergency-calls-manager.c`: log `G_DBUS_ERROR_SERVICE_UNKNOWN` in `on_update_finish()` with `g_debug` instead of `g_warning` when `org.gnome.Calls` is absent.
- `src/dbus/org.gnome.Mutter.DisplayConfig.xml`, `src/monitor-manager.c`: expose the `Luminance` (`aa{sv}`) D-Bus property so GNOME 48 `gnome-control-center` display panel opens without `update_luminance: assertion 'variant' failed` criticals.
- `src/layout-manager.c`: fall back to loading `gmobile/display-panels/<compatible>.json` from XDG data directories via `gm_display_panel_new_from_data()` when `libgmobile` has no built-in panel definition for the device.
- `src/layersurface.c`: track the scale factor of the last painted buffer committed by GDK and defer out-of-band `wl_surface_commit()` calls until GDK redraws at the new output scale, freeze frame updates / out-of-band commits until the initial `zwlr_layer_surface_v1.configure` event arrives (fixing `layer_surface has never been configured` when mapped during DPMS blanking), and guard re-entrant `zwlr_layer_surface_v1.closed` during `phosh_layer_surface_map()`.
- `src/drag-surface.c`, `src/shell.c`, `src/top-panel.c`, `src/home.c`, `src/lockscreen.c`, `src/lockscreen-manager.c`, `src/background-manager.c`: apply `PhoshDragSurface` initial state safely if `configure` arrives after `map`, track `"destroy"` on `top_panel`, `home`, `background`, `lockscreen`, and `shields` so compositor `closed` events cannot leave dangling widget pointers, guard `wl_output` / `primary_monitor` across re-entrant `map()` roundtrips and `background-manager` idle init across multi-output disable/enable transitions (`omnipha/deck#21`).
- `src/monitor/monitor.c`, `src/monitor/monitor.h`, `src/monitor-manager.c`, `src/shell.c`, `src/layersurface.c`, `src/background-manager.c`, `src/top-panel.c`, `src/lockscreen-manager.c`: wait for mode and `xdg_output` metadata before emitting `PhoshMonitor::configured`, disconnect `on_monitor_configured` before emitting `monitor-added`, tear down shell/layer listeners via `monitor-removed` before releasing Wayland resources cleanly without `g_object_run_dispose()` mid-emission (preventing `handler_unref_R` in `gsignal.c`), destroy any stale `lockscreen` before replacing `self->lockscreen`, track primary monitor signal handler IDs cleanly (`g_signal_handler_is_connected`), and skip mapping layer surfaces/backgrounds whose `wl_output` already vanished re-entrantly (`omnipha/deck#21`).
- `src/monitor-manager-priv.h`, `src/monitor-manager.c`, `src/screen-saver-manager.c`, `src/shell-priv.h`, `src/shell.c`: wake powered-off outputs (wlr-output-power OFF mode) and re-enable disabled `zwlr_output_manager_v1` heads (`wlr-randr --off`) on `XF86PowerOff` press regardless of presence-derived `self->active`, preserving `LONG_PRESS_TIMEOUT` when awake and fixing `phosh_shell_get_screen_saver_manager()`'s type check (`omnipha/deck#30`).
- `src/idle-manager.c`, `src/screen-saver-manager.c`: reset Wayland `ext_idle_notification_v1` timers via `phosh_idle_manager_reset_timers()` when screensaver `active` transitions `TRUE -> FALSE` (e.g. non-input unblank via `DisplayConfig.PowerSaveMode=0` or `ScreenSaver.SetActive(false)`), and fix `PROP_ACTIVE` `get_property()` to write `g_value_set_boolean()` instead of overwriting `self->active` (`omnipha/deck#29`).
- `src/screenshot-manager.c`: release `self->frames` (and emit the failure notification for internal captures) when `zwlr_screencopy_frame_v1` or `wl_buffer` allocation fails, guard `self->frames` dereference in `phosh_screenshot_manager_take_screenshot()`, return cleanly when no outputs intersect the requested screenshot area instead of wedging all subsequent screenshots, and in `update_recent_files()` match `G_FILE_ERROR_NOENT` (with `g_clear_error()`), create `g_get_user_data_dir()` if absent, and fix the bookmark warning strings.
- `src/ui/audio-settings.ui`, `src/ui/bt-status-page.ui`, `src/ui/quick-settings.ui`, `src/ui/wifi-status-page.ui`, `plugins/scaling-quick-setting/qs.ui`: route `sound`, `bluetooth`, `wwan`, `wifi`, and `network` settings shortcuts to `panel.launch-panel` (`org.gnome.Settings.desktop`, since `phosh-mobile-settings` on Debian trixie only implements Phosh-specific panels) and fix the `scaling-quick-setting` target `"displays"` -> `"display"`.
- Host `/opt/omnipha` chroot build recipe uses `--prefix=/opt/omnipha --libdir=lib/aarch64-linux-gnu -Dcompositor=/opt/omnipha/bin/keel -Dgtk_doc=false -Dman=false -Dunlocked=true` against `keel`, `rudder`, `wayland` 1.24.0, and `wayland-protocols` 1.50.

- Debian trixie packaging (`debian/control`, `debian/rules`, `debian/deck.install`, `debian/changelog`):
  - Relax `gnome-shell-common`, `gsettings-desktop-schemas`, `gnome-session-bin`, `gnome-settings-daemon` minimum dependencies to `>= 48` and `phosh-mobile-settings` breaks/conflicts to `<< 0.46~` so `deck` installs cleanly with Debian 13's `phosh-mobile-settings` (`0.46.0-1`), alongside versioned `Provides:`.
  - Support `pkg.deck.unlocked` (`-Dunlocked=true`), `pkg.deck.nopintool` (omit Rust `phosh-pin-tool` crate download in offline chroots), `pkg.deck.nolib`, and `nodoc` (`dh_installman` skip), with matching build-profile restrictions on `Build-Depends` in `debian/control`.

## Following upstream

Upstream is not merged automatically. Look at upstream releases and security fixes, and port what is needed by hand. Note the upstream version or commit in the commit message.
