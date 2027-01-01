#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Unit tests for omnipha-browser vendor GL/Vulkan env handling (omnipha/linux-mediatek-mt6855#93).
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
WRAPPER="$SCRIPT_DIR/omnipha-browser"
SEAT_HELPER="$SCRIPT_DIR/omnipha-browser-seat.sh"

TMP_ROOT=$(mktemp -d)
trap 'rm -rf -- "$TMP_ROOT"' EXIT

MOCK_BIN="$TMP_ROOT/mock-chromium"
cat > "$MOCK_BIN" <<'EOF'
#!/bin/sh
printf 'LD_SET=%s\n' "${LD_LIBRARY_PATH+1}"
printf 'LD_VAL=%s\n' "${LD_LIBRARY_PATH-}"
printf 'VK_SET=%s\n' "${VK_ICD_FILENAMES+1}"
printf 'VK_VAL=%s\n' "${VK_ICD_FILENAMES-}"
EOF
chmod 0755 "$MOCK_BIN"

PRESENT_GBM="$TMP_ROOT/present/opt/pvr-ddk-1.15/shim/gbm/pvr_gbm.so"
mkdir -p -- "$(dirname -- "$PRESENT_GBM")"
: > "$PRESENT_GBM"
PRESENT_GLOB="$TMP_ROOT/present/opt/pvr-ddk-*/shim/gbm/pvr_gbm.so"
MISSING_GLOB="$TMP_ROOT/missing/opt/pvr-ddk-*/shim/gbm/pvr_gbm.so"
DIR_GBM="$TMP_ROOT/dir/opt/pvr-ddk-1.15/shim/gbm/pvr_gbm.so"
mkdir -p -- "$DIR_GBM"
DIR_GLOB="$TMP_ROOT/dir/opt/pvr-ddk-*/shim/gbm/pvr_gbm.so"

PVR_LD="/opt/pvr-ddk-1.15/shim/glibc-gl:/opt/pvr-ddk-1.15/shim:/opt/pvr-ddk-1.15/lib64"
MIXED_LD="/opt/pvr-ddk-1.15/shim/glibc-gl:/usr/local/lib:/opt/pvr-ddk-1.15/lib64"
PVR_VK="/opt/pvr-ddk-1.15/shim/pvr_ddk115_icd.json"
MESA_VK="/usr/share/vulkan/icd.d/lvp_icd.json"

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

check_env() {
    label="$1"
    exp_ld_set="$2"
    exp_ld_val="$3"
    exp_vk_set="$4"
    exp_vk_val="$5"
    exp_err_lines="$6"
    out_file="$7"
    err_file="$8"

    got_ld_set=$(sed -n 's/^LD_SET=//p' "$out_file")
    got_ld_val=$(sed -n 's/^LD_VAL=//p' "$out_file")
    got_vk_set=$(sed -n 's/^VK_SET=//p' "$out_file")
    got_vk_val=$(sed -n 's/^VK_VAL=//p' "$out_file")
    got_err_lines=$(wc -l < "$err_file" | tr -d ' ')

    ok=1
    if [ "$got_ld_set" != "$exp_ld_set" ] || [ "$got_ld_val" != "$exp_ld_val" ]; then
        fail "$label: LD_LIBRARY_PATH set=$got_ld_set val='$got_ld_val' (expected set=$exp_ld_set val='$exp_ld_val')"
        ok=0
    fi
    if [ "$got_vk_set" != "$exp_vk_set" ] || [ "$got_vk_val" != "$exp_vk_val" ]; then
        fail "$label: VK_ICD_FILENAMES set=$got_vk_set val='$got_vk_val' (expected set=$exp_vk_set val='$exp_vk_val')"
        ok=0
    fi
    if [ "$got_err_lines" != "$exp_err_lines" ]; then
        fail "$label: expected $exp_err_lines stderr lines, got $got_err_lines ($(cat "$err_file"))"
        ok=0
    fi
    if [ "$ok" -eq 1 ]; then
        pass "$label"
    fi
}

run_wrapper() {
    out_file="$1"
    err_file="$2"
    shift 2
    env "$@" \
        OMNIPHA_BROWSER_SEAT_HELPER="$SEAT_HELPER" \
        OMNIPHA_CHROMIUM_BIN="$MOCK_BIN" \
        "$WRAPPER" --temp-profile about:blank >"$out_file" 2>"$err_file"
}

# 1. Default with pvr_gbm.so present keeps vendor GL and Vulkan ICD
o="$TMP_ROOT/1.out"; e="$TMP_ROOT/1.err"
run_wrapper "$o" "$e" -u OMNIPHA_CHROMIUM_FORCE_MESA -u OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL \
    "LD_LIBRARY_PATH=$PVR_LD" "VK_ICD_FILENAMES=$PVR_VK" "OMNIPHA_PVR_GBM_GLOB=$PRESENT_GLOB"
check_env "default keeps vendor GL/VK when pvr_gbm.so present" "1" "$PVR_LD" "1" "$PVR_VK" "0" "$o" "$e"

# 2. Legacy OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL=1 is a no-op alias (keeps vendor GL)
o="$TMP_ROOT/2.out"; e="$TMP_ROOT/2.err"
run_wrapper "$o" "$e" -u OMNIPHA_CHROMIUM_FORCE_MESA "OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL=1" \
    "LD_LIBRARY_PATH=$PVR_LD" "VK_ICD_FILENAMES=$PVR_VK" "OMNIPHA_PVR_GBM_GLOB=$PRESENT_GLOB"
check_env "ALLOW_VENDOR_GL=1 no-op keeps vendor GL/VK" "1" "$PVR_LD" "1" "$PVR_VK" "0" "$o" "$e"

