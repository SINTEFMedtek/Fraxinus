#!/usr/bin/env bash
# Upgrades a Fraxinus laptop from Ubuntu 20.04 to 22.04 and installs Fraxinus.
#
# Run this line in a terminal, and the same line again after every restart:
#
#   bash <(wget -qO- https://custusx.pages.sintef.no/fraxinus/upgrade.sh)
#
# Each run finds out how far the laptop has come and does the next step:
#
#   prepare          20.04: install all updates, make room in /boot
#   release-upgrade  20.04: upgrade to Ubuntu 22.04 (do-release-upgrade)
#   driver           22.04: make the NVIDIA graphics driver work
#   install          22.04: install Fraxinus with installFraxinus.sh
#   done
#
# With Secure Boot on, the graphics driver only loads after its key has been
# accepted on the blue "MOK management" screen at startup. Before any of the
# steps above, the script checks this key and walks the user through it.
#
# It is safe to run again at any time, also after a failed or stopped run.
# Logs: ~/Fraxinus/upgrade_logs/

set -uo pipefail   # Not -e: every step checks its result and explains failures

CONTACT="erlend.hofstad@sintef.no"
RUN_LINE='bash <(wget -qO- https://custusx.pages.sintef.no/fraxinus/upgrade.sh)'
INSTALLER_URL="https://gitlab.sintef.no/custusx/fraxinus/-/releases/permalink/latest/downloads/installFraxinus.sh"
MOK_KEY="${MOK_KEY:-/var/lib/shim-signed/mok/MOK.der}"
INITRAMFS_CONF="${INITRAMFS_CONF:-/etc/initramfs-tools/initramfs.conf}"
DIST_UPGRADE_LOGS="${DIST_UPGRADE_LOGS:-/var/log/dist-upgrade}"   # do-release-upgrade's logs
LOG_DIR="$HOME/Fraxinus/upgrade_logs"
STATE_DIR="${STATE_DIR:-$LOG_DIR/state}"
ROOT_MIN_FREE_GB=15     # The release upgrade, Fraxinus and its AI models
BOOT_MARGIN_MB=100

# ---------------------------------------------------------------------------
# Output
# ---------------------------------------------------------------------------
say() { printf '%s\n' "$@"; }

title() {
    say "" "=== $* ===" ""
}

box() {
    local line
    say "" "################################################################################"
    say "#"
    for line in "$@"; do
        say "#   $line"
    done
    say "#"
    say "################################################################################" ""
}

press_enter() {
    read -r -p "${1:-Press Enter to continue.} " _ || true
}

long_step_warning() {
    say "This can take ${1:-15 minutes or more}, sometimes with no new text on the screen."
    say "Do not close this window and do not turn off the computer until it is finished."
}

FINISHED=0

finish() {
    FINISHED=1
    say "" "Log file: $LOG"
    exit "${1:-0}"
}

fail() {
    box "Something went wrong:" "" "$@" "" \
        "Send the log file to $CONTACT" \
        "Log file: $LOG"
    FINISHED=1
    exit 1
}

next_restart() {
    box "NEXT STEP:" "" \
        "1. Restart the computer." \
        "2. When it has started again, open Terminal (Ctrl+Alt+T)." \
        "3. Run the same line again:" \
        "" \
        "   $RUN_LINE"
}

on_exit() {
    local code=$?
    if [ "$FINISHED" != 1 ]; then
        say "" "The script stopped before it was finished (exit code $code)."
        say "It is safe to run the same line again:" "  $RUN_LINE"
        say "If it stops again, send the log file to $CONTACT"
        say "Log file: ${LOG:-none}"
    fi
    [ -n "${KEEPALIVE_PID:-}" ] && kill "$KEEPALIVE_PID" 2>/dev/null
    [ -n "${INHIBIT_PID:-}" ] && kill "$INHIBIT_PID" 2>/dev/null
}

