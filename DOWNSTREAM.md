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
- `src/ui/audio-settings.ui`, `src/ui/brightness-settings.ui`, `src/ui/bt-status-page.ui`, `src/ui/quick-settings.ui`, `src/ui/wifi-status-page.ui`, `plugins/scaling-quick-setting/qs.ui`, `plugins/location-quick-setting/qs.ui`, `plugins/wifi-hotspot-quick-setting/status-page.ui`: route `sound`, `bluetooth`, `wwan`, `wifi`, and `network` settings shortcuts to `panel.launch-panel` (`org.gnome.Settings.desktop`, since `phosh-mobile-settings` on Debian trixie only implements Phosh-specific panels), fix the `scaling-quick-setting` target `"displays"` -> `"display"`, and pass `@av []` instead of `[<\"\">]` so `gnome-control-center` does not emit `Invalid subpage: ''`.
- `tests/testlib.h`, `tests/testlib.c`, `tests/testlib-compositor.c`, `tests/testlib-full-shell.c`, `tests/test-screen-saver-manager.c`: isolate `DBUS_SYSTEM_BUS_ADDRESS` onto a private process-wide `GTestDBus` via `phosh_test_dbus_setup()` / `phosh_test_dbus_teardown()` so compositor-backed integration tests do not leak into live host system services (`iio-sensor-proxy`, `polkitd`) when executed on bare-metal devices.
- `src/shell.c`, `src/notifications/notify-feedback.c`, `src/user-manager.c`, `src/background-cache.c`, `calendar-server/`: clear `notify_manager` before `feedback_manager` in `phosh_shell_dispose()` so `PhoshNotifyFeedback` stops active feedback before `lfb_uninit()`, guard `lfb_is_initted()` and clear single `active_event`/`inactive_event` objects in `phosh_notify_feedback_dispose()`, check `G_IO_ERROR_CANCELLED` before dereferencing `user_data` in `PhoshUserManager` async callbacks, downgrade missing-entry warnings in `phosh_background_cache_remove()` to `g_debug()`, and bind `mobi.phosh.Shell.CalendarServer.service` (`data/systemd/`, `calendar-server/`) to `graphical-session.target` (`After=evolution-calendar-factory.service`) so `deck-calendar-server` exits cleanly before Evolution Data Server during session teardown.
- `src/util.h`, `src/ambient.c`, `src/calls-manager.c`, `src/emergency-calls-manager.c`, `src/connectivity-manager.c`, `src/location-manager.c`, `src/monitor-manager.c`, `src/mpris-manager.c`, `src/battery-manager.c`, `tests/test-calls-manager.c`, `tests/test-emergency-calls-manager.c`: extract `phosh_weak_ref_new()` / `phosh_weak_ref_take()` (`GWeakRef`) helpers in `src/util.h` and guard async D-Bus / GIO callbacks in `PhoshCallsManager`, `PhoshEmergencyCallsManager`, `PhoshConnectivityManager`, `PhoshLocationManager`, `PhoshMonitorManager`, `PhoshMprisManager`, and `PhoshBatteryManager` against disposed `user_data` and `G_IO_ERROR_CANCELLED`, pass `self->cancel` to `phosh_dbus_emergency_calls_call_call_emergency_contact()`, and guard rapid `Call/*` add/remove before proxy completion in `PhoshCallsManager`.
- `src/util.h`, `src/ambient.c`, `src/rotation-manager.c`, `src/proximity.c`, `src/feedback-manager.c`, `src/main.c`, `tests/test-util.c`: add `phosh_dbus_proxy_release_sync()` (skipping unowned D-Bus proxies and bounding synchronous release calls with `G_DBUS_CALL_FLAGS_NO_AUTO_START` + `500 ms` timeout) for `PhoshAmbient`, `PhoshRotationManager`, and `PhoshProximity` disposal, bound `lfb_get_proxy()` default timeout before `lfb_uninit()` in `PhoshFeedbackManager`, and arm the `2 s` shutdown quit timer ahead of `phosh_shell_fade_out()`.
- `src/polkit-auth-agent.c`: track `disposed` state so late `on_agent_registered()` completions after `dispose()` unregister any returned listener handle without leaking or warning, log `G_IO_ERROR_CANCELLED` at `g_debug`, and log `"No session for pid"` registration failures at `g_message` (matching `agent_register_thread()`), preventing `G_DEBUG=fatal-warnings` aborts in headless/compositor tests.
- `src/quick-settings.c`, `src/wifi-status-page.c`, `plugins/wifi-hotspot-quick-setting/wifi-hotspot-status-page.c`, `src/wifi-manager.c`: log `WirelessEnabled` radio-control requests with source widget context (`g_message`) so NetworkManager `radio-control` audits correlate directly with UI click sources (`omnipha/deck#38`).
- `src/wifi-manager.c`, `tests/test-wifi-manager.c`: fall back to `nl80211` (`NETLINK_GENERIC` `NL80211_CMD_GET_INTERFACE` + `NL80211_CMD_GET_STATION`) and sysfs `flags`/`carrier`/`rfkill*` when `NetworkManager` is not running on the system D-Bus, so `PhoshWifiInfo` and Quick Settings display the real WLAN presence, enabled state, signal icon, and SSID on systems using standalone `wpa_supplicant` (`omnipha/linux-qualcomm-sm8350#46`).
- `src/util.c`, `tests/test-util.c`, `tests/system/share/applications/demo-lowercase.desktop`: in `phosh_get_desktop_app_info_for_app_id()`, try `g_desktop_app_info_new("<lowercase>.desktop")` after lowercasing capitalized app IDs (or rev-DNS last components), so capitalized Wayland/XWayland app IDs (e.g. `Chromium` -> `chromium.desktop`) still match even when `StartupWMClass` differs (`chromium-browser`).
- `tests/meson.build`, `tests/check-screenshot-locale.py`, `tests/test-screenshot-locale.py`, `tests/test-take-screenshots.c`: check locale availability via `setlocale(LC_ALL, ...)` at configure time and runtime, skipping ungenerated `screenshots-<lang>` tests with exit code `77` instead of aborting on `Gtk-WARNING` (`omnipha/deck#55`), with host test coverage in `screenshot-locale-check`.
- `contrib/console-ui/`, `README.md`: move the shared `console-ui` mobile Chromium configuration and `install-console-ui-browser` installer from `omnipha/images` (`profiles/console-ui/`) into `deck` (`omnipha/deck#61`).
- `data/gmobile/display-panels/samsung,beyond2lte.json`, `data/meson.build`: migrate Galaxy S10+ (`samsung,beyond2lte`) display cutout/panel profile from `omnipha/images` (`omnipha/images#121`).
- `src/screenshot-manager.c`, `tests/test-screenshot-manager.c`: use `g_file_replace()` in `phosh_screenshot_manager_save_thumbnail()` so reusing an existing screenshot path refreshes the cached thumbnail instead of failing with `G_IO_ERROR_EXISTS`.
- `src/settings/audio-settings.c`, `src/settings/audio-settings-priv.h`, `tests/test-audio-settings.c`: check `gvc_mixer_stream_get_ports()` before calling `gvc_mixer_stream_get_port()` so transient portless PipeWire/PulseAudio sinks during `wireplumber` restarts do not trigger `gvc_mixer_stream_get_port: assertion 'stream->priv->ports != NULL' failed` criticals, and recognize `*-headphones` port names (`mb007-s10-headphones`).
- `src/toplevel-thumbnail.c`, `src/overview.c`, `tests/test-overview.c`, `tests/test-shell.c`: track in-flight `PhoshToplevelThumbnail` refs on the activity so failed, superseded, or closed-activity thumbnail captures release their `zwlr_screencopy_frame_v1` and SHM buffers without leaking, emit `"failed"` at `g_debug` instead of `g_warning`, and guard zero-size allocations and `NULL` toplevels in `phosh_overview_refresh()`.
- `src/battery-manager.{c,h}`, `src/battery-info.{c,h}`, `src/ui/quick-settings.ui`, `src/meson.build`, `tests/stubs/phosh.c`, `tests/test-battery-info.c`: read negotiated external supply voltage (`voltage_now` when `online == 1`) and measured battery charging power (`voltage_now * current_now` while charging) from `power_supply` sysfs with `GUdevClient` updates, and display them by default in the battery quick setting while keeping the top panel unchanged (`omnipha/deck#76`).
- `src/wwan-info.c`, `src/ui/top-panel.ui`, `src/quick-settings.c`, `src/wwan/wwan-manager.{c,h}`, `src/wwan/phosh-wwan-mm.c`, `tests/meson.build`, `tests/test-wwan-info.c`: keep the top-bar cellular indicator visible when no modem is present, display explicit `"No modem"` / `"No SIM"` / `"SIM locked"` states (label, detail widget, tooltip, and icons), update `info` whenever modem/SIM/lock/enable state changes, log ModemManager object add/remove and `WwanEnabled` toggle requests, guard `on_wwan_clicked()` when no modem is present, and read NetworkManager `WwanEnabled` via `phosh_wwan_manager_get_enabled()` when no SIM is inserted so toggling works instead of reading `MM_MODEM_STATE_FAILED` as permanently off (`omnipha/deck#75`).
- `src/wwan/phosh-wwan-iface.{h,c}`, `src/wwan/phosh-wwan-mm.c`, `src/wwan/phosh-wwan-ofono.c`, `src/wwan-info.c`, `tests/test-wwan-info.c`: expose `PhoshWWan:registration-state` from `MMModem3gpp:RegistrationState` / oFono `NetworkRegistration:Status` so `PhoshWWanInfo` shows explicit `"Reg. denied"` / `"Denied"` (`network-cellular-no-route-symbolic`), `"Searching…"` (`network-cellular-acquiring-symbolic`), `"No service"` (`network-cellular-offline-symbolic`), and `"Emergency only"` fallback states when enabled instead of generic `"Cellular"` (`omnipha/deck#85`).
- `contrib/console-ui/chromium/{omnipha-browser-seat.sh,60-omnipha-mobile,omnipha-browser,test-singleton-lock.sh}`, `contrib/console-ui/README.md`, `tests/meson.build`: reclaim stale Chromium `SingletonLock`/`SingletonCookie`/`SingletonSocket` files before exec when the lock target is malformed, names a different hostname than `uname -n` (including reused live PIDs after hostname change, `omnipha/linux-mediatek-mt6855#93`), or names a PID that is not alive on the current host (`kill -0` returns `ESRCH`), keeping same-host live (success or `EPERM`) locks untouched and adding unit test coverage (`omnipha/deck#79`).
- `contrib/console-ui/chromium/{omnipha-browser,test-vendor-gl-env.sh}`, `contrib/console-ui/README.md`, `tests/meson.build`: drop the `4f849ab` Mesa workaround so vendor PowerVR DDK GL/Vulkan stays enabled by default when `/opt/pvr-ddk-*/shim/gbm/pvr_gbm.so` is present, add `OMNIPHA_CHROMIUM_FORCE_MESA=1` opt-out, keep `OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL` as a no-op alias, fall back to Mesa with one stderr line if `pvr_gbm.so` is missing, and add unit test coverage (`omnipha/linux-mediatek-mt6855#93`).
- `src/wifi-manager.{c,h}`, `src/wifi-info.{c,h}`, `src/wifi-status-page.{c,h}`, `src/quick-settings.c`: add `PhoshWifiDevice` tracking every NetworkManager `NMDeviceWifi` (internal + hot-plugged USB sticks) with independent active connection, AP/SSID, signal icon, scanning state, network list, hotspot state, and per-device `Managed` enable/disable toggle (`nm_client_dbus_set_property()`). Single-adapter devices remain visually and behaviorally unchanged (toggling global `WirelessEnabled`); when multiple adapters are present, `PhoshQuickSettings` dynamically adds/removes one tile and status page per extra adapter labeled with the interface name (`omnipha/deck#84`).
- `protocol/phosh-private.xml`, `src/toplevel.{c,h}`, `src/ui/activity.ui`, `src/activity.c`, `src/overview.c`: bump `phosh_private` to version `9` (gracefully skipping on older compositors), track `wl_output` enter/leave in `PhoshToplevel`, add `phosh_toplevel_get_output()` and `phosh_toplevel_move_to_output()`, and show a `video-display-symbolic` move-to-next-output button on `PhoshActivity` cards in the overview whenever more than one monitor is connected (`omnipha/linux-qualcomm-sm8350#178`).
- `src/battery-manager.c`, `src/battery-manager-priv.h`, `tests/test-battery-info.c`: treat `UP_DEVICE_STATE_PENDING_CHARGE` as charged at `100%` (`battery-level-100-charged-symbolic`) and charging below `100%` (`battery-level-<ten>-charging-symbolic`, `charging = TRUE`) whenever an external supply is connected, refresh UPower-derived presentation and charging state on `power_supply` changes, leave `DISCHARGING` and plain `FULLY_CHARGED` unchanged, and add `/phosh/battery-manager/upower-pending-charge` unit test coverage (`omnipha/linux-qualcomm-sm8250#25`).
- Host `/opt/omnipha` chroot build recipe uses `--prefix=/opt/omnipha --libdir=lib/aarch64-linux-gnu -Dcompositor=/opt/omnipha/bin/keel -Dgtk_doc=false -Dman=false -Dunlocked=true` against `keel`, `rudder`, `wayland` 1.24.0, and `wayland-protocols` 1.50.

