# `console-ui` Shared Browser Setup (`chromium`)

Shared mobile-ready browser configuration for every device running the
Omnipha `console-ui` stack (`deck` + `keel` + `rudder`), moved from
`omnipha/images` ([omnipha/deck#61](https://github.com/omnipha/deck/issues/61);
originally tracked in
[omnipha/images#106](https://github.com/omnipha/images/issues/106) and
[omnipha/images#109](https://github.com/omnipha/images/issues/109)).

`deck`, `keel`, and `rudder` ship no browser; devices on the `console-ui`
profile install `chromium` from Debian (`trixie`) as the sole browser (no
fallback browser), then apply this shared setup.

## Files
- [packages.txt](packages.txt) — Debian package list (`chromium` only; no fallback browser).
- [chromium/60-omnipha-mobile](chromium/60-omnipha-mobile) -> `/etc/chromium.d/60-omnipha-mobile`:
  - Native Wayland + `zwp_text_input_v3` OSK integration when `WAYLAND_DISPLAY` is set (`--ozone-platform=wayland --enable-wayland-ime --wayland-text-input-version=3`).
  - Always-on loopback CDP (`--remote-debugging-port=9222` with `--remote-debugging-address` unset so DevTools binds `127.0.0.1` only) paired with an explicit non-default `--user-data-dir` (`${OMNIPHA_CHROMIUM_DATA_DIR:-${XDG_CONFIG_HOME:-$HOME/.config}/chromium-omnipha}`), skipped if the caller passes `--temp-profile`, `--user-data-dir`, or `--remote-debugging-port`. Whenever `chromium-omnipha` does not already exist, it symlinks `chromium-omnipha -> chromium` (creating `~/.config/chromium` `0700` if absent) so `~/.config/chromium` and `~/.openclaw/browser/openclaw/user-data -> ~/.config/chromium` stay unified as one shared persistent profile without deleting existing data while Chromium 136+ still keeps `--remote-debugging-port=9222` enabled.
  - Touch-friendly chrome, touch events, overscroll/pull-to-refresh, smooth scrolling, and directional touch selection handles (`--top-chrome-touch-ui=enabled --touch-events=enabled --overscroll-history-navigation=1 --pull-to-refresh=1 --enable-smooth-scrolling --touch-selection-strategy=direction`).
  - Zero-copy Panfrost GPU tile rasterization (`--enable-zero-copy`) and readable font floor (`--blink-settings=textAutosizingEnabled=true,minimumFontSize=12`, alongside compositor `scale=3` -> `dpr=3`; `--force-device-scale-factor` and V4L2 decode flags were tested and dropped).
  - `--no-first-run --password-store=basic` so passwordless `greetd` autologin sessions start with no first-run modal or GNOME Keyring prompt.
  - `--renderer-process-limit=3 --process-per-site` to bound multi-tab RAM usage across lower-memory mobile devices without `--enable-low-end-device-mode` (which degrades tile rasterization to 16-bit banding).
  - `--enable-features=WebRtcPipeWireCamera` to expose PipeWire + `libcamera` SoftISP cameras to WebRTC `getUserMedia()` instead of raw V4L2 Bayer capture nodes (disabled by default in Chromium 156).
- [chromium/50-omnipha-mobile.json](chromium/50-omnipha-mobile.json) -> `/etc/chromium/policies/recommended/50-omnipha-mobile.json`:
  - Sets `BookmarkBarEnabled: false` (reclaims vertical height), `HighEfficiencyModeEnabled: true` (Memory Saver tab discarding under pressure), `DownloadDirectory: "${user_home}/Downloads"`, `DefaultBrowserSettingEnabled: false`, `BrowserSignin: 0`, and `SyncDisabled: true` (suppresses default-browser, sign-in, and sync prompts; all `Recommended` so user-overridable).
- [chromium/omnipha-browser](chromium/omnipha-browser) -> `/usr/local/bin/omnipha-browser`:
  - Prepends quoted `--user-agent="Mozilla/5.0 (X11; Linux <arch>; Mobile) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/<major>.0.0.0 Mobile Safari/537.36"` cleanly before delegating to `/usr/bin/chromium` (Debian's `/usr/bin/chromium` wrapper expands `$CHROMIUM_FLAGS` unquoted, so spaced User-Agent strings cannot go into `/etc/chromium.d/`, while `60-omnipha-mobile` supplies the non-spaced flags once without duplication). Because every launch path uses the same `--user-data-dir`, Chromium's `SingletonSocket` keeps a single browser instance and opens subsequent launches as tabs.
- [chromium/chromium.desktop](chromium/chromium.desktop) -> `/usr/local/share/applications/chromium.desktop`:
  - Invokes `/usr/local/bin/omnipha-browser %U`, sets `X-Purism-FormFactor=Workstation;Mobile;` for `deck`'s adaptive app filter, and sets `StartupWMClass=chromium-browser` (matching raw Chromium's `chromium-browser` Wayland `app_id`, while `chromium.desktop` desktop ID already matches `CHROME_DESKTOP`-tagged `chromium` `app_id`) + HTTP/HTTPS/HTML MIME handlers.
- [mimeapps.list](mimeapps.list) -> merged into `/etc/xdg/mimeapps.list` (`text/html`, `application/xhtml+xml`, `x-scheme-handler/http`, `x-scheme-handler/https` -> `chromium.desktop`).
- [gschema/80_omnipha_console_ui_browser.gschema.override](gschema/80_omnipha_console_ui_browser.gschema.override) -> `/usr/local/share/glib-2.0/schemas/` (`chromium.desktop` in `favorites` / `force-adaptive`, `scale-to-fit=true`).
- [install-console-ui-browser](install-console-ui-browser) — non-interactive installer for all files above.

## Mobile Linux Sources Reused
- **Debian `/etc/chromium.d/` & `/usr/bin/chromium` launcher**: standard Debian Chromium drop-in directory (`man chromium`, `/etc/chromium.d/README`) and `/etc/chromium/policies/recommended/` policy mechanism.
- **Phosh / Mobian / postmarketOS Wayland & OSK flags**: `--ozone-platform=wayland --enable-wayland-ime --wayland-text-input-version=3` (Chromium Ozone Wayland IME / `zwp_text_input_v3` protocol alignment for Squeekboard/Stevia/`rudder`), `--top-chrome-touch-ui=enabled`, `--touch-events=enabled`, and `X-Purism-FormFactor=Workstation;Mobile;` (`sm.puri.phoc` `scale-to-fit=true`, per Phosh/Mobian mobile app guidelines).
- **postmarketOS `mobile-config-firefox` User-Agent pattern**: preserves `Linux <arch>` while adding the `Mobile` token (`https://gitlab.postmarketos.org/postmarketOS/mobile-config-firefox`) instead of masking the host OS as Android.
- **Mobian / PinePhone Chromium memory tuning**: `--renderer-process-limit=3 --process-per-site` (caps per-tab renderer processes on mobile RAM budgets while retaining full 24-bit rendering).

## Shared Profile & Agent CDP Attachment
When the desktop session (`greetd` -> `debian`, uid `1000`) and an agent
service (for example OpenClaw running as `user`, uid `10000`) run under
different UIDs:
- The desktop user owns the single Wayland Chromium instance and its explicit
  `--user-data-dir` (`~/.config/chromium-omnipha`) so `SingletonSocket`,
  `SingletonLock`, and Wayland display access remain under one UID.
- The agent attaches over loopback CDP (`http://127.0.0.1:9222`) in
  attach-only mode (e.g. `browser.profiles.openclaw = { "cdpUrl": "http://127.0.0.1:9222", "attachOnly": true }`)
  instead of launching a second headless profile or touching another UID's
  `0700` files. Both human and agent share the same live tabs, cookies, and
  logins across restarts.

> [!WARNING]
> **Local CDP risk**: Chrome DevTools Protocol on `127.0.0.1:9222` has no
> per-user authentication over loopback TCP. Leaving `--remote-debugging-address`
> unset restricts it to `127.0.0.1` (not exposed on network interfaces), but
> **any local account or process on the machine can connect to `127.0.0.1:9222`
> and control the browser** (navigate, read cookies/storage, or run scripts in
> signed-in sessions).

## Install
```sh
sudo apt-get update && sudo apt-get install -y --no-install-recommends chromium
sudo ./contrib/console-ui/install-console-ui-browser
```