# ---------------------------------------------------------------------------
# System helpers
# ---------------------------------------------------------------------------
apt_get() {
    # No debconf dialogs or conffile questions that could wait unseen
    sudo env DEBIAN_FRONTEND=noninteractive NEEDRESTART_MODE=a apt-get -y \
        -o Dpkg::Options::=--force-confold -o Dpkg::Options::=--force-confdef \
        -o DPkg::Lock::Timeout=900 "$@"
}

# Keep the laptop from sleeping while the script runs, e.g. when the lid is
# closed. Skipped if logind doesn't allow it.
keep_awake() {
    local what
    command -v systemd-inhibit > /dev/null || return 0
    for what in sleep:idle:handle-lid-switch sleep; do
        if systemd-inhibit --what="$what" --who=Fraxinus --why="Upgrading" true 2>/dev/null; then
            systemd-inhibit --what="$what" --who=Fraxinus --why="Upgrading" sleep infinity &
            INHIBIT_PID=$!
            return 0
        fi
    done
}

boot_id() { cat /proc/sys/kernel/random/boot_id 2>/dev/null || echo unknown; }

state_get() { cat "$STATE_DIR/$1" 2>/dev/null || true; }
state_set() { mkdir -p "$STATE_DIR" && printf '%s\n' "$2" > "$STATE_DIR/$1"; }
state_clear() { rm -f "$STATE_DIR/$1"; }

free_mb() { df -Pm "$1" 2>/dev/null | awk 'NR == 2 {print $4}'; }

# ---------------------------------------------------------------------------
# Facts about the laptop. Each is a small function, so the tests can give
# them mocked lsb_release, mokutil, ... output.
# ---------------------------------------------------------------------------
fact_ubuntu_version() { lsb_release -rs 2>/dev/null || echo unknown; }

# enabled | disabled
fact_secure_boot() {
    if [ ! -d "${EFI_DIR:-/sys/firmware/efi}" ]; then
        echo disabled   # Legacy BIOS start: no Secure Boot
        return
    fi
    if mokutil --sb-state 2>/dev/null | grep -q "SecureBoot enabled"; then
        echo enabled
    else
        echo disabled
    fi
}

# none: nothing to enroll (no DKMS modules, or no key) | enrolled | pending
# (waiting for the blue screen at the next start) | missing
fact_mok() {
    local test_key
    if [ ! -f "$MOK_KEY" ] || [ -z "$(dkms status 2>/dev/null)" ]; then
        echo none
        return
    fi
    test_key=$(mokutil --test-key "$MOK_KEY" 2>&1)
    case "$test_key" in
        *"already enrolled"*) echo enrolled ;;
        *"enrollment request"*) echo pending ;;
        *)
            if mokutil --list-new 2>/dev/null | grep -qi "key"; then
                echo pending
            else
                echo missing
            fi
            ;;
    esac
}

fact_nvidia_gpu() {
    if lspci 2>/dev/null | grep -Ei 'vga|3d|display' | grep -qi nvidia; then echo yes; else echo no; fi
}

fact_nvidia_ok() {
    if lsmod 2>/dev/null | grep -q '^nvidia ' && nvidia-smi > /dev/null 2>&1; then echo yes; else echo no; fi
}

fact_reboot_required() {
    if [ -f /var/run/reboot-required ]; then echo yes; else echo no; fi
}

fact_prepared() {
    if [ -n "$(state_get prepared)" ] && grep -q '^COMPRESS=xz' "$INITRAMFS_CONF" 2>/dev/null; then
        echo yes
    else
        echo no
    fi
}

# yes when this script installed Fraxinus on the Ubuntu version running now,
# and it is still there. Not verify_fraxinus: installing again doesn't fix
# what it finds, it would only download several GB again.
fact_installed() {
    if [ "$(state_get installed)" = "$1" ] && [ -x "$HOME/Fraxinus/Fraxinus/bin/Fraxinus" ]; then echo yes; else echo no; fi
}