- Debian trixie packaging (`debian/control`, `debian/rules`, `debian/deck.install`, `debian/changelog`):
  - Relax `gnome-shell-common`, `gsettings-desktop-schemas`, `gnome-session-bin`, `gnome-settings-daemon` minimum dependencies to `>= 48` and `phosh-mobile-settings` breaks/conflicts to `<< 0.46~` so `deck` installs cleanly with Debian 13's `phosh-mobile-settings` (`0.46.0-1`), alongside versioned `Provides:`.
  - Support `pkg.deck.unlocked` (`-Dunlocked=true`), `pkg.deck.nopintool` (omit Rust `phosh-pin-tool` crate download in offline chroots), `pkg.deck.nolib`, and `nodoc` (`dh_installman` skip), with matching build-profile restrictions on `Build-Depends` in `debian/control`.

## Following upstream

Upstream is not merged automatically. Look at upstream releases and security fixes, and port what is needed by hand. Note the upstream version or commit in the commit message.

## Quick-settings column count

- `PhoshQuickSettingsBox` defaults to **2 columns** on the phone (upstream phosh: 3), so labels
  such as "Mobile Data On" fit the tiles at the KingKong 11 width (`tests/test-quick-settings-box.c`
  asserts `2` columns by default).

## Folded idle home & local compositor tests

