#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Unit tests for stale Chromium SingletonLock recovery (omnipha/deck#79).
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SEAT_HELPER="$SCRIPT_DIR/omnipha-browser-seat.sh"
WRAPPER="$SCRIPT_DIR/omnipha-browser"
SNIPPET="$SCRIPT_DIR/60-omnipha-mobile"

TMP_ROOT=$(mktemp -d)
trap 'rm -rf -- "$TMP_ROOT"' EXIT

PASS=0
FAIL=0

fail() {
    printf 'FAIL: %s\n' "$1" >&2
    FAIL=$((FAIL + 1))
}

pass() {
    printf 'PASS: %s\n' "$1"
    PASS=$((PASS + 1))
}

plant_lock() {
    dir="$1"
    target="$2"
    mkdir -p -- "$dir"
    rm -f -- "$dir/SingletonLock" "$dir/SingletonCookie" "$dir/SingletonSocket"
    ln -s -- "$target" "$dir/SingletonLock"
    : > "$dir/SingletonCookie"
    : > "$dir/SingletonSocket"
    printf 'keep\n' > "$dir/Preferences"
}

assert_removed() {
    label="$1"
    dir="$2"
    err_file="$3"
    ok=1
    if [ -L "$dir/SingletonLock" ] || [ -e "$dir/SingletonLock" ]; then
        fail "$label: SingletonLock still present"
        ok=0
    fi
    if [ -e "$dir/SingletonCookie" ]; then
        fail "$label: SingletonCookie still present"
        ok=0
    fi
    if [ -e "$dir/SingletonSocket" ]; then
        fail "$label: SingletonSocket still present"
        ok=0
    fi
    if [ ! -f "$dir/Preferences" ]; then
        fail "$label: Preferences was touched"
        ok=0
    fi
    lines=$(wc -l < "$err_file" | tr -d ' ')
    if [ "$lines" -ne 1 ]; then
        fail "$label: expected 1 stderr line, got $lines ($(cat "$err_file"))"
        ok=0
    fi
    if [ "$ok" -eq 1 ]; then
        pass "$label"
    fi
}

assert_kept() {
    label="$1"
    dir="$2"
    err_file="$3"
    ok=1
    if [ ! -L "$dir/SingletonLock" ] && [ ! -e "$dir/SingletonLock" ]; then
        fail "$label: SingletonLock was removed"
        ok=0
    fi
    if [ ! -e "$dir/SingletonCookie" ]; then
        fail "$label: SingletonCookie was removed"
        ok=0
    fi
    if [ ! -e "$dir/SingletonSocket" ]; then
        fail "$label: SingletonSocket was removed"
        ok=0
    fi
    if [ -s "$err_file" ]; then
        fail "$label: unexpected stderr ($(cat "$err_file"))"
        ok=0
    fi
    if [ "$ok" -eq 1 ]; then
        pass "$label"
    fi
}

find_dead_pid() {
    p=2000000
    while [ "$p" -lt 2005000 ]; do
        if ! kill -0 "$p" 2>/dev/null; then
            printf '%s\n' "$p"
            return 0
        fi
        p=$((p + 1))
    done
    printf '999999\n'
}

DEAD_PID=$(find_dead_pid)
CUR_HOST=$(uname -n)
OTHER_HOST="kingkong-11"
if [ "$CUR_HOST" = "$OTHER_HOST" ]; then
    OTHER_HOST="oldhost-other"
fi

. "$SEAT_HELPER"

# 1a. Dead PID with mismatched hostname -> removed
d="$TMP_ROOT/dead-mismatch"
e="$TMP_ROOT/dead-mismatch.err"
plant_lock "$d" "mb007-${DEAD_PID}"
omnipha_reclaim_stale_singleton_lock "$d" 2>"$e"
assert_removed "dead-pid hostname mismatch" "$d" "$e"

# 1b. Dead PID with multi-hyphen hostname (other host) -> removed
d="$TMP_ROOT/dead-multihyphen"
e="$TMP_ROOT/dead-multihyphen.err"
plant_lock "$d" "${OTHER_HOST}-old-${DEAD_PID}"
omnipha_reclaim_stale_singleton_lock "$d" 2>"$e"
assert_removed "dead-pid multi-hyphen hostname" "$d" "$e"

# 1c. Dead PID on current hostname -> removed
d="$TMP_ROOT/dead-curhost"
e="$TMP_ROOT/dead-curhost.err"
plant_lock "$d" "${CUR_HOST}-${DEAD_PID}"
omnipha_reclaim_stale_singleton_lock "$d" 2>"$e"
assert_removed "dead-pid current hostname" "$d" "$e"

# 1d. Live self PID on other hostname (hostname change / PID reuse) -> removed
d="$TMP_ROOT/host-mismatch-self"
e="$TMP_ROOT/host-mismatch-self.err"
plant_lock "$d" "${OTHER_HOST}-$$"
omnipha_reclaim_stale_singleton_lock "$d" 2>"$e"
assert_removed "hostname mismatch live self-pid" "$d" "$e"

