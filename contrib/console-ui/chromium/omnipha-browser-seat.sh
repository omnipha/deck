# Shared POSIX sh helpers for console-ui Chromium seat detection and
# consolidated single-profile resolution.
# Sourced by /etc/chromium.d/60-omnipha-mobile and /usr/local/bin/omnipha-browser;
# must remain safe under both `set -eu` and Debian's /usr/bin/chromium wrapper.

# Read optional system defaults from /etc/omnipha/console-ui-browser.conf
# without clobbering caller-provided environment overrides.
omnipha_load_browser_conf() {
    _omnipha_conf="${OMNIPHA_BROWSER_CONF:-/etc/omnipha/console-ui-browser.conf}"
    [ -n "$_omnipha_conf" ] && [ -r "$_omnipha_conf" ] || {
        unset _omnipha_conf
        return 0
    }
    while IFS= read -r _omnipha_line || [ -n "$_omnipha_line" ]; do
        case "$_omnipha_line" in
            ''|'#'*)
                continue
                ;;
            OMNIPHA_CHROMIUM_SEAT_USER=*)
                if [ -z "${OMNIPHA_CHROMIUM_SEAT_USER:-}" ]; then
                    _omnipha_val=${_omnipha_line#OMNIPHA_CHROMIUM_SEAT_USER=}
                    _omnipha_val=${_omnipha_val#\"}; _omnipha_val=${_omnipha_val%\"}
                    _omnipha_val=${_omnipha_val#\'}; _omnipha_val=${_omnipha_val%\'}
                    OMNIPHA_CHROMIUM_SEAT_USER=$_omnipha_val
                fi
                ;;
            OMNIPHA_CHROMIUM_DATA_DIR=*)
                if [ -z "${OMNIPHA_CHROMIUM_DATA_DIR:-}" ]; then
                    _omnipha_val=${_omnipha_line#OMNIPHA_CHROMIUM_DATA_DIR=}
                    _omnipha_val=${_omnipha_val#\"}; _omnipha_val=${_omnipha_val%\"}
                    _omnipha_val=${_omnipha_val#\'}; _omnipha_val=${_omnipha_val%\'}
                    OMNIPHA_CHROMIUM_DATA_DIR=$_omnipha_val
                fi
                ;;
            OMNIPHA_CHROMIUM_CDP_PORT=*)
                if [ -z "${OMNIPHA_CHROMIUM_CDP_PORT:-}" ]; then
                    _omnipha_val=${_omnipha_line#OMNIPHA_CHROMIUM_CDP_PORT=}
                    _omnipha_val=${_omnipha_val#\"}; _omnipha_val=${_omnipha_val%\"}
                    _omnipha_val=${_omnipha_val#\'}; _omnipha_val=${_omnipha_val%\'}
                    OMNIPHA_CHROMIUM_CDP_PORT=$_omnipha_val
                fi
                ;;
        esac
    done < "$_omnipha_conf"
    unset _omnipha_conf _omnipha_line _omnipha_val
}

# Populate _omnipha_seat_user, _omnipha_seat_uid, _omnipha_seat_home,
# _omnipha_seat_runtime, _omnipha_seat_dbus, and _omnipha_seat_session.
omnipha_detect_seat() {
    _omnipha_seat_user=""
    _omnipha_seat_uid=""
    _omnipha_seat_home=""
    _omnipha_seat_runtime=""
    _omnipha_seat_dbus=""
    _omnipha_seat_session=""

    omnipha_load_browser_conf

    if [ "${OMNIPHA_CHROMIUM_SEAT_USER:-}" = "none" ]; then
        return 0
    fi

    if [ -n "${OMNIPHA_CHROMIUM_SEAT_USER:-}" ]; then
        _omnipha_seat_user="$OMNIPHA_CHROMIUM_SEAT_USER"
    elif command -v loginctl >/dev/null 2>&1; then
        _omnipha_cand_sid=""
        _omnipha_cand_user=""
        _omnipha_sessions=$(loginctl list-sessions --no-legend 2>/dev/null || true)
        while read -r _omnipha_sid _omnipha_rest; do
            [ -n "$_omnipha_sid" ] || continue
            _omnipha_s_name=""
            _omnipha_s_seat=""
            _omnipha_s_type=""
            _omnipha_s_active=""
            _omnipha_s_state=""
            _omnipha_s_props=$(loginctl show-session "$_omnipha_sid" \
                -p Name -p Seat -p Type -p Active -p State 2>/dev/null || true)
            while IFS='=' read -r _omnipha_k _omnipha_v; do
                case "$_omnipha_k" in
                    Name) _omnipha_s_name=$_omnipha_v ;;
                    Seat) _omnipha_s_seat=$_omnipha_v ;;
                    Type) _omnipha_s_type=$_omnipha_v ;;
                    Active) _omnipha_s_active=$_omnipha_v ;;
                    State) _omnipha_s_state=$_omnipha_v ;;
                esac
            done <<EOF
$_omnipha_s_props
EOF
            [ -n "$_omnipha_s_seat" ] || continue
            case "$_omnipha_s_type" in
                wayland|x11) ;;
                *) continue ;;
            esac
            if [ "$_omnipha_s_active" = "yes" ] && [ -n "$_omnipha_s_name" ]; then
                _omnipha_seat_user=$_omnipha_s_name
                _omnipha_seat_session=$_omnipha_sid
                break
            fi
            if [ -z "$_omnipha_cand_user" ] && [ -n "$_omnipha_s_name" ]; then
                case "$_omnipha_s_state" in
                    active|online)
                        _omnipha_cand_user=$_omnipha_s_name
                        _omnipha_cand_sid=$_omnipha_sid
                        ;;
                esac
            fi
        done <<EOF