- `tests/test-shell.c` (`/phosh/shell/idle-home-folded-after-output-toggle`) and
  `tests/test-take-screenshots.c` match `8a6f0cf`'s folded idle home behavior (`PHOSH_STATE_OVERVIEW`
  stays off when `0` toplevels are open, while `Super_L` / `Super+A` explicitly unfolds overview).
- `tests/meson.build` sets `timeout: 90` on `shell` and `timeout: 60` on `tests_manager` so full
  parallel `unit` + `integration` + `screenshots` runs complete without timing out on ARM hardware.
- GitHub Actions CI runs with `-Dphoc_tests=disabled` because `omnipha/keel` requires `wayland >= 1.24.0`
  / `wlroots 0.20.2` (Debian forky, unavailable in Debian trixie apt); `phoc`, `integration`, and
  `screenshots` suites are gated on `-Dphoc_tests=enabled` and verified on-device (`mb007`).

## Deploying the PENDING_CHARGE fix (d9a2b93 / 11b01e56)

### 1. Gap evidence

| Artifact | Size (bytes) | mtime (UTC) | Owner/mode | sha256 | `supply_connected` count | `apply_upower_state` count |
|---|---|---|---|---|---|---|
| `/usr/libexec/deck` | `10815864` | `2026-12-20 15:03:39` | `root:root 0755` | `e32420dcb7d12c32d74b5fc7e6007512d9a00579a6c808d2cdb7e7b0b8a8b174` | `0` | `0` |
| `_build/src/deck` | `10990704` | `2026-12-21 04:44:06` | `user:user 0700` | `bc98eeddeb3c9663ff02e99411ab30ca1d58c8f2ecd0bf53c796e9191f55725c` | `3` | `1` |
| `/var/tmp/deck-build-usr/src/deck` | `10991096` | `2026-12-21 07:51:36` | `user:user 0700` | `f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e` | `3` | `1` |

- `installed_has_fix=false`
- Running process: PID `489` `/usr/libexec/deck --unlocked` (parent PID `458` `/usr/bin/keel`, unit `omnipha-ui.service`)
- Source commit on `main`: `11b01e56a7bfddfc230f88fcbd3d62b960d80ffc` (merge of `d9a2b93eec367ef2804289100477244a7d43c635`)

### 2. Install mechanism