gather_facts() {
    F_VERSION=$(fact_ubuntu_version)
    F_SB=$(fact_secure_boot)
    F_MOK=none
    [ "$F_SB" = enabled ] && F_MOK=$(fact_mok)
    F_IMPORT_BOOT=$(state_get mok_import_boot)
    F_BOOT_ID=$(boot_id)
    F_PREPARED=$(fact_prepared)
    F_REBOOT=$(fact_reboot_required)
    F_GPU=$(fact_nvidia_gpu)
    F_DRIVER_OK=no
    [ "$F_GPU" = yes ] && F_DRIVER_OK=$(fact_nvidia_ok)
    F_INSTALLED=$(fact_installed "$F_VERSION")
}

# The next phase, from the F_* facts only (no commands: unit-tested)
decide_phase() {
    case "$F_VERSION" in
        20.04 | 22.04 | 24.04) ;;
        *) echo unsupported; return ;;
    esac
    # The graphics driver key comes first: never move on while it is waiting
    if [ "$F_SB" = enabled ]; then
        case "$F_MOK" in
            pending) echo mok-reboot; return ;;
            missing)
                if [ -n "$F_IMPORT_BOOT" ] && [ "$F_IMPORT_BOOT" != "$F_BOOT_ID" ]; then
                    echo mok-missed
                else
                    echo mok-import
                fi
                return
                ;;
        esac
    fi
    if [ "$F_VERSION" = 20.04 ]; then
        if [ "$F_PREPARED" != yes ]; then
            echo prepare
        elif [ "$F_REBOOT" = yes ]; then
            echo reboot
        else
            echo release-upgrade
        fi
        return
    fi
    if [ "$F_GPU" = yes ] && [ "$F_DRIVER_OK" != yes ]; then
        echo driver
    elif [ "$F_INSTALLED" != yes ]; then
        echo install
    else
        echo "done"
    fi
}

