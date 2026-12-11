#!/usr/bin/env bash
# Unit tests for the state detection in public/upgrade.sh: which phase the
# upgrade script picks, and how it reads lsb_release, mokutil, dkms, ...
# output. The commands are mocked, so this runs anywhere:
#
#   bash install/test/test_upgrade_state.sh
#
# The mocks' $variables expand when the mocks run, and the F_* facts set here
# are read by decide_phase in the sourced script

# shellcheck disable=SC2016,SC2034

set -u
SCRIPT="$(cd "$(dirname "$0")/../.." && pwd)/public/upgrade.sh"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
FAILURES=0
TESTS=0

check() {   # check <description> <expected> <actual>
    TESTS=$((TESTS + 1))
    if [ "$2" != "$3" ]; then
        FAILURES=$((FAILURES + 1))
        echo "FAIL: $1: expected '$2', got '$3'"
    fi
}

# ---------------------------------------------------------------------------
# Mocked commands, controlled by MOCK_* variables
# ---------------------------------------------------------------------------
MOCKS="$TMP/bin"
mkdir -p "$MOCKS"
mock() { printf '#!/usr/bin/env bash\n%s\n' "$2" > "$MOCKS/$1"; chmod +x "$MOCKS/$1"; }
mock lsb_release 'echo "$MOCK_VERSION"'
mock mokutil 'case "$1" in
    --sb-state) echo "$MOCK_SB_STATE" ;;
    --test-key) echo "$2 $MOCK_TEST_KEY" ;;
    --list-new) [ -n "$MOCK_LIST_NEW" ] && echo "$MOCK_LIST_NEW" || { echo "MokNew is empty"; exit 1; } ;;
esac'
mock dkms 'echo "$MOCK_DKMS"'
mock lspci 'echo "$MOCK_LSPCI"'
mock lsmod 'echo "Module Size Used by"; [ -n "$MOCK_LSMOD" ] && echo "$MOCK_LSMOD 1000 0"; true'
mock nvidia-smi 'exit "$MOCK_NVIDIA_SMI"'
mock sudo 'exec "$@"'
export PATH="$MOCKS:$PATH"

export MOCK_VERSION=20.04 MOCK_SB_STATE="SecureBoot enabled" MOCK_TEST_KEY="is not enrolled" \
    MOCK_LIST_NEW="" MOCK_DKMS="nvidia/535.183.01, 5.15.0-91-generic, x86_64: installed" \
    MOCK_LSPCI="01:00.0 VGA compatible controller: NVIDIA Corporation TU117M" MOCK_LSMOD="" MOCK_NVIDIA_SMI=1

mkdir -p "$TMP/efi"
touch "$TMP/MOK.der"
export EFI_DIR="$TMP/efi" MOK_KEY="$TMP/MOK.der" STATE_DIR="$TMP/state" DIST_UPGRADE_LOGS="$TMP/dist-upgrade"

FRAXINUS_UPGRADE_SOURCE_ONLY=1
# shellcheck disable=SC1090,SC1091  # public/upgrade.sh, checked on its own
source "$SCRIPT"

# ---------------------------------------------------------------------------
# decide_phase: the phase from the facts
# ---------------------------------------------------------------------------
phase_for() {   # phase_for VAR=value ... (the rest: a 20.04 laptop, nothing done)
    F_VERSION=20.04 F_SB=enabled F_MOK=enrolled F_IMPORT_BOOT="" F_BOOT_ID=boot2
    F_PREPARED=no F_REBOOT=no F_GPU=yes F_DRIVER_OK=no F_INSTALLED=no
    local assignment
    for assignment in "$@"; do
        eval "$assignment"
    done
    decide_phase
}

check "18.04 is not supported" unsupported "$(phase_for F_VERSION=18.04)"
check "unknown version" unsupported "$(phase_for F_VERSION=unknown)"
check "20.04, nothing done" prepare "$(phase_for)"
check "20.04, prepared, restart needed" reboot "$(phase_for F_PREPARED=yes F_REBOOT=yes)"
check "20.04, prepared: upgrade first, also when the NVIDIA driver doesn't work" release-upgrade \
    "$(phase_for F_PREPARED=yes)"
check "Secure Boot, key not enrolled, never imported" mok-import "$(phase_for F_MOK=missing)"
check "Secure Boot, key imported in this boot but not pending" mok-import \
    "$(phase_for F_MOK=missing F_IMPORT_BOOT=boot2)"
check "Secure Boot, key imported before the last restart, not enrolled" mok-missed \
    "$(phase_for F_MOK=missing F_IMPORT_BOOT=boot1)"
check "Secure Boot, key waiting for the blue screen" mok-reboot "$(phase_for F_MOK=pending)"
check "Key waiting comes before the release upgrade" mok-reboot "$(phase_for F_MOK=pending F_PREPARED=yes)"
check "Key waiting comes before installing Fraxinus" mok-reboot \
    "$(phase_for F_VERSION=22.04 F_MOK=pending F_DRIVER_OK=yes)"
check "Secure Boot off: the key doesn't matter" prepare "$(phase_for F_SB=disabled F_MOK=missing)"
check "No key to enroll" prepare "$(phase_for F_MOK=none)"
check "22.04, driver not working" driver "$(phase_for F_VERSION=22.04)"
check "22.04, driver works" install "$(phase_for F_VERSION=22.04 F_DRIVER_OK=yes)"
check "22.04, no NVIDIA GPU (e.g. a VM)" install "$(phase_for F_VERSION=22.04 F_GPU=no)"
check "22.04, all done" "done" "$(phase_for F_VERSION=22.04 F_DRIVER_OK=yes F_INSTALLED=yes)"
check "22.04, never installs while the driver doesn't work" driver \
    "$(phase_for F_VERSION=22.04 F_INSTALLED=yes)"