- `dpkg -S /usr/libexec/deck`: no package (`dpkg-query: no path found matching pattern /usr/libexec/deck`)
- `dpkg -l '*deck*' '*phosh*'`: no `deck` package installed (`un phosh` only); no `.deb` present
- `debian/deck.install`: lists `usr/libexec/deck` (via `debian/rules` `dh_auto_configure` / `dh_auto_install`; requires `root` for `dpkg -i`)
- `meson.build`: `libexecdir = prefix / get_option('libexecdir')` (`libexec`)
- Existing `_build` options: `prefix=/usr/local`, `libexecdir=libexec`, `libdir=lib/aarch64-linux-gnu`
- `meson install -C _build` destination: `/usr/local/libexec/deck` (not `/usr/libexec/deck`)
- `_build/phosh-config.h`: `PHOSH_PLUGINS_DIR="/usr/local/lib/aarch64-linux-gnu/deck/plugins"`, `PHOSH_DATA_DIR="/usr/local/share"`, `LOCALEDIR="/usr/local/share/locale"` (`/usr/local/lib/aarch64-linux-gnu/deck` does not exist)
- `/usr/libexec/deck` compiled paths: `/usr/lib/aarch64-linux-gnu/deck/plugins`, `/usr/share/locale`
- `src/meson.build`: `battery-manager.c` statically linked into `src/deck` via `phosh_static_lib_dep` (`bindings-lib=false`)
- Identical `DT_NEEDED` set between `/usr/libexec/deck` and `_build/src/deck`; no `RPATH`/`RUNPATH`
- Target install command: `meson install -C <prefix=/usr builddir>` or single-binary `install` + `mv -f` to `/usr/libexec/deck`
- Privilege required: `root` (`uid=0` / `sudo`); `/usr/libexec` is `drwxr-xr-x root:root`
- Runtime launcher: `/etc/systemd/system/omnipha-ui.service` (`KillMode=control-group`, `After=seatd.service mb014-usb-net.service ssh.service`) -> `/usr/local/sbin/omnipha-ui-start.sh` -> `exec /usr/libexec/deck --unlocked`

### 3. Deploy and rollback commands

`/usr/lib/tmpfiles.d/tmp.conf` line 12 sets `q /var/tmp 1777 root root 30d`, so `/var/tmp/deck-build-usr` can be reaped after 30 days. Step 1 therefore wipes any pre-existing builddir config, normalizes source and build paths via GCC `-ffile-prefix-map` (making the entire unstripped `src/deck` artifact bit-identical across build directory names and depths), and asserts `/usr` paths in `phosh-config.h` before compiling.

If `/var/tmp/deck-build-usr` is gone (or expired by `systemd-tmpfiles`), re-run step 1 (optionally setting `BUILDDIR=<abs-path-without-spaces>`). Step 1 reproduces the exact audited sha256 `f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e` for source commit `11b01e56a7bfddfc230f88fcbd3d62b960d80ffc` on this host toolchain (`meson 1.7.0`, `gcc 14.2.0`, `ld.bfd 2.44`), so step 2's fail-closed check remains actionable from any build directory. Pass the same `BUILDDIR` to step 2 if overridden.

Deploy:

```sh
# 1. Build for prefix=/usr (unprivileged; wipes any stale meson config,
#    normalizes source/build paths, and asserts /usr paths in phosh-config.h)
(
  set -eu
  SRC=/home/user/github_repos/deck
  BUILDDIR="${BUILDDIR:-/var/tmp/deck-build-usr}"
  mkdir -p "$BUILDDIR"
  B="$(realpath "$BUILDDIR")"
  REL="$(realpath -m --relative-to="$B" "$SRC")"
  cd "$SRC"
  CFLAGS="-ffile-prefix-map=${SRC}/=/src/ -ffile-prefix-map=${REL}/=/src/ -ffile-prefix-map=${B}=/build" \
    meson setup --wipe "$B" \
      --prefix=/usr --libdir=lib/aarch64-linux-gnu --libexecdir=libexec \
      -Dcompositor=/usr/bin/keel -Dgtk_doc=false -Dman=false -Dsearchd=false
  grep -qx '#define PHOSH_PLUGINS_DIR "/usr/lib/aarch64-linux-gnu/deck/plugins"' "$B/phosh-config.h" \
    || { echo "ABORT: unexpected PHOSH_PLUGINS_DIR in $B/phosh-config.h" >&2; exit 1; }
  grep -qx '#define PHOSH_DATA_DIR "/usr/share"' "$B/phosh-config.h" \
    || { echo "ABORT: unexpected PHOSH_DATA_DIR in $B/phosh-config.h" >&2; exit 1; }
  grep -qx '#define LOCALEDIR "/usr/share/locale"' "$B/phosh-config.h" \
    || { echo "ABORT: unexpected LOCALEDIR in $B/phosh-config.h" >&2; exit 1; }
  meson compile -C "$B" src/deck
)

# 2. Assert audited path-independent artifact hash (fail closed), backup,
#    atomic install, post-install copy-integrity check, restart preserving --unlocked (root)
(
  set -eu
  BUILDDIR="${BUILDDIR:-/var/tmp/deck-build-usr}"
  expected=f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e
  printf '%s  %s\n' "$expected" "$BUILDDIR/src/deck" | sha256sum -c - || { echo "ABORT: $BUILDDIR/src/deck sha256 mismatch (expected $expected); do not install, re-run step 1" >&2; exit 1; }
  if [ ! -e /usr/libexec/deck.pre-11b01e56 ]; then
    cp -a /usr/libexec/deck /usr/libexec/deck.pre-11b01e56
  fi
  install -m 0755 -o root -g root "$BUILDDIR/src/deck" /usr/libexec/deck.new
  mv -f /usr/libexec/deck.new /usr/libexec/deck
  # Post-install copy-integrity check only (NOT the audit check; expected sha256 was asserted before install)
  sha256sum /usr/libexec/deck "$BUILDDIR/src/deck"
  strings /usr/libexec/deck | grep -c supply_connected
  strings /usr/libexec/deck | grep -c apply_upower_state
  systemctl restart omnipha-ui.service
  ps -ef | grep '[d]eck --unlocked'
)
```