# 1e. Foreign-UID live PID 1 on other hostname -> removed
d="$TMP_ROOT/host-mismatch-pid1"
e="$TMP_ROOT/host-mismatch-pid1.err"
plant_lock "$d" "${OTHER_HOST}-1"
omnipha_reclaim_stale_singleton_lock "$d" 2>"$e"
assert_removed "hostname mismatch foreign-uid PID 1" "$d" "$e"

# 1f. EPERM live PID on other hostname -> removed
d="$TMP_ROOT/host-mismatch-eperm"
e="$TMP_ROOT/host-mismatch-eperm.err"
plant_lock "$d" "${OTHER_HOST}-4242"
(
    kill() {
        printf 'kill: Operation not permitted\n' >&2
        return 1
    }
    . "$SEAT_HELPER"
    omnipha_reclaim_stale_singleton_lock "$d"
) 2>"$e"
assert_removed "hostname mismatch EPERM pid" "$d" "$e"

# 1g. Failed/empty uname -n falls back to PID check (keeps live lock)
d="$TMP_ROOT/uname-empty"
e="$TMP_ROOT/uname-empty.err"
plant_lock "$d" "${OTHER_HOST}-$$"
(
    uname() {
        return 1
    }
    . "$SEAT_HELPER"
    omnipha_reclaim_stale_singleton_lock "$d"
) 2>"$e"
assert_kept "unavailable uname falls back to PID check" "$d" "$e"

# 2. Self PID (live) on current hostname -> kept
d="$TMP_ROOT/self-pid"
e="$TMP_ROOT/self-pid.err"
plant_lock "$d" "${CUR_HOST}-$$"
omnipha_reclaim_stale_singleton_lock "$d" 2>"$e"
assert_kept "self-pid live lock" "$d" "$e"

# 3a. Foreign-UID live lock (PID 1) on current hostname -> kept
d="$TMP_ROOT/pid1-live"
e="$TMP_ROOT/pid1-live.err"
plant_lock "$d" "${CUR_HOST}-1"
omnipha_reclaim_stale_singleton_lock "$d" 2>"$e"
assert_kept "foreign-uid PID 1 live lock" "$d" "$e"

# 3b. Explicit EPERM handling on current hostname (works even as root) -> kept
d="$TMP_ROOT/eperm-mock"
e="$TMP_ROOT/eperm-mock.err"
plant_lock "$d" "${CUR_HOST}-4242"
(
    kill() {
        printf 'kill: Operation not permitted\n' >&2
        return 1
    }
    . "$SEAT_HELPER"
    omnipha_reclaim_stale_singleton_lock "$d"
) 2>"$e"
assert_kept "explicit EPERM live lock" "$d" "$e"

# 4. Absent lock -> no-op
d="$TMP_ROOT/absent"
e="$TMP_ROOT/absent.err"
mkdir -p -- "$d"
printf 'keep\n' > "$d/Preferences"
omnipha_reclaim_stale_singleton_lock "$d" 2>"$e"
if [ -s "$e" ] || [ ! -f "$d/Preferences" ]; then
    fail "absent lock: unexpected stderr or missing Preferences"
else
    pass "absent lock no-op"
fi

# 5. Malformed targets -> removed
for case_spec in \
    "nohyphen:nohyphen" \
    "alpha-pid:mb007-s10-notapid" \
    "empty-pid:mb007-s10-" \
    "empty-host:-12345" \
    "zero-pid:mb007-s10-0" \
    "leading-zero:mb007-s10-00123"
do
    name="${case_spec%%:*}"
    target="${case_spec#*:}"
    d="$TMP_ROOT/malformed-${name}"
    e="$TMP_ROOT/malformed-${name}.err"
    plant_lock "$d" "$target"
    omnipha_reclaim_stale_singleton_lock "$d" 2>"$e"
    assert_removed "malformed target ($name)" "$d" "$e"
done

# 5b. Non-symlink SingletonLock regular file -> removed
d="$TMP_ROOT/malformed-regular"
e="$TMP_ROOT/malformed-regular.err"
mkdir -p -- "$d"
printf 'junk\n' > "$d/SingletonLock"
: > "$d/SingletonCookie"
: > "$d/SingletonSocket"
printf 'keep\n' > "$d/Preferences"
omnipha_reclaim_stale_singleton_lock "$d" 2>"$e"
assert_removed "malformed regular file" "$d" "$e"

# 6. Unknown kill error on current hostname -> conservative keep
d="$TMP_ROOT/unknown-kill"
e="$TMP_ROOT/unknown-kill.err"
plant_lock "$d" "${CUR_HOST}-4242"
(
    kill() {
        printf 'kill: unexpected error\n' >&2
        return 1
    }
    . "$SEAT_HELPER"
    omnipha_reclaim_stale_singleton_lock "$d"
) 2>"$e"
assert_kept "unknown kill error keeps lock" "$d" "$e"