# 3. Legacy OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL=0 is also a no-op alias (keeps vendor GL)
o="$TMP_ROOT/3.out"; e="$TMP_ROOT/3.err"
run_wrapper "$o" "$e" -u OMNIPHA_CHROMIUM_FORCE_MESA "OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL=0" \
    "LD_LIBRARY_PATH=$PVR_LD" "VK_ICD_FILENAMES=$PVR_VK" "OMNIPHA_PVR_GBM_GLOB=$PRESENT_GLOB"
check_env "ALLOW_VENDOR_GL=0 no-op keeps vendor GL/VK" "1" "$PVR_LD" "1" "$PVR_VK" "0" "$o" "$e"

# 4. OMNIPHA_CHROMIUM_FORCE_MESA=1 strips only /opt/pvr-ddk-* and unsets VK_ICD_FILENAMES
o="$TMP_ROOT/4.out"; e="$TMP_ROOT/4.err"
run_wrapper "$o" "$e" -u OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL "OMNIPHA_CHROMIUM_FORCE_MESA=1" \
    "LD_LIBRARY_PATH=$MIXED_LD" "VK_ICD_FILENAMES=$PVR_VK" "OMNIPHA_PVR_GBM_GLOB=$PRESENT_GLOB"
check_env "FORCE_MESA=1 strips pvr entries preserving /usr/local/lib" "1" "/usr/local/lib" "" "" "0" "$o" "$e"

# 5. OMNIPHA_CHROMIUM_FORCE_MESA=1 unsets LD_LIBRARY_PATH when only /opt/pvr-ddk-* entries exist
o="$TMP_ROOT/5.out"; e="$TMP_ROOT/5.err"
run_wrapper "$o" "$e" "OMNIPHA_CHROMIUM_FORCE_MESA=1" "OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL=1" \
    "LD_LIBRARY_PATH=$PVR_LD" "VK_ICD_FILENAMES=$PVR_VK" "OMNIPHA_PVR_GBM_GLOB=$PRESENT_GLOB"
check_env "FORCE_MESA=1 overrides ALLOW_VENDOR_GL=1 and unsets empty LD_LIBRARY_PATH" "" "" "" "" "0" "$o" "$e"

# 6. Missing pvr_gbm.so with vendor LD_LIBRARY_PATH falls back to Mesa with 1 stderr line
o="$TMP_ROOT/6.out"; e="$TMP_ROOT/6.err"
run_wrapper "$o" "$e" -u OMNIPHA_CHROMIUM_FORCE_MESA -u OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL \
    "LD_LIBRARY_PATH=$MIXED_LD" "VK_ICD_FILENAMES=$PVR_VK" "OMNIPHA_PVR_GBM_GLOB=$MISSING_GLOB"
check_env "missing pvr_gbm.so falls back to Mesa with 1 stderr line" "1" "/usr/local/lib" "" "" "1" "$o" "$e"

# 7. Missing pvr_gbm.so with only vendor VK_ICD_FILENAMES falls back to Mesa with 1 stderr line
o="$TMP_ROOT/7.out"; e="$TMP_ROOT/7.err"
run_wrapper "$o" "$e" -u OMNIPHA_CHROMIUM_FORCE_MESA -u OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL \
    -u LD_LIBRARY_PATH "VK_ICD_FILENAMES=$PVR_VK" "OMNIPHA_PVR_GBM_GLOB=$MISSING_GLOB"
check_env "missing pvr_gbm.so with vendor VK_ICD_FILENAMES only falls back" "" "" "" "" "1" "$o" "$e"

# 8. Directory named pvr_gbm.so does not satisfy the check
o="$TMP_ROOT/8.out"; e="$TMP_ROOT/8.err"
run_wrapper "$o" "$e" -u OMNIPHA_CHROMIUM_FORCE_MESA -u OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL \
    "LD_LIBRARY_PATH=$PVR_LD" "VK_ICD_FILENAMES=$PVR_VK" "OMNIPHA_PVR_GBM_GLOB=$DIR_GLOB"
check_env "directory pvr_gbm.so falls back to Mesa" "" "" "" "" "1" "$o" "$e"

# 9. Non-PowerVR environment leaves LD_LIBRARY_PATH and VK_ICD_FILENAMES untouched silently
o="$TMP_ROOT/9.out"; e="$TMP_ROOT/9.err"
run_wrapper "$o" "$e" -u OMNIPHA_CHROMIUM_FORCE_MESA -u OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL \
    "LD_LIBRARY_PATH=/usr/local/lib" "VK_ICD_FILENAMES=$MESA_VK" "OMNIPHA_PVR_GBM_GLOB=$MISSING_GLOB"
check_env "non-PVR env untouched with 0 stderr lines" "1" "/usr/local/lib" "1" "$MESA_VK" "0" "$o" "$e"

# 10. OMNIPHA_CHROMIUM_FORCE_MESA=0 keeps vendor GL when pvr_gbm.so is present
o="$TMP_ROOT/10.out"; e="$TMP_ROOT/10.err"
run_wrapper "$o" "$e" -u OMNIPHA_CHROMIUM_ALLOW_VENDOR_GL "OMNIPHA_CHROMIUM_FORCE_MESA=0" \
    "LD_LIBRARY_PATH=$PVR_LD" "VK_ICD_FILENAMES=$PVR_VK" "OMNIPHA_PVR_GBM_GLOB=$PRESENT_GLOB"
check_env "FORCE_MESA=0 keeps vendor GL/VK when pvr_gbm.so present" "1" "$PVR_LD" "1" "$PVR_VK" "0" "$o" "$e"

printf '\nSummary: %d passed, %d failed\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