On pre-install hash mismatch (or missing/unreadable artifact), step 2 aborts before creating the backup or running `install`: do not install; re-run step 1 (which wipes stale config and rebuilds path-independently). If the mismatch persists after a source change or toolchain upgrade, re-audit the rebuilt artifact and update `expected` only after audit before deploying. An existing `/usr/libexec/deck.pre-11b01e56` backup is preserved across retries rather than overwritten. The post-install `sha256sum /usr/libexec/deck "$BUILDDIR/src/deck"` line is a copy-integrity check only (it confirms the installed file matches its source and cannot detect an unaudited source binary).

Rollback (root; non-destructive and repeatable — backup is copied, not moved):

```sh
(
  set -eu
  backup=/usr/libexec/deck.pre-11b01e56
  if [ ! -f "$backup" ] || [ ! -s "$backup" ]; then
    echo "ABORT: rollback backup $backup is missing or empty; refusing to modify /usr/libexec/deck." >&2
    exit 1
  fi
  install -m 0755 -o root -g root "$backup" /usr/libexec/deck.rollback.new
  mv -f /usr/libexec/deck.rollback.new /usr/libexec/deck
  # Post-rollback copy-integrity check (compare against section 1 pre-fix sha256 e32420dcb7d12c32d74b5fc7e6007512d9a00579a6c808d2cdb7e7b0b8a8b174)
  sha256sum /usr/libexec/deck "$backup"
  systemctl restart omnipha-ui.service
  ps -ef | grep '[d]eck --unlocked'
)
```

Because rollback stages a copy with `install` and atomically swaps `/usr/libexec/deck.rollback.new` into `/usr/libexec/deck`, `/usr/libexec/deck.pre-11b01e56` remains intact so rollback can be repeated (including after a partial first deploy). If the backup is missing or empty, rollback aborts immediately before modifying `/usr/libexec/deck` or restarting `omnipha-ui.service`.

#### Reproduced runbook defects (2026-12-21, unprivileged host)

Two defects existed in the previous version of section 3 (`86dedf0dad4744ac92cfec379f4a54239c96932e`):

- **Defect A (path-dependent pinned hash `9efe6ccce34e22d5a306f5fbba52966ae39b851939f08fe417b6de8901265f24`):**
  - Prior build without `-ffile-prefix-map` in `/var/tmp/deck-build-usr` vs a fresh build with identical options in `/var/tmp/deck-repro-a`:
    ```sh
    meson setup /var/tmp/deck-repro-a --prefix=/usr --libdir=lib/aarch64-linux-gnu --libexecdir=libexec -Dcompositor=/usr/bin/keel -Dgtk_doc=false -Dman=false -Dsearchd=false
    meson compile -C /var/tmp/deck-repro-a src/deck
    sha256sum /var/tmp/deck-build-usr/src/deck /var/tmp/deck-repro-a/src/deck
    expected=9efe6ccce34e22d5a306f5fbba52966ae39b851939f08fe417b6de8901265f24
    printf '%s  %s\n' "$expected" /var/tmp/deck-repro-a/src/deck | sha256sum -c -
    ```
  - Exit codes: `repro_a_setup_rc=0`, `repro_a_compile_rc=0`, `sha256sum -c` exit `1`.
  - Outputs:
    ```text
    9efe6ccce34e22d5a306f5fbba52966ae39b851939f08fe417b6de8901265f24  /var/tmp/deck-build-usr/src/deck
    ee79277d1b6092f7de667c4bbf2060b3d7ec2de5c9d0c9d48f514f754b0abe79  /var/tmp/deck-repro-a/src/deck
    /var/tmp/deck-repro-a/src/deck: FAILED
    sha256sum: WARNING: 1 computed checksum did NOT match
    ```
  - Section comparison (`readelf -SW`, 40 sections total): `36/40` byte-identical (including `.text` `1116268` B, `.rodata` `248720` B, `.data` `3628` B, `.dynstr` `40780` B, `.dynsym` `40080` B, `.data.rel.ro` `38592` B, `.gresource.phosh` `203544` B, `.gresource.cui` `28704` B, `.eh_frame` `284680` B, `.symtab` `320496` B, `.strtab` `309657` B, `.shstrtab` `416` B, `.comment` `31` B, `.note.ABI-tag` `32` B). Only `4/40` differed: `.note.gnu.build-id` (`7c4caa4c5f7f2d2f32ea5517cd3b9d6373164e70` vs `34d7565a20e0d7a61347fe0a2734421f633168b2`), `.debug_info`, `.debug_line`, and `.debug_line_str` (`25936` vs `25934` B), driven by `DW_AT_comp_dir` (`/var/tmp/deck-build-usr` vs `/var/tmp/deck-repro-a`).
  - Stripping test (why approach `a` was not chosen over `-ffile-prefix-map`):
    - `objcopy --strip-debug`: `equal=false` (`bfddca7ed20bc81f9792d61153f01e9c802b496a9cecd09c0c3ed20260ccd21d` vs `feb29f8720528925ec51e2e6a2b0264634f36909bc154eb5d29f5ca5770de7db`, `2865704` B) — `.note.gnu.build-id` still embeds the pre-strip debug hash.
    - `objcopy --strip-all`: `equal=false` (`836e9c7267062fd7b3a1f97c77e82b7dd9f04d68dadadb11f048b0a851fbd16f` vs `527bf0bfb05823ab64915fae5979165e83739b6c5cbf6a9917674dfba0ce858b`, `2246208` B) — same `.note.gnu.build-id` difference.
    - `objcopy --strip-debug --remove-section=.note.gnu.build-id`: `equal=true` at identical depth 2 (`5234458550fbc73ba6f62fd0a531b7af7fd948309fbefe8de77c193d3441d223`, `2865592` B, `32` section headers remaining), **but failed at depth 3** (unmapped `/var/tmp/deck-pfx-2/nested/src/deck`: `eb0bfc9f87eaee59240f93198a1171f8fc88be8d07ff56482d96e73621fb49ae`) because `.rodata` embeds relative `__FILE__` strings (`../../../home/user/github_repos/deck/src/*.c` vs `../../../../home/user/github_repos/deck/src/*.c`).
    - `objcopy --strip-all --remove-section=.note.gnu.build-id`: `equal=true` at identical depth 2 (`de351bbedd176db92d3d16732132b46d76cf5f929beb69eaf9fce38bfe8345f9`, `2246120` B), same depth limitation plus drops `.symtab`/`.strtab`.