check "24.04 is handled like 22.04" install "$(phase_for F_VERSION=24.04 F_GPU=no)"

# ---------------------------------------------------------------------------
# Facts from mocked command output
# ---------------------------------------------------------------------------
check "lsb_release" 22.04 "$(MOCK_VERSION=22.04 fact_ubuntu_version)"
check "Secure Boot enabled" enabled "$(fact_secure_boot)"
check "Secure Boot disabled" disabled "$(MOCK_SB_STATE="SecureBoot disabled" fact_secure_boot)"
check "No Secure Boot support" disabled \
    "$(MOCK_SB_STATE="This system doesn't support Secure Boot" fact_secure_boot)"
check "Legacy BIOS start" disabled "$(EFI_DIR="$TMP/no-efi" fact_secure_boot)"

check "Key not enrolled, nothing pending" missing "$(fact_mok)"
check "Key enrolled" enrolled "$(MOCK_TEST_KEY="is already enrolled" fact_mok)"
check "Key in the enrollment request" pending "$(MOCK_TEST_KEY="is already in the enrollment request" fact_mok)"
check "Key not enrolled, but a key pending" pending \
    "$(MOCK_LIST_NEW="[key 1]
SHA1 Fingerprint: 12:34" fact_mok)"
check "No DKMS modules: nothing to enroll" none "$(MOCK_DKMS="" fact_mok)"
check "No key file: nothing to enroll" none "$(MOK_KEY="$TMP/none.der" fact_mok)"

check "NVIDIA GPU" yes "$(fact_nvidia_gpu)"
check "Intel GPU only" no "$(MOCK_LSPCI="00:02.0 VGA compatible controller: Intel Corporation UHD" fact_nvidia_gpu)"
check "NVIDIA audio device only" no "$(MOCK_LSPCI="01:00.1 Audio device: NVIDIA Corporation" fact_nvidia_gpu)"
check "Driver not loaded" no "$(fact_nvidia_ok)"
check "Driver loaded, nvidia-smi fails" no "$(MOCK_LSMOD=nvidia fact_nvidia_ok)"
check "Driver works" yes "$(MOCK_LSMOD=nvidia MOCK_NVIDIA_SMI=0 fact_nvidia_ok)"
check "nouveau loaded" no "$(MOCK_LSMOD=nouveau MOCK_NVIDIA_SMI=0 fact_nvidia_ok)"

check "Fraxinus not installed by the script" no "$(fact_installed 22.04)"
state_set installed 20.04
check "Installed on 20.04 is not installed on 22.04" no "$(fact_installed 22.04)"
state_set installed 22.04
check "Installed, but Fraxinus removed since" no "$(HOME="$TMP/home" fact_installed 22.04)"
mkdir -p "$TMP/home/Fraxinus/Fraxinus/bin"
mock_fraxinus="$TMP/home/Fraxinus/Fraxinus/bin/Fraxinus"
touch "$mock_fraxinus" && chmod +x "$mock_fraxinus"
check "Installed, also when verify_fraxinus finds a problem" yes "$(HOME="$TMP/home" fact_installed 22.04)"
rm -rf "$STATE_DIR"

# next_round: stops a run that makes no progress
rounds() {   # rounds <phase or "progress"> ...: the phase where next_round stops, or "ok"
    ROUND_LAST="" ROUND_REPEATS=0 ROUNDS=0
    local phase
    for phase in "$@"; do
        if [ "$phase" = progress ]; then progress_made; continue; fi
        next_round "$phase" || { echo "$phase"; return; }
    done
    echo ok
}
check "Two different steps" ok "$(rounds prepare release-upgrade)"
check "The same step twice" ok "$(rounds release-upgrade release-upgrade)"
check "The same step a third time" release-upgrade "$(rounds release-upgrade release-upgrade release-upgrade)"
check "The same step again after progress" ok \
    "$(rounds release-upgrade progress release-upgrade progress release-upgrade)"
many_rounds=()
for _ in $(seq 13); do many_rounds+=(release-upgrade progress); done
check "Too many steps, even with progress" release-upgrade "$(rounds "${many_rounds[@]}")"

# do-release-upgrade's own /boot number
mkdir -p "$DIST_UPGRADE_LOGS"
echo "2026-12-01 10:00:00,000 ERROR Not enough free disk space" > "$DIST_UPGRADE_LOGS/main.log"
echo "The upgrade needs a total of 1330 M free space on disk '/boot'. Please free at least an additional 640 M of disk space on '/boot'." >> "$DIST_UPGRADE_LOGS/main.log"
check "/boot space asked by do-release-upgrade" 1350 "$(boot_mb_asked_by_upgrader)"
echo "The upgrade needs a total of 1.4 G free space on disk '/boot'." > "$DIST_UPGRADE_LOGS/screenlog.0"
check "/boot space in G" 1420 "$(boot_mb_asked_by_upgrader)"
rm -rf "$DIST_UPGRADE_LOGS"
check "No /boot complaint" "" "$(boot_mb_asked_by_upgrader)"

echo "$((TESTS - FAILURES)) of $TESTS tests passed."
[ "$FAILURES" = 0 ]