# 7. Wrapper integration with mock CHROMIUM_BIN
MOCK_BIN="$TMP_ROOT/mock-chromium"
cat > "$MOCK_BIN" <<'EOF'
#!/bin/sh
exit 0
EOF
chmod 0755 "$MOCK_BIN"

d="$TMP_ROOT/wrapper-stale-eq"
e="$TMP_ROOT/wrapper-stale-eq.err"
plant_lock "$d" "mb007-${DEAD_PID}"
OMNIPHA_BROWSER_SEAT_HELPER="$SEAT_HELPER" OMNIPHA_CHROMIUM_BIN="$MOCK_BIN" \
    "$WRAPPER" "--user-data-dir=$d" about:blank 2>"$e"
assert_removed "wrapper --user-data-dir= stale" "$d" "$e"

d="$TMP_ROOT/wrapper-stale-sep"
e="$TMP_ROOT/wrapper-stale-sep.err"
plant_lock "$d" "mb007-${DEAD_PID}"
OMNIPHA_BROWSER_SEAT_HELPER="$SEAT_HELPER" OMNIPHA_CHROMIUM_BIN="$MOCK_BIN" \
    "$WRAPPER" --user-data-dir "$d" about:blank 2>"$e"
assert_removed "wrapper --user-data-dir stale" "$d" "$e"

d="$TMP_ROOT/wrapper-host-mismatch"
e="$TMP_ROOT/wrapper-host-mismatch.err"
plant_lock "$d" "${OTHER_HOST}-$$"
OMNIPHA_BROWSER_SEAT_HELPER="$SEAT_HELPER" OMNIPHA_CHROMIUM_BIN="$MOCK_BIN" \
    "$WRAPPER" "--user-data-dir=$d" about:blank 2>"$e"
assert_removed "wrapper --user-data-dir= hostname mismatch live pid" "$d" "$e"

d="$TMP_ROOT/wrapper-live"
e="$TMP_ROOT/wrapper-live.err"
plant_lock "$d" "${CUR_HOST}-$$"
OMNIPHA_BROWSER_SEAT_HELPER="$SEAT_HELPER" OMNIPHA_CHROMIUM_BIN="$MOCK_BIN" \
    "$WRAPPER" "--user-data-dir=$d" about:blank 2>"$e"
assert_kept "wrapper --user-data-dir= live" "$d" "$e"

d="$TMP_ROOT/wrapper-temp-profile"
e="$TMP_ROOT/wrapper-temp-profile.err"
plant_lock "$d" "mb007-${DEAD_PID}"
OMNIPHA_BROWSER_SEAT_HELPER="$SEAT_HELPER" OMNIPHA_CHROMIUM_BIN="$MOCK_BIN" \
    OMNIPHA_CHROMIUM_DATA_DIR="$d" \
    "$WRAPPER" --temp-profile about:blank 2>"$e"
if [ ! -L "$d/SingletonLock" ] || [ -s "$e" ]; then
    fail "wrapper --temp-profile touched default lock"
else
    pass "wrapper --temp-profile ignores default lock"
fi

# 8. 60-omnipha-mobile snippet integration
d="$TMP_ROOT/snippet-stale"
e="$TMP_ROOT/snippet-stale.err"
plant_lock "$d" "mb007-${DEAD_PID}"
(
    CHROMIUM_FLAGS=""
    OMNIPHA_BROWSER_SEAT_HELPER="$SEAT_HELPER"
    OMNIPHA_CHROMIUM_DATA_DIR="$d"
    . "$SNIPPET"
) 2>"$e"
assert_removed "60-omnipha-mobile default data dir stale" "$d" "$e"

d="$TMP_ROOT/snippet-host-mismatch"
e="$TMP_ROOT/snippet-host-mismatch.err"
plant_lock "$d" "${OTHER_HOST}-$$"
(
    CHROMIUM_FLAGS=""
    OMNIPHA_BROWSER_SEAT_HELPER="$SEAT_HELPER"
    set -- "--user-data-dir=$d" about:blank
    . "$SNIPPET"
) 2>"$e"
assert_removed "60-omnipha-mobile explicit data dir hostname mismatch live pid" "$d" "$e"

d="$TMP_ROOT/snippet-live"
e="$TMP_ROOT/snippet-live.err"
plant_lock "$d" "${CUR_HOST}-$$"
(
    CHROMIUM_FLAGS=""
    OMNIPHA_BROWSER_SEAT_HELPER="$SEAT_HELPER"
    set -- "--user-data-dir=$d" about:blank
    . "$SNIPPET"
) 2>"$e"
assert_kept "60-omnipha-mobile explicit data dir live" "$d" "$e"

printf '\nSummary: %d passed, %d failed\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