- **Defect B (non-idempotent `meson setup` silently keeps foreign options):**
  - Executed against `/var/tmp/deck-repro-b`:
    ```sh
    meson setup /var/tmp/deck-repro-b --prefix=/usr/local --libdir=lib/aarch64-linux-gnu --libexecdir=libexec -Dcompositor=/usr/bin/keel -Dgtk_doc=false -Dman=false -Dsearchd=false
    meson setup /var/tmp/deck-repro-b --prefix=/usr --libdir=lib/aarch64-linux-gnu --libexecdir=libexec -Dcompositor=/usr/bin/keel -Dgtk_doc=false -Dman=false -Dsearchd=false
    ```
  - Exit codes: `setup1_rc=0`, `setup2_rc=0`.
  - `setup2` output:
    ```text
    Directory already configured.

    Just run your build command (e.g. ninja) and Meson will regenerate as necessary.
    Run "meson setup --reconfigure" to force Meson to regenerate.

    If build failures persist, run "meson setup --wipe" to rebuild from scratch
    using the same options as passed when configuring the build.
    ```
  - Resulting state after `setup2`: `meson-info/intro-buildoptions.json`, `meson introspect --buildoptions`, and `meson-private/cmd_line.txt` all reported `prefix = /usr`, while `/var/tmp/deck-repro-b/phosh-config.h` still contained:
    ```text
    #define PHOSH_PLUGINS_DIR "/usr/local/lib/aarch64-linux-gnu/deck/plugins"
    ```
    Checking `intro-buildoptions.json` alone therefore would not detect the stale header; step 1 uses `meson setup --wipe` and directly asserts `phosh-config.h`.

#### Verified path-independent build and guard proof (2026-12-21)

- Chosen approach (`CFLAGS="-ffile-prefix-map=${SRC}/=/src/ -ffile-prefix-map=${REL}/=/src/ -ffile-prefix-map=${B}=/build"` with `meson setup --wipe` and `phosh-config.h` assertions) executed unprivileged on `aarch64` (`meson 1.7.0`, `gcc 14.2.0`, `ld.bfd 2.44`):
  - **Fresh empty directory** (`/var/tmp/deck-fresh-empty`): `fresh_empty_rc=0`; `phosh-config.h` contains `PHOSH_PLUGINS_DIR "/usr/lib/aarch64-linux-gnu/deck/plugins"`, `PHOSH_DATA_DIR "/usr/share"`, `LOCALEDIR "/usr/share/locale"`.
  - **Wrong-prefix poisoned directory** (`/var/tmp/deck-repro-b`, previously configured with `--prefix=/usr/local` and poisoned by bare `meson setup`): before `PHOSH_PLUGINS_DIR "/usr/local/lib/aarch64-linux-gnu/deck/plugins"`; after corrected step 1: `fixed_repro_b_rc=0`, `repro_b_compile_rc=0`, `PHOSH_PLUGINS_DIR "/usr/lib/aarch64-linux-gnu/deck/plugins"`, zero `/usr/local` strings, `sha256sum` = `f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e`.
  - **Different build directory names and depths** (all full unstripped `src/deck`, `10991096` bytes, Build ID `0e7f972f5282f967c98ffa21038e452904ad9e6d`, `cmp rc=0`):
    - `/var/tmp/deck-build-usr/src/deck` (depth 2): `f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e`
    - `/var/tmp/deck-pfx-1/src/deck` (depth 2): `f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e`
    - `/var/tmp/deck-pfx-2/nested/src/deck` (depth 3, `REL=../../../../home/user/github_repos/deck`): `f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e`
    - `/var/tmp/deck-repro-b/src/deck` (depth 2, recovered from `/usr/local`): `f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e`
  - **Semantic equivalence vs previous unmapped build `9efe6ccce34e22d5a306f5fbba52966ae39b851939f08fe417b6de8901265f24`:**
    - `.rodata` string diff: `178` `__FILE__` entries rewritten from `../../../home/user/github_repos/deck/src/*.c` to `/src/src/*.c`, `non-path diffs: old=0 new=0` (`.rodata` size `248720` -> `243024`, `-5696` B).
    - Byte-identical sections: `.dynstr` (`40780` B), `.dynsym` (`40080` B), `.gresource.phosh` (`203544` B), `.gresource.cui` (`28704` B), `.strtab` (`309657` B), `.comment` (`31` B), `.note.ABI-tag` (`32` B).
    - Same-size sections whose bytes shifted only due to `.rodata` shrinking (`.text` `1116268` B, `.data` `3628` B, `.data.rel.ro` `38592` B, `.eh_frame` `284680` B, `.eh_frame_hdr` `47532` B, `.rela.dyn` `68448` B, `.symtab` `320496` B) plus rebuilt `.note.gnu.build-id` and `.debug_*`.
    - `DW_AT_comp_dir`: `/build`; zero `/var/tmp`, `deck-pfx`, `deck-build-usr`, `github_repos`, or `/usr/local` strings anywhere in the binary.
    - Probe directories `/var/tmp/deck-repro-a`, `/var/tmp/deck-repro-b`, `/var/tmp/deck-pfx-1`, `/var/tmp/deck-pfx-2`, and `/var/tmp/deck-fresh-empty` were removed after verification; only `/var/tmp/deck-build-usr` remains.