# ---------------------------------------------------------------------------
# Checks on every run
# ---------------------------------------------------------------------------
# Tries a few times: on 20.04 the first lookup of a new host name can fail
# at once, and wget doesn't retry a failed lookup. Errors go to the log only.
can_reach() {
    local url=$1 host attempt
    host=${url#*://}; host=${host%%/*}
    for attempt in 1 2 3; do
        wget -nv --spider --timeout=20 --tries=2 "$url" >> "$LOG" 2>&1 && return 0
        say "Could not reach $url (attempt $attempt): $(getent hosts "$host" || echo "the name $host was not found")" >> "$LOG"
        [ "$attempt" -lt 3 ] && sleep 5
    done
    return 1
}

preflight() {
    title "Checking the computer"

    if ! can_reach http://archive.ubuntu.com/ubuntu/ || ! can_reach https://gitlab.sintef.no/; then
        fail "The computer cannot reach the internet." \
            "Connect it to the internet (a cable is best) and run the same line again."
    fi
    say "Internet: OK"

    local supply type found_mains=0 on_mains=0
    for supply in /sys/class/power_supply/*; do
        type=$(cat "$supply/type" 2>/dev/null) || continue
        [ "$type" = Mains ] || continue
        found_mains=1
        [ "$(cat "$supply/online" 2>/dev/null)" = 1 ] && on_mains=1
    done
    if [ "$found_mains" = 1 ] && [ "$on_mains" = 0 ]; then
        say "" "WARNING: The power cable is not connected."
        say "The computer must not run out of power during the upgrade."
        press_enter "Connect the power cable, then press Enter."
    else
        say "Power: OK"
    fi

    wait_for_package_manager

    if [ -d /sys/firmware/efi ] && ! command -v mokutil > /dev/null; then
        apt_get install mokutil || fail "Could not install mokutil (needed to check Secure Boot)."
    fi

    if [ -n "$(sudo dpkg --audit 2>/dev/null)" ] || [ -n "$(ls -A /var/lib/dpkg/updates 2>/dev/null)" ]; then
        say "" "An earlier installation of updates was stopped before it was finished. Finishing it now."
        long_step_warning "a few minutes"
        sudo env DEBIAN_FRONTEND=noninteractive dpkg --force-confold --force-confdef --configure -a \
            || fail "Could not finish the earlier installation of updates."
        apt_get --fix-broken install || fail "Could not repair the installed packages."
    fi
    say "Software packages: OK"
}

# Right after a start, Ubuntu often installs updates in the background
wait_for_package_manager() {
    local i locks=(/var/lib/dpkg/lock-frontend /var/lib/dpkg/lock /var/lib/apt/lists/lock)
    for ((i = 0; i < 60; i++)); do
        if ! sudo fuser "${locks[@]}" > /dev/null 2>&1; then
            return 0
        fi
        [ "$i" = 0 ] && say "Ubuntu is installing updates in the background. Waiting for it to finish (up to 15 minutes)..."
        sleep 15
    done
    say "" "Ubuntu has been busy with updates for 15 minutes. Restart the computer to stop this."
    next_restart
    finish 0
}

# ---------------------------------------------------------------------------
# Phases
# A phase returns 0 to go on to the next phase in this run. When the user must
# do something first (e.g. restart), it prints what and calls finish.
# ---------------------------------------------------------------------------
phase_unsupported() {
    fail "This computer runs Ubuntu $F_VERSION." \
        "This script only works on Ubuntu 20.04, 22.04 and 24.04."
}

phase_prepare() {
    title "Step 1 of 4: Installing updates for Ubuntu 20.04"
    long_step_warning
    apt_get update || fail "Could not get the list of updates."
    apt_get full-upgrade || fail "Could not install the updates."
    apt_get install update-manager-core mokutil || fail "Could not install the upgrade tools."
    make_room_in_boot
    allow_lts_upgrade
    state_set prepared "$(date -Is)"
    say "" "Updates for Ubuntu 20.04: done."
}

# /boot is often a small partition, and do-release-upgrade stops when it has
# too little free space there
make_room_in_boot() {
    say "" "Making room for the upgrade in /boot..."
    apt_get autoremove --purge || fail "Could not remove old software."
    sudo rm -f /boot/*.old-dkms
    # xz makes the startup files (initramfs) in /boot much smaller
    if ! grep -q '^COMPRESS=xz' "$INITRAMFS_CONF"; then
        if grep -q '^#\?\s*COMPRESS=' "$INITRAMFS_CONF"; then
            sudo sed -i 's/^#\?\s*COMPRESS=.*/COMPRESS=xz/' "$INITRAMFS_CONF"
        else
            echo 'COMPRESS=xz' | sudo tee -a "$INITRAMFS_CONF" > /dev/null
        fi
        grep -q '^COMPRESS=xz' "$INITRAMFS_CONF" || fail "Could not change $INITRAMFS_CONF"
    fi
    sudo update-initramfs -u -k all || fail "Could not compress the startup files in /boot."

    if ! boot_has_room; then
        remove_old_kernels
        if ! boot_has_room && ! running_kernel_is_newest; then
            phase_reboot "The computer must restart before old Linux kernels can be removed to make room in /boot."
        fi
        boot_has_room || fail "There is not enough free space in /boot for the upgrade:" \
            "$(boot_space_text)" \
            "Do not start the upgrade yourself."
    fi
    say "Free space in /boot: OK ($(boot_space_text))"
}

# do-release-upgrade's own check can't be run on its own. Before it has run,
# estimate: room for new kernels and initramfs files next to the current
# ones. After it has stopped for lack of space, use the number it asked for.
boot_needed_mb() {
    local kernel initrd estimate learned
    kernel=$(find /boot -maxdepth 1 -name 'vmlinuz-*' -printf '%s\n' 2>/dev/null | sort -n | tail -1)
    initrd=$(find /boot -maxdepth 1 -name 'initrd.img-*' -printf '%s\n' 2>/dev/null | sort -n | tail -1)
    estimate=$(( (3 * (${kernel:-0} + ${initrd:-0})) / 1048576 + BOOT_MARGIN_MB ))
    learned=$(state_get boot_needed_mb)
    if [ -n "$learned" ] && [ "$learned" -gt "$estimate" ]; then echo "$learned"; else echo "$estimate"; fi
}

# "The upgrade needs a total of 1330 M free space on disk '/boot'." -> 1330
boot_mb_asked_by_upgrader() {
    sudo sh -c 'cat "$1"/*.log "$1"/screenlog.0' sh "$DIST_UPGRADE_LOGS" 2>/dev/null \
        | grep -o "needs a total of [0-9.,]* \?[kMG]B\? free space on disk '/boot'" | tail -1 \
        | awk '{n = $5; gsub(",", "", n); u = $6; if (u ~ /^G/) n *= 1000; else if (u ~ /^k/) n /= 1000; if (n > 0) printf "%d\n", n + 20}'
}
boot_has_room() { [ "$(free_mb /boot)" -ge "$(boot_needed_mb)" ]; }
boot_space_text() { echo "free $(free_mb /boot) MB, needed about $(boot_needed_mb) MB"; }

running_kernel_is_newest() {
    local newest
    newest=$(find /boot -maxdepth 1 -name 'vmlinuz-*' -printf '%f\n' | sed 's/^vmlinuz-//' | sort -V | tail -1)
    [ "$(uname -r)" = "$newest" ]
}

# Keep only the running kernel, and only when it is the newest one
remove_old_kernels() {
    local running old
    running=$(uname -r)
    running_kernel_is_newest || return 0
    old=$(dpkg-query -W -f='${Package} ${Status}\n' 'linux-image-[0-9]*' 'linux-modules-[0-9]*' 'linux-modules-extra-[0-9]*' 'linux-headers-[0-9]*' 2>/dev/null \
        | awk '/install ok installed/ {print $1}' | grep -v -- "$running" | grep -v -- "${running%-generic}\$" || true)
    [ -n "$old" ] || return 0
    say "Removing old Linux kernels to make room: $(echo "$old" | tr '\n' ' ')"
    # shellcheck disable=SC2086  # one package per word
    apt_get purge $old || fail "Could not remove the old Linux kernels."
}

allow_lts_upgrade() {
    local conf=/etc/update-manager/release-upgrades
    if [ -f "$conf" ] && ! grep -q '^Prompt=lts' "$conf"; then
        sudo sed -i 's/^Prompt=.*/Prompt=lts/' "$conf"
    fi
}

phase_reboot() {
    say "" "${1:-The computer must restart to finish installing the updates.}"
    next_restart
    press_enter "Save your work in other programs, then press Enter to restart now."
    sudo systemctl reboot
    finish 0
}

phase_release_upgrade() {
    title "Step 2 of 4: Upgrading to Ubuntu 22.04"

    apt_get update || fail "Could not get the list of updates."
    if apt-get -s full-upgrade 2>/dev/null | grep -q '^Inst '; then
        say "Installing new updates for Ubuntu 20.04 first."
        long_step_warning
        apt_get full-upgrade || fail "Could not install the updates."
        progress_made
        return 0   # They may need a restart first
    fi

    local free_root_gb
    free_root_gb=$(( $(free_mb /) / 1024 ))
    if [ "$free_root_gb" -lt "$ROOT_MIN_FREE_GB" ]; then
        fail "There is not enough free space on the disk: $free_root_gb GB free, $ROOT_MIN_FREE_GB GB needed." \
            "Move large files (for example old patient data) to an external disk, then run the same line again."
    fi
    boot_has_room || make_room_in_boot
    allow_lts_upgrade

    if ! do-release-upgrade --check-dist-upgrade-only 2>&1 | grep -q "22.04"; then
        fail "Ubuntu did not offer the upgrade to 22.04."
    fi

    box "THE UPGRADE TO UBUNTU 22.04 STARTS NOW. It takes 1 to 2 hours." \
        "" \
        "It stops a few times to ask a question. Answer like this:" \
        "" \
        "  Question                                      Your answer" \
        "  --------------------------------------------  -------------------------" \
        "  Questions that end with  Continue [yN]        type  y  and press Enter" \
        "  Restart services during package upgrades?     choose  Yes" \
        "  Configuration file                            press Enter (= N, keep" \
        "    '/etc/initramfs-tools/initramfs.conf'         your version). Important!" \
        "  Other questions about configuration files     press Enter" \
        "  Restart required ... at the end               type  y  and press Enter" \
        "" \
        "Do not close this window and do not turn off the computer." \
        "Look at the screen now and then: it may be waiting for an answer." \
        "" \
        "When the computer has restarted, open Terminal (Ctrl+Alt+T) and" \
        "run the same line again:  $RUN_LINE"
    say "Tip: take a photo of this table with your phone."
    press_enter "Press Enter to start the upgrade."

    # On the terminal itself: do-release-upgrade asks its questions there. It
    # writes its own logs to /var/log/dist-upgrade/, copied to our log folder.
    sudo do-release-upgrade >&3 2>&4
    sudo cp -r "$DIST_UPGRADE_LOGS" "$LOG_DIR/dist-upgrade_$(date +%Y-%m-%d_%H%M%S)" 2>/dev/null \
        && sudo chown -R "$(id -u):$(id -g)" "$LOG_DIR"

    if [ "$(fact_ubuntu_version)" = 22.04 ]; then
        phase_reboot "The upgrade to Ubuntu 22.04 is done. The computer must restart to finish it."
    fi
    local asked
    asked=$(boot_mb_asked_by_upgrader)
    if [ -n "$asked" ]; then
        say "" "The upgrade stopped before it changed anything: it needs more free space in /boot."
        state_set boot_needed_mb "$asked"
        make_room_in_boot   # Stops with a message if it can't make enough room
        say "There is enough room in /boot now. Starting the upgrade again."
        progress_made
        return 0
    fi
    fail "The upgrade to Ubuntu 22.04 did not finish." \
        "If you answered N to a question by mistake, run the same line again."
}

phase_mok_import() {
    title "The graphics driver needs a key"
    say "With Secure Boot on, the NVIDIA graphics driver only works after its key"
    say "has been accepted in a blue screen when the computer starts."
    say "Now you make a one-time password for this. You need it once, at the next start."
    box "Make a one-time password:" \
        "" \
        "  - Use only digits (0-9), at least 8 of them, for example 12345678." \
        "    The blue screen does not understand other keys correctly." \
        "  - Write the password down on paper now." \
        "  - You type it twice. Nothing is shown on the screen while you type."
    press_enter "Press Enter when you are ready."
    local attempt
    for attempt in 1 2 3; do
        if sudo mokutil --import "$MOK_KEY" >&3 2>&4; then
            state_set mok_import_boot "$(boot_id)"
            return 0
        fi
        [ "$attempt" -lt 3 ] && say "That did not work (the two passwords must be the same). Try again."
    done
    fail "Could not make the one-time password for the graphics driver key."
}

phase_mok_missed() {
    box "The key for the graphics driver was not accepted at the last start." \
        "This happens when the blue screen is missed: it only waits a few seconds." \
        "" \
        "No problem: we do it again now."
    state_clear mok_import_boot
    phase_mok_import
}

phase_mok_reboot() {
    if [ -n "$F_IMPORT_BOOT" ] && [ "$F_IMPORT_BOOT" != "$F_BOOT_ID" ]; then
        say "" "The blue screen was missed at the last start. Try again now."
    fi
    box "IMPORTANT: A BLUE SCREEN COMES WHEN THE COMPUTER STARTS" \
        "" \
        "It says 'Perform MOK management'. It waits only about 10 seconds," \
        "so watch the screen. The mouse does not work: use the arrow keys and Enter." \
        "" \
        "  1. Press any key when the blue screen comes" \
        "  2. Choose  Enroll MOK      and press Enter" \
        "  3. Choose  Continue        and press Enter" \
        "  4. Choose  Yes             and press Enter" \
        "  5. Type the one-time password (digits) and press Enter" \
        "  6. Choose  Reboot          and press Enter" \
        "" \
        "If you miss it, the computer starts as usual. Then run the same line" \
        "again, and it shows you this once more." \
        "" \
        "Take a photo of this box with your phone now."
    press_enter "Press Enter to restart the computer now."
    say "After the restart, open Terminal (Ctrl+Alt+T) and run the same line again:" "  $RUN_LINE"
    sudo systemctl reboot
    finish 0
}

phase_driver() {
    title "Step 3 of 4: The NVIDIA graphics driver"
    local installed_in
    installed_in=$(state_get driver_install_boot)

    if [ "$installed_in" = "$(boot_id)" ]; then
        # Installed in this run, and the key (if any) is accepted
        phase_reboot "The computer must restart to start the graphics driver."
    fi
    if [ -n "$installed_in" ]; then
        # Installed, the computer has restarted since, and it still doesn't load
        say "Information for support:"
        { lspci | grep -Ei 'vga|3d|display'; dkms status; mokutil --sb-state;
          [ -f "$MOK_KEY" ] && mokutil --test-key "$MOK_KEY";
          nvidia-smi; sudo dmesg | grep -iE 'nvidia|nouveau|module verification' | tail -30; } 2>&1
        state_clear driver_install_boot   # Running the line again tries once more
        fail "The NVIDIA graphics driver is installed, but it does not start." \
            "Fraxinus needs it, so it is not installed yet."
    fi

    long_step_warning "10 minutes or more"
    apt_get install ubuntu-drivers-common || fail "Could not install the driver tools."
    sudo env DEBIAN_FRONTEND=noninteractive ubuntu-drivers autoinstall \
        || fail "Could not install the NVIDIA graphics driver."
    sudo dkms autoinstall > /dev/null 2>&1 || true   # The module for the running kernel
    state_set driver_install_boot "$(boot_id)"

    if sudo modprobe nvidia 2>/dev/null && [ "$(fact_nvidia_ok)" = yes ]; then
        state_clear driver_install_boot
        say "The graphics driver works."
    fi
    # Otherwise the next round accepts the key (if needed) and then restarts
}

phase_install() {
    title "Step 4 of 4: Installing Fraxinus"
    long_step_warning "30 minutes or more (it downloads several GB)"
    # The installer's apt-get calls ask for nothing, but older released
    # versions of it don't install libmd4c0 yet
    apt_get install libmd4c0 wget || fail "Could not install the packages Fraxinus needs."

    local dir="$LOG_DIR/installer"
    rm -rf "$dir"
    mkdir -p "$dir" || fail "Could not make the folder $dir."
    wget -q -O "$dir/installFraxinus.sh" "$INSTALLER_URL" \
        || fail "Could not download the Fraxinus installer from $INSTALLER_URL"
    (cd "$dir" && bash ./installFraxinus.sh) \
        || fail "The Fraxinus installer stopped with an error (see the text above)."
    rm -rf "$dir"

    state_set installed "$F_VERSION"
    verify_fraxinus || fail "Fraxinus was installed, but the check after it found a problem (see above)." \
        "Fraxinus may not start. Running the line again does not install it again."
}

# Every library Fraxinus needs is found, and the desktop shortcut exists
verify_fraxinus() {
    local install_dir="$HOME/Fraxinus/Fraxinus" library_path missing desktop
    [ -x "$install_dir/bin/Fraxinus" ] || { say "Fraxinus is not installed in $install_dir."; return 1; }
    library_path=$(find "$install_dir" -type f -name '*.so*' -printf '%h\n' | sort -u | paste -sd:)
    missing=$( { echo "$install_dir/bin/Fraxinus"; find "$install_dir" -type f -name '*.so*'; } | while read -r file; do
        LD_LIBRARY_PATH="$library_path" ldd "$file" 2>/dev/null | awk '/=> not found/ {print $1}'
    done | sort -u)
    if [ -n "$missing" ]; then
        say "These libraries that Fraxinus needs are missing:" "$missing"
        return 1
    fi
    desktop=$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")
    [ -f "$desktop/Fraxinus.desktop" ] || { say "The desktop shortcut $desktop/Fraxinus.desktop is missing."; return 1; }
    say "All libraries Fraxinus needs were found, and the desktop shortcut is there."
}

phase_done() {
    box "DONE. Fraxinus is installed on Ubuntu $F_VERSION." \
        "" \
        "Start Fraxinus by double-clicking the Fraxinus icon on the desktop." \
        "" \
        "Later, Ubuntu may offer to upgrade to Ubuntu 24.04. Say NO to this," \
        "and contact $CONTACT first."
    finish 0
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
# Stops a run that makes no progress: the same step a third time in a row
# (unless the step called progress_made), or more than MAX_ROUNDS steps
ROUND_LAST=""
ROUND_REPEATS=0
ROUNDS=0
MAX_ROUNDS=12
next_round() {
    ROUNDS=$((ROUNDS + 1))
    if [ "$1" = "$ROUND_LAST" ]; then ROUND_REPEATS=$((ROUND_REPEATS + 1)); else ROUND_REPEATS=0; fi
    ROUND_LAST=$1
    [ "$ROUND_REPEATS" -lt 2 ] && [ "$ROUNDS" -le "$MAX_ROUNDS" ]
}
progress_made() { ROUND_LAST=""; }

setup_logging() {
    mkdir -p "$LOG_DIR" || { echo "Could not make the folder $LOG_DIR"; exit 1; }
    LOG="$LOG_DIR/upgrade_$(date +%Y-%m-%d_%H%M%S).log"
    exec 3>&1 4>&2                  # The terminal itself, for questions
    exec > >(tee -a "$LOG") 2>&1
}

main() {
    if [ "$(id -u)" = 0 ]; then
        echo "Run the line without 'sudo' in front:"
        echo "  $RUN_LINE"
        exit 1
    fi
    # "wget ... | bash" would make the script read the user's answers from wget
    [ -t 0 ] || exec < /dev/tty

    setup_logging
    trap on_exit EXIT
    say "Fraxinus upgrade script. Log file: $LOG"
    say "" "The script needs your password (the one you log in with)."
    say "When you type it, nothing is shown on the screen. Type it and press Enter."
    sudo -v || fail "The password was not accepted."
    while kill -0 $$ 2>/dev/null; do sudo -n true 2>/dev/null; sleep 50; done &
    KEEPALIVE_PID=$!

    keep_awake
    preflight

    local phase
    while true; do
        gather_facts
        phase=$(decide_phase)
        [ "$F_MOK" = enrolled ] && state_clear mok_import_boot
        [ "$F_DRIVER_OK" = yes ] && state_clear driver_install_boot
        say "" "Ubuntu $F_VERSION, Secure Boot $F_SB, driver key $F_MOK, NVIDIA GPU $F_GPU," \
            "driver works $F_DRIVER_OK, prepared $F_PREPARED, Fraxinus installed $F_INSTALLED -> $phase" >> "$LOG"
        next_round "$phase" || fail "The script did the step '$phase' several times without success."
        case "$phase" in
            unsupported) phase_unsupported ;;
            mok-import) phase_mok_import ;;
            mok-missed) phase_mok_missed ;;
            mok-reboot) phase_mok_reboot ;;
            prepare) phase_prepare ;;
            reboot) phase_reboot ;;
            release-upgrade) phase_release_upgrade ;;
            driver) phase_driver ;;
            install) phase_install ;;
            done) phase_done ;;
        esac
    done
}

if [ -z "${FRAXINUS_UPGRADE_SOURCE_ONLY:-}" ]; then
    main "$@"
fi