$_omnipha_sessions
EOF
        if [ -z "$_omnipha_seat_user" ] && [ -n "$_omnipha_cand_user" ]; then
            _omnipha_seat_user=$_omnipha_cand_user
            _omnipha_seat_session=$_omnipha_cand_sid
        fi
        unset _omnipha_cand_sid _omnipha_cand_user _omnipha_sessions \
            _omnipha_sid _omnipha_rest _omnipha_s_name _omnipha_s_seat \
            _omnipha_s_type _omnipha_s_active _omnipha_s_state _omnipha_s_props \
            _omnipha_k _omnipha_v
    fi

    if [ -z "$_omnipha_seat_user" ]; then
        _omnipha_greetd="${OMNIPHA_GREETD_CONF:-/etc/greetd/config.toml}"
        if [ -n "$_omnipha_greetd" ] && [ -r "$_omnipha_greetd" ]; then
            while IFS= read -r _omnipha_line || [ -n "$_omnipha_line" ]; do
                case "$_omnipha_line" in
                    user\ =*|user=*)
                        _omnipha_val=${_omnipha_line#*=}
                        _omnipha_val=${_omnipha_val# }
                        _omnipha_val=${_omnipha_val#\"}; _omnipha_val=${_omnipha_val%\"}
                        _omnipha_val=${_omnipha_val#\'}; _omnipha_val=${_omnipha_val%\'}
                        if [ -n "$_omnipha_val" ]; then
                            _omnipha_seat_user=$_omnipha_val
                            break
                        fi
                        ;;
                esac
            done < "$_omnipha_greetd"
        fi
        unset _omnipha_greetd _omnipha_line _omnipha_val
    fi

    if [ -n "$_omnipha_seat_user" ]; then
        _omnipha_pw=$(getent passwd "$_omnipha_seat_user" 2>/dev/null || true)
        if [ -n "$_omnipha_pw" ]; then
            IFS=: read -r _omnipha_pw_n _omnipha_pw_p _omnipha_seat_uid \
                _omnipha_pw_g _omnipha_pw_c _omnipha_seat_home _omnipha_pw_s <<EOF
$_omnipha_pw
EOF
            if [ -n "$_omnipha_seat_uid" ]; then
                _omnipha_seat_runtime="/run/user/${_omnipha_seat_uid}"
                _omnipha_seat_dbus="unix:path=${_omnipha_seat_runtime}/bus"
            fi
        fi
        unset _omnipha_pw _omnipha_pw_n _omnipha_pw_p _omnipha_pw_g _omnipha_pw_c _omnipha_pw_s
    fi
}

# Resolve OMNIPHA_CHROMIUM_DATA_DIR to the Wayland seat user's single
# persistent profile when the caller runs under another UID with default HOME
# (unless OMNIPHA_CHROMIUM_DATA_DIR or XDG_CONFIG_HOME is explicitly set).
omnipha_resolve_data_dir() {
    omnipha_detect_seat
    _omnipha_self_uid=$(id -u)
    _omnipha_self_pw=$(getent passwd "$_omnipha_self_uid" 2>/dev/null || true)
    _omnipha_self_home=""
    if [ -n "$_omnipha_self_pw" ]; then
        IFS=: read -r _omnipha_n _omnipha_p _omnipha_u _omnipha_g _omnipha_c \
            _omnipha_self_home _omnipha_s <<EOF
$_omnipha_self_pw
EOF
        unset _omnipha_n _omnipha_p _omnipha_u _omnipha_g _omnipha_c _omnipha_s
    fi
    unset _omnipha_self_pw

    if [ -z "${OMNIPHA_CHROMIUM_DATA_DIR:-}" ]; then
        if [ -n "${XDG_CONFIG_HOME:-}" ]; then
            _omnipha_cfg_home="$XDG_CONFIG_HOME"
        elif [ -n "${_omnipha_seat_uid:-}" ] && \
             [ "$_omnipha_self_uid" -ne "$_omnipha_seat_uid" ] && \
             [ -n "${_omnipha_seat_home:-}" ] && \
             { [ -z "${HOME:-}" ] || [ "${HOME:-}" = "$_omnipha_self_home" ]; }; then
            _omnipha_cfg_home="${_omnipha_seat_home}/.config"
        else
            _omnipha_cfg_home="${HOME:-$_omnipha_self_home}/.config"
        fi
        OMNIPHA_CHROMIUM_DATA_DIR="${_omnipha_cfg_home}/chromium-omnipha"

        # Unify ~/.config/chromium-omnipha -> chromium only inside a directory
        # owned by the caller so non-seat UIDs never touch the seat home or
        # recreate a split ~/.config/chromium under their own home.
        _omnipha_is_remote_seat=0
        if [ -n "${_omnipha_seat_home:-}" ] && \
           [ -n "${_omnipha_seat_uid:-}" ] && \
           [ "$_omnipha_self_uid" -ne "$_omnipha_seat_uid" ] && \
           [ "$_omnipha_cfg_home" = "${_omnipha_seat_home}/.config" ]; then
            _omnipha_is_remote_seat=1
        fi
        if [ "$_omnipha_is_remote_seat" -eq 0 ] && \
           [ ! -e "$OMNIPHA_CHROMIUM_DATA_DIR" ] && \
           [ ! -L "$OMNIPHA_CHROMIUM_DATA_DIR" ] && \
           [ -n "$_omnipha_cfg_home" ]; then
            _omnipha_default_dir="$_omnipha_cfg_home/chromium"
            if [ ! -e "$_omnipha_default_dir" ] && [ ! -L "$_omnipha_default_dir" ]; then
                mkdir -p "$_omnipha_default_dir" 2>/dev/null && \
                    chmod 700 "$_omnipha_default_dir" 2>/dev/null || true
            fi
            if [ -d "$_omnipha_default_dir" ]; then
                ln -s chromium "$OMNIPHA_CHROMIUM_DATA_DIR" 2>/dev/null || true
            fi
            unset _omnipha_default_dir
        fi
        unset _omnipha_is_remote_seat _omnipha_cfg_home
    fi
    unset _omnipha_self_uid _omnipha_self_home
}

# Reclaim a stale Chromium SingletonLock (and matching SingletonCookie /
# SingletonSocket) in the given profile directory when the lock target
# `<hostname>-<PID>` is malformed, names a different hostname than `uname -n`,
# or names a PID that is not alive on the current host.
# When the hostname matches (or `uname -n` is unavailable), uses `kill -0` under
# LC_ALL=C: exit 0 or EPERM ("Operation not permitted") counts as alive and
# keeps all three files untouched; ESRCH ("No such process") removes all three
# files and logs one line to stderr.
# Missing or unreadable lock files are a silent no-op.
omnipha_reclaim_stale_singleton_lock() {
    _omnipha_dir="${1:-}"
    if [ -z "$_omnipha_dir" ] || [ ! -d "$_omnipha_dir" ]; then
        unset _omnipha_dir
        return 0
    fi

    _omnipha_lock="${_omnipha_dir}/SingletonLock"
    _omnipha_cookie="${_omnipha_dir}/SingletonCookie"
    _omnipha_socket="${_omnipha_dir}/SingletonSocket"

    if [ ! -L "$_omnipha_lock" ] && [ ! -e "$_omnipha_lock" ]; then
        unset _omnipha_dir _omnipha_lock _omnipha_cookie _omnipha_socket
        return 0
    fi

    if [ ! -L "$_omnipha_lock" ]; then
        if [ -f "$_omnipha_lock" ] && [ ! -r "$_omnipha_lock" ]; then
            unset _omnipha_dir _omnipha_lock _omnipha_cookie _omnipha_socket
            return 0
        fi
        rm -f -- "$_omnipha_lock" "$_omnipha_cookie" "$_omnipha_socket" 2>/dev/null || true
        printf 'omnipha-browser: removed malformed SingletonLock (not a symlink) in %s\n' \
            "$_omnipha_dir" >&2
        unset _omnipha_dir _omnipha_lock _omnipha_cookie _omnipha_socket
        return 0
    fi

    if ! _omnipha_target=$(readlink -- "$_omnipha_lock" 2>/dev/null); then
        unset _omnipha_dir _omnipha_lock _omnipha_cookie _omnipha_socket _omnipha_target
        return 0
    fi

    _omnipha_pid="${_omnipha_target##*-}"
    _omnipha_host="${_omnipha_target%-"$_omnipha_pid"}"

    if [ -z "$_omnipha_target" ] || \
       [ "$_omnipha_host" = "$_omnipha_target" ] || \
       [ -z "$_omnipha_host" ]; then
        rm -f -- "$_omnipha_lock" "$_omnipha_cookie" "$_omnipha_socket" 2>/dev/null || true
        printf 'omnipha-browser: removed malformed SingletonLock (%s) in %s\n' \
            "$_omnipha_target" "$_omnipha_dir" >&2
        unset _omnipha_dir _omnipha_lock _omnipha_cookie _omnipha_socket \
            _omnipha_target _omnipha_pid _omnipha_host
        return 0
    fi

    case "$_omnipha_pid" in
        ''|0*|*[!0-9]*)
            rm -f -- "$_omnipha_lock" "$_omnipha_cookie" "$_omnipha_socket" 2>/dev/null || true
            printf 'omnipha-browser: removed malformed SingletonLock (%s) in %s\n' \
                "$_omnipha_target" "$_omnipha_dir" >&2
            unset _omnipha_dir _omnipha_lock _omnipha_cookie _omnipha_socket \
                _omnipha_target _omnipha_pid _omnipha_host
            return 0
            ;;
    esac

    _omnipha_cur_host=$(uname -n 2>/dev/null || true)
    if [ -n "$_omnipha_cur_host" ] && [ "$_omnipha_host" != "$_omnipha_cur_host" ]; then
        rm -f -- "$_omnipha_lock" "$_omnipha_cookie" "$_omnipha_socket" 2>/dev/null || true
        printf 'omnipha-browser: removed stale SingletonLock (%s, hostname mismatch vs %s) in %s\n' \
            "$_omnipha_target" "$_omnipha_cur_host" "$_omnipha_dir" >&2
        unset _omnipha_dir _omnipha_lock _omnipha_cookie _omnipha_socket \
            _omnipha_target _omnipha_pid _omnipha_host _omnipha_cur_host
        return 0
    fi

    _omnipha_krc=0
    _omnipha_kerr=$(LC_ALL=C kill -0 "$_omnipha_pid" 2>&1) || _omnipha_krc=$?
    if [ "$_omnipha_krc" -eq 0 ]; then
        unset _omnipha_dir _omnipha_lock _omnipha_cookie _omnipha_socket \
            _omnipha_target _omnipha_pid _omnipha_host _omnipha_cur_host \
            _omnipha_kerr _omnipha_krc
        return 0
    fi

    case "$_omnipha_kerr" in
        *"Operation not permitted"*|*"not permitted"*|*EPERM*)
            unset _omnipha_dir _omnipha_lock _omnipha_cookie _omnipha_socket \
                _omnipha_target _omnipha_pid _omnipha_host _omnipha_cur_host \
                _omnipha_kerr _omnipha_krc
            return 0
            ;;
        *"No such process"*|*ESRCH*)
            rm -f -- "$_omnipha_lock" "$_omnipha_cookie" "$_omnipha_socket" 2>/dev/null || true
            printf 'omnipha-browser: removed stale SingletonLock (%s, pid %s not alive) in %s\n' \
                "$_omnipha_target" "$_omnipha_pid" "$_omnipha_dir" >&2
            ;;
        *)
            # Unknown kill error: leave lock intact rather than risking a live profile.
            ;;
    esac

    unset _omnipha_dir _omnipha_lock _omnipha_cookie _omnipha_socket \
        _omnipha_target _omnipha_pid _omnipha_host _omnipha_cur_host \
        _omnipha_kerr _omnipha_krc
    return 0
}

omnipha_cleanup_seat_vars() {
    unset _omnipha_seat_user _omnipha_seat_uid _omnipha_seat_home \
        _omnipha_seat_runtime _omnipha_seat_dbus _omnipha_seat_session
}