#### Verified fail-closed assertion output (2026-12-21)

Unprivileged host proof (no root, no `install`, no `mv`, no `systemctl`, no `/usr` writes; `/usr/libexec/deck` remains pre-fix at `e32420dcb7d12c32d74b5fc7e6007512d9a00579a6c808d2cdb7e7b0b8a8b174`):

- Pass case (expected audited path-independent sha256):
  ```sh
  ( expected=f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e; BUILDDIR=/var/tmp/deck-build-usr; printf '%s  %s\n' "$expected" "$BUILDDIR/src/deck" | sha256sum -c - || { echo "ABORT: $BUILDDIR/src/deck sha256 mismatch (expected $expected); do not install, re-run step 1" >&2; exit 1; } )
  ```
  - Exit code: `0`
  - Output:
    ```text
    /var/tmp/deck-build-usr/src/deck: OK
    ```
- Fail case (deliberately wrong expected sha256):
  ```sh
  ( expected=0000000000000000000000000000000000000000000000000000000000000000; BUILDDIR=/var/tmp/deck-build-usr; printf '%s  %s\n' "$expected" "$BUILDDIR/src/deck" | sha256sum -c - || { echo "ABORT: $BUILDDIR/src/deck sha256 mismatch (expected $expected); do not install, re-run step 1" >&2; exit 1; } )
  ```
  - Exit code: `1`
  - Output:
    ```text
    /var/tmp/deck-build-usr/src/deck: FAILED
    sha256sum: WARNING: 1 computed checksum did NOT match
    ABORT: /var/tmp/deck-build-usr/src/deck sha256 mismatch (expected 0000000000000000000000000000000000000000000000000000000000000000); do not install, re-run step 1
    ```

#### Verified step 1 build output (2026-12-21)

- Executed verbatim on host `aarch64` (`meson 1.7.0`, `gcc 14.2.0`, `ld.bfd 2.44`):
  - `meson setup --wipe` exit code: `0`
  - `meson compile -C /var/tmp/deck-build-usr src/deck` exit code: `0` (`[394/394] Linking target src/deck`)
- Produced artifact `/var/tmp/deck-build-usr/src/deck`:
  - ELF: `ELF64`, little-endian, `DYN` (PIE), `AArch64`
  - Size: `10991096` bytes
  - mtime: `2026-12-21 07:51:36.271607729 +0000`
  - Owner/mode: `user:user 0700`
  - Build ID: `0e7f972f5282f967c98ffa21038e452904ad9e6d`
  - sha256: `f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e`
- Fix verification strings and symbols:
  - `strings /var/tmp/deck-build-usr/src/deck | grep -c supply_connected` = `3` (`phosh_battery_manager_get_supply_connected`)
  - `strings /var/tmp/deck-build-usr/src/deck | grep -c apply_upower_state` = `1` (`apply_upower_state`)
  - `nm` symbols: `00000000000bbaa0 T phosh_battery_manager_get_supply_connected`, `00000000000bb684 T phosh_battery_manager_update_upower_state`
- Compiled-in paths (`/usr`-prefixed, zero `/usr/local`, `/var/tmp`, `deck-build-usr`, or `github_repos` occurrences):
  - `/var/tmp/deck-build-usr/phosh-config.h`: `PHOSH_PLUGINS_DIR="/usr/lib/aarch64-linux-gnu/deck/plugins"`, `PHOSH_DATA_DIR="/usr/share"`, `LOCALEDIR="/usr/share/locale"` (`PHOSH_DATA_DIR` is not directly referenced in `src/*.c`)
  - Binary strings matching `^/usr(/(local)?)?/(lib|libexec|share)`: `/usr/lib/aarch64-linux-gnu/deck/plugins`, `/usr/lib/aarch64-linux-gnu/glib-2.0/include`, `/usr/lib/gcc/aarch64-linux-gnu/14/include`, `/usr/share/locale`
  - `strings /var/tmp/deck-build-usr/src/deck | grep -E '/usr/local|/var/tmp|github_repos|deck-build-usr'`: none
- `DT_NEEDED` comparison vs `/usr/libexec/deck`: identical 39-entry set, no `RPATH`/`RUNPATH`:
  - `ld-linux-aarch64.so.1`, `libappstream.so.5`, `libatk-1.0.so.0`, `libc.so.6`, `libcairo.so.2`, `libcallaudio-0.1.so.0`, `libdconf.so.1`, `libfeedback-0.0.so.0`, `libfribidi.so.0`, `libgcr-base-3.so.1`, `libgcr-ui-3.so.1`, `libgdk-3.so.0`, `libgdk_pixbuf-2.0.so.0`, `libgio-2.0.so.0`, `libglib-2.0.so.0`, `libgmobile.so.0`, `libgmodule-2.0.so.0`, `libgnome-bluetooth-3.0.so.13`, `libgnome-desktop-3.so.20`, `libgobject-2.0.so.0`, `libgtk-3.so.0`, `libgudev-1.0.so.0`, `libhandy-1.so.0`, `libjson-glib-1.0.so.0`, `libm.so.6`, `libmm-glib.so.0`, `libnm.so.0`, `libpam.so.0`, `libpango-1.0.so.0`, `libpipewire-0.3.so.0`, `libpolkit-agent-1.so.0`, `libpolkit-gobject-1.so.0`, `libpulse-mainloop-glib.so.0`, `libpulse.so.0`, `libsecret-1.so.0`, `libsoup-3.0.so.0`, `libsystemd.so.0`, `libupower-glib.so.3`, `libwayland-client.so.0`
- `--unlocked` support verified (binary not executed against live session):
  - `main` (`0x34b00`) registers `GOptionEntry` `{"unlocked", 'U', 0, G_OPTION_ARG_NONE, &unlocked, "Don't start with screen locked", NULL}` (`.rodata` `0x147e40`, tail-merged suffix of `"notify::unlocked"` at `0x147e38`; short flag `0x55` `'U'` at `0x34b8c`; help string at `0x1454b0`)
- `/usr/libexec/deck` was not modified and remains pre-fix (`e32420dcb7d12c32d74b5fc7e6007512d9a00579a6c808d2cdb7e7b0b8a8b174`, `supply_connected=0`, `apply_upower_state=0`) until a root operator runs step 2.

### 4. Test result

- `meson compile -C _build`: exit `0` (`ninja: no work to do.`)
- `meson test -C _build --no-suite screenshots` (private headless `keel`, `WLR_BACKENDS=headless`, `WLR_RENDERER=pixman`, `WLR_LIBINPUT_NO_DEVICES=1`, temp `XDG_RUNTIME_DIR` in `/tmp`, `env -u DBUS_SESSION_BUS_ADDRESS -u DISPLAY`, `GDK_BACKEND=wayland`, `NO_AT_BRIDGE=1`): exit `9` (`Ok: 66, Expected Fail: 0, Fail: 8, Unexpected Pass: 0, Skipped: 0, Timeout: 1`)
- `14/75 deck:unit / battery-info OK 0.15s`
- `ok 1 /phosh/battery-manager/sysfs-states`
- `ok 2 /phosh/battery-manager/upower-pending-charge`
- `ok 3 /phosh/battery-info/quick-setting-states`
- `ok 4 /phosh/battery-info/quick-settings-ui-enables-supply-info`
- Unrelated non-OK (9): `46/75 deck:unit / search-provider` (`SIGTRAP`), `50/75 lockshield`, `52/75 layer-surface`, `54/75 notification-banner`, `55/75 drag-surface`, `56/75 system-modal`, `75/75 background` (`TIMEOUT`, `_gtk_css_provider_load_named: assertion '!g_str_equal (name, DEFAULT_THEME_NAME)' failed`), `60/75 deck:integration / shell` (`exit status 1`, `Lost connection to Wayland compositor.`), `72/75 deck:integration / screenshot-manager` (`SIGSEGV`)

#### Verified `prefix=/usr` `battery-info` test (2026-12-21)

- Build dir `/var/tmp/deck-build-usr` options (`meson-info/intro-buildoptions.json`): `prefix=/usr`, `libdir=lib/aarch64-linux-gnu`, `libexecdir=libexec`, `compositor=/usr/bin/keel`, `tests=True`, `unlocked=False`, `gtk_doc=False`, `man=False`, `searchd=False`, `phoc_tests=auto`, `c_args=['-ffile-prefix-map=/home/user/github_repos/deck/=/src/', '-ffile-prefix-map=../../../home/user/github_repos/deck/=/src/', '-ffile-prefix-map=/var/tmp/deck-build-usr=/build']`
- Compile:
  - `meson compile -C /var/tmp/deck-build-usr tests/test-battery-info`: exit `0`
  - Artifact `/var/tmp/deck-build-usr/tests/test-battery-info`: `2263984` bytes, mtime `2026-12-21 07:52:37.017418247 +0000`, sha256 `5694aaeab1a62a27f5c8394ee98760eb3bc0d788419f1e939d05c15fad73265e`
  - `/var/tmp/deck-build-usr/src/deck` unchanged: `10991096` bytes, sha256 `f4152cc4f8c6cec781276053addc48f4d9a93902b8f7f700b011c9ff1fcdb61e`
- Test run (headless private `keel`, `$RT` from `mktemp -d /var/tmp/deck-usr-test-rt.XXXXXX`, mode `0700`, `$RT/keel.ini` containing `[core]` / `xwayland=false`):
  `env -u DBUS_SESSION_BUS_ADDRESS -u DISPLAY XDG_RUNTIME_DIR="$RT" WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 GDK_BACKEND=wayland NO_AT_BRIDGE=1 timeout 60 /usr/bin/keel -C "$RT/keel.ini" -E "sh -c 'meson test -C /var/tmp/deck-build-usr battery-info --print-errorlogs -v; echo \$? >\"$RT/rc\"'"`
  - `keel` exit `0`, `meson test` exit `0` (`Ok: 1, Expected Fail: 0, Fail: 0, Unexpected Pass: 0, Skipped: 0, Timeout: 0`)
- Verbatim TAP lines (`/var/tmp/deck-build-usr/meson-logs/testlog.txt`):
  - `ok 1 /phosh/battery-manager/sysfs-states`
  - `ok 2 /phosh/battery-manager/upower-pending-charge`
  - `ok 3 /phosh/battery-info/quick-setting-states`
  - `ok 4 /phosh/battery-info/quick-settings-ui-enables-supply-info`
- Linking and `RPATH`/`RUNPATH` (`readelf -d`, `ldd`):
  - `/var/tmp/deck-build-usr/tests/test-battery-info`: `20` `DT_NEEDED` entries, strict subset of `/usr/libexec/deck` (`0` test-only), no `RPATH`/`RUNPATH`, zero `/usr/local` strings
  - `ldd` resolution: `0` library-path mismatches vs `/usr/libexec/deck` (`141` lines for `/var/tmp/deck-build-usr/src/deck` vs `141` lines for `/usr/libexec/deck`, differing only in ASLR base addresses for `ld-linux-aarch64.so.1` and `linux-vdso.so.1`; `89` lines for `test-battery-info`)
- Prior unmapped build `9efe6ccce34e22d5a306f5fbba52966ae39b851939f08fe417b6de8901265f24` test run is recorded in commit `e830f8a`.
- `/usr/libexec/deck` unchanged and pre-fix (`e32420dcb7d12c32d74b5fc7e6007512d9a00579a6c808d2cdb7e7b0b8a8b174`, `supply_connected=0`, `apply_upower_state=0`) until a root operator runs step 2.
