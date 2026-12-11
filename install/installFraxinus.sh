#!/bin/bash

##########################################################################################################
#
# Fraxinus install script
#
# Download this script from the releases page:
#   https://gitlab.sintef.no/custusx/fraxinus/-/releases
#
# Then run:
#   chmod +x installFraxinus.sh
#   ./installFraxinus.sh
#
# The script downloads the Fraxinus release tarball automatically.
# If the package registry requires authentication, set your GitLab token first:
#   export GITLAB_TOKEN=your_personal_access_token
#
# A user password is required for installing system packages.
#
# The script can be run again, e.g. to retry a step that failed.
#
# Optional environment variables (used by CI):
#   FRAXINUS_SKIP_MODELS=1  Don't install the AI models and their Python environments
#                           (Raidionics, TotalSegmentator)
#   FRAXINUS_SKIP_SWAP=1    Don't set up swap space
#
##########################################################################################################

set -e

# ---------------------------------------------------------------------------
# Warnings from the optional steps, repeated in the summary at the end
# ---------------------------------------------------------------------------
WARNINGS=()
add_warning() {
    echo "WARNING: $1"
    WARNINGS+=("$1")
}

# ---------------------------------------------------------------------------
# Run an optional step: a failure gives a warning in the summary instead of
# stopping the install, so it can't prevent the steps after it.
# The step runs in a subshell with errexit on. A function called as
# "step || add_warning" would instead run with errexit off, and continue
# after its first failing command.
# ---------------------------------------------------------------------------
run_optional() {
    local warning="$1"
    shift
    local result
    set +e
    ( set -e; "$@" )
    result=$?
    set -e
    if [ "$result" -ne 0 ]; then
        add_warning "$warning"
    fi
}

# ---------------------------------------------------------------------------
# Retry a download a few times before giving up -- a single transient
# network/DNS hiccup shouldn't require rerunning the whole install script.
# ---------------------------------------------------------------------------
download_with_retry() {
    local attempt
    for attempt in 1 2 3 4 5; do
        if wget "$@"; then
            return 0
        fi
        if [ "$attempt" -lt 5 ]; then
            echo "Download attempt $attempt failed, retrying in 5s..."
            sleep 5
        fi
    done
    return 1
}

# ---------------------------------------------------------------------------
# Version — set by CI for each release; empty when run from a local checkout
# ---------------------------------------------------------------------------
FRAXINUS_VERSION=""

# GitLab project API base for package downloads
GITLAB_PROJECT_URL="https://gitlab.sintef.no/api/v4/projects/custusx%2Ffraxinus"

# ---------------------------------------------------------------------------
# Detect Ubuntu version
# ---------------------------------------------------------------------------
UBUNTU_VERSION=$(lsb_release -rs 2>/dev/null || echo "unknown")
echo "Detected Ubuntu version: $UBUNTU_VERSION"

# Ubuntu 22.04+ ships a suitable Python natively. 20.04 is no longer supported:
# its python3 (3.8) is too old, and the deadsnakes PPA no longer publishes the
# python3.10 we used to install from there.
case "$UBUNTU_VERSION" in
    20.04)
        echo "ERROR: Ubuntu 20.04 is no longer supported. Please use Ubuntu 22.04 or 24.04."
        exit 1
        ;;
    22.04) OS="Ubuntu2204" ;;
    24.04) OS="Ubuntu2404" ;;
    *)
        echo "ERROR: Unsupported Ubuntu version: $UBUNTU_VERSION"
        echo "Supported versions: 22.04, 24.04"
        exit 1
        ;;
esac
PYTHON_CMD="python3"

# ---------------------------------------------------------------------------
# Install system packages
#
# libglew-dev: Fraxinus deliberately does not bundle GLEW into the release
# package (see gp_resolved_file_type_override() in CMake/cxInstallUtilities.cmake)
# since it must match the system's own OpenGL/driver stack, so it has to come
# from the system instead.
#
# libpcre2-16-0, libdouble-conversion3, libmd4c0 and libxkbcommon-x11-0: the
# package bundles Ubuntu's own Qt libraries, but not the libraries they
# depend on from Ubuntu's library folder (CMake treats those as system
# libraries). An Ubuntu desktop has most of them, but not these, which only
# Qt uses (libxkbcommon-x11-0: the Qt xcb platform plugin). Without libmd4c0
# Fraxinus doesn't start on Ubuntu 22.04 and 24.04. The check
# after the unpacking below lists any other that is missing.
# ---------------------------------------------------------------------------
sudo apt-get -y update
sudo apt-get -y install libglew-dev libpcre2-16-0 libdouble-conversion3 libmd4c0 libxkbcommon-x11-0 git wget unzip

sudo apt-get -y install python3-venv

# ---------------------------------------------------------------------------
# Give the current user access to the NDI tracking system's USB serial port
# (no driver is needed on Ubuntu, only the group membership). Takes effect
# after logging out and back in.
# ---------------------------------------------------------------------------
sudo usermod -a --groups uucp,dialout "$(whoami)"

# ---------------------------------------------------------------------------
# Find or download the Fraxinus release tarball
# ---------------------------------------------------------------------------
if [ -n "$FRAXINUS_VERSION" ]; then
    TARBALL="Fraxinus-${OS}-${FRAXINUS_VERSION}.tar.gz"
    DOWNLOAD_URL="${GITLAB_PROJECT_URL}/packages/generic/Fraxinus/${FRAXINUS_VERSION}/${TARBALL}"

    echo "Downloading Fraxinus ${FRAXINUS_VERSION} for Ubuntu ${UBUNTU_VERSION}..."
    WGET_ARGS=()
    if [ -n "$GITLAB_TOKEN" ]; then
        WGET_ARGS+=(--header "PRIVATE-TOKEN: $GITLAB_TOKEN")
    fi
    if ! download_with_retry "${WGET_ARGS[@]}" -O "$TARBALL" "$DOWNLOAD_URL"; then
        echo ""
        echo "ERROR: Download failed. URL: $DOWNLOAD_URL"
        if [ -z "$GITLAB_TOKEN" ]; then
            echo "If the package registry requires authentication, set your token first:"
            echo "  export GITLAB_TOKEN=your_personal_access_token"
            echo "  ./installFraxinus.sh"
        fi
        rm -f "$TARBALL"
        exit 1
    fi
else
    # Local dev/CI builds encode the OS as e.g. "_Ubuntu22.04"; pick the newest
    # one built for this Ubuntu version, since a build for another version
    # installs fine but fails at runtime with missing .so errors.
    TARBALL=$(ls -t Fraxinus*.tar.gz 2>/dev/null | grep -F -e "$OS" -e "Ubuntu${UBUNTU_VERSION}" | head -1)
    if [ -z "$TARBALL" ]; then
        if ls Fraxinus*.tar.gz >/dev/null 2>&1; then
            echo "ERROR: No Fraxinus*.tar.gz here was built for Ubuntu $UBUNTU_VERSION."
            echo "Remove it and place a Fraxinus*${OS}*.tar.gz build here instead, then re-run."
        else
            echo "ERROR: No Fraxinus*.tar.gz found in the current directory."
            echo "Download the versioned installer from the releases page:"
            echo "  https://gitlab.sintef.no/custusx/fraxinus/-/releases"
        fi
        exit 1
    fi
    echo "Using local tarball: $TARBALL"
fi

# ---------------------------------------------------------------------------
# Unpack to ~/Fraxinus/Fraxinus (~/Fraxinus is the shared family folder --
# venvs/models/Patients live there too, alongside FraxinusExcelsior's own
# ~/Fraxinus/FraxinusExcelsior app folder when that's installed)
# ---------------------------------------------------------------------------
if [ -d "Fraxinus_temp" ]; then
    rm -rf Fraxinus_temp
fi
mkdir Fraxinus_temp
tar -xzf "$TARBALL" -C Fraxinus_temp
# CPack's TGZ generator wraps the installed tree in a top-level directory named
# after the package (e.g. Fraxinus_26.08-rc3_Ubuntu24.04/), so the Fraxinus/
# folder isn't always directly under Fraxinus_temp/ -- search for it instead
# of assuming a fixed depth.
FRAXINUS_ROOT=$(find Fraxinus_temp -mindepth 1 -maxdepth 2 -type d -name Fraxinus | head -1)
if [ -z "$FRAXINUS_ROOT" ]; then
    echo "ERROR: Could not find a Fraxinus folder inside the extracted tarball."
    exit 1
fi
# The new version is extracted above, so it's safe to now wipe any old
# install: ~/Fraxinus/Fraxinus is pure install payload for this app (no user
# state -- venvs/models/Patients live at the ~/Fraxinus family-folder level,
# shared with FraxinusExcelsior's own ~/Fraxinus/FraxinusExcelsior, and must
# not be touched here). A full wipe of just this app's subfolder avoids stale
# files from a previous version (e.g. an old/renamed plugin .so) lingering
# and getting loaded alongside the new set.
rm -rf ~/Fraxinus/Fraxinus
mkdir -p ~/Fraxinus/Fraxinus
cp -r "$FRAXINUS_ROOT"/* ~/Fraxinus/Fraxinus/
rm -rf Fraxinus_temp

cd ~/Fraxinus/Fraxinus

# ---------------------------------------------------------------------------
# Check that every library the installed files need can be found
#
# ldd on bin/Fraxinus alone misses what the Qt plugins need, so every *.so*
# is checked. The folders of the bundled libraries are put on the library
# path, as Fraxinus has them at runtime: plugins have no RPATH to them. A
# missing library is listed in missing_libraries.txt, which CI checks, and
# the install continues.
# ---------------------------------------------------------------------------
check_bundled_libraries() {
    local install_dir="$1"
    local report="$install_dir/missing_libraries.txt"
    local library_path missing
    library_path=$(find "$install_dir" -type f -name '*.so*' -printf '%h\n' | sort -u | paste -sd:)
    missing=$( { echo "$install_dir/bin/Fraxinus"; find "$install_dir" -type f -name '*.so*'; } | while read -r file; do
        LD_LIBRARY_PATH="$library_path" ldd "$file" 2>/dev/null \
            | awk -v needed_by="${file#"$install_dir"/}" '/=> not found/ {print $1 "\t" needed_by}'
    done | sort -u)
    rm -f "$report"
    if [ -z "$missing" ]; then
        echo "All libraries Fraxinus needs were found."
        return 0
    fi
    echo "$missing" > "$report"
    echo ""
    echo "These libraries are missing, and Fraxinus or some of its parts may not start:"
    echo "$missing" | awk -F'\t' '{n[$1]++; if (n[$1] == 1) f[$1] = $2} END {for (l in n) printf "  %s (needed by %s%s)\n", l, f[l], (n[l] > 1 ? " and " (n[l] - 1) " more" : "")}' | sort
    echo "Install the Ubuntu packages that contain them, and tell the Fraxinus developers."
    echo "The full list is in $report"
    echo ""
    add_warning "Some libraries Fraxinus needs are missing, see $report"
}
check_bundled_libraries "$HOME/Fraxinus/Fraxinus"

# ---------------------------------------------------------------------------
# Install desktop launcher
#
# Before the optional steps below, so a failure in one of those (e.g. a model
# download, or the swap) can't leave Fraxinus without a shortcut.
#
# xdg-user-dirs localizes the Desktop folder's name (e.g. ~/Skrivebord on a
# Norwegian install), so ~/Desktop doesn't reliably exist -- ask xdg-user-dir
# for the real path instead of hardcoding it, falling back to ~/Desktop if
# xdg-user-dirs isn't set up at all.
# ---------------------------------------------------------------------------
DESKTOP_DIR="$(xdg-user-dir DESKTOP 2>/dev/null || true)"
if [ -z "$DESKTOP_DIR" ]; then
    DESKTOP_DIR="$HOME/Desktop"
fi

cd ~/Fraxinus/Fraxinus
if [ -f "Fraxinus.desktop" ]; then
    EXEC_PATH="$HOME/Fraxinus/Fraxinus/bin/Fraxinus"
    ICON_PATH="$HOME/Fraxinus/Fraxinus/icons/Fraxinus.png"
    sed -i "s|Path=.*|Path=$HOME/Fraxinus/Fraxinus/bin|g" Fraxinus.desktop
    sed -i "s|Exec=.*|Exec=$EXEC_PATH|g" Fraxinus.desktop
    sed -i "s|Icon=.*|Icon=$ICON_PATH|g" Fraxinus.desktop
    if [ -d "$DESKTOP_DIR" ]; then
        cp Fraxinus.desktop "$DESKTOP_DIR/"
        # chmod before gio set: GNOME's desktop trust check only takes the
        # metadata::trusted flag into account for a file that's already
        # executable, so setting it first (against a not-yet-executable
        # freshly-copied file) doesn't stick -- Nautilus then renders it as
        # an untrusted/invalid launcher (broken icon, raw filename as label).
        chmod +x "$DESKTOP_DIR/Fraxinus.desktop"
        gio set "$DESKTOP_DIR/Fraxinus.desktop" metadata::trusted true 2>/dev/null || true
    else
        echo "NOTE: no Desktop folder found at $DESKTOP_DIR -- skipping desktop launcher shortcut."
    fi
fi

# ---------------------------------------------------------------------------
# Desktop shortcut to the (shared, family-level) Patients folder
#
# Type=Application + an absolute Exec path, not Type=Link -- Ubuntu's GNOME
# Shell desktop-icons extension (which renders desktop icons, not Nautilus
# itself) rejects Type=Link entries outright ("Broken Desktop File") and also
# rejects a bare command name in Exec= (e.g. "xdg-open", relying on $PATH)
# with the same error, needing the executable's absolute path instead.
# ---------------------------------------------------------------------------
mkdir -p ~/Fraxinus/Patients
XDG_OPEN_PATH="$(command -v xdg-open || echo /usr/bin/xdg-open)"
if [ -d "$DESKTOP_DIR" ]; then
    cat > "$DESKTOP_DIR/Fraxinus_Patients.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Fraxinus Patients
Icon=folder
Exec="$XDG_OPEN_PATH" "$HOME/Fraxinus/Patients"
Terminal=false
EOF
    # chmod before gio set -- see the comment on the app shortcut above.
    chmod +x "$DESKTOP_DIR/Fraxinus_Patients.desktop"
    gio set "$DESKTOP_DIR/Fraxinus_Patients.desktop" metadata::trusted true 2>/dev/null || true
fi

# ---------------------------------------------------------------------------
# Optional steps: a failure gives a warning in the summary at the end, and the
# install continues.
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# Install Elastix (shared across the Fraxinus family, like the virtual
# environments/models below)
# ---------------------------------------------------------------------------
ELASTIX_VERSION="5.3.0"
install_elastix() {
    if command -v elastix > /dev/null 2>&1 || [ -x ~/Fraxinus/elastix/bin/elastix ]; then
        echo "Elastix is already installed, skipping."
        return 0
    fi
    echo "Installing Elastix $ELASTIX_VERSION..."
    mkdir -p ~/Fraxinus
    cd ~/Fraxinus
    # -O with the exact expected filename: without it, a retry after a
    # network blip interrupts the first attempt won't overwrite the partial
    # file wget already wrote -- wget instead saves the successful retry as
    # "...zip.1", download_with_retry reports success, and the unzip line
    # below then fails against the missing/empty original.
    download_with_retry -O "elastix-${ELASTIX_VERSION}-ubuntu.zip" "https://github.com/SuperElastix/elastix/releases/download/${ELASTIX_VERSION}/elastix-${ELASTIX_VERSION}-ubuntu.zip"
    unzip -o "elastix-${ELASTIX_VERSION}-ubuntu.zip" -d elastix
    chmod +x elastix/bin/elastix elastix/bin/transformix
    cp elastix/lib/libANNlib* elastix/bin/ 2>/dev/null || true
    rm "elastix-${ELASTIX_VERSION}-ubuntu.zip"
    # Not twice in .bashrc when the script is run again
    if ! grep -qF 'Fraxinus/elastix/bin' ~/.bashrc 2>/dev/null; then
        {
            echo ''
            echo '# Path to Elastix installation'
            echo 'export PATH=$HOME/Fraxinus/elastix/bin:$PATH'
            echo 'export LD_LIBRARY_PATH=$HOME/Fraxinus/elastix/lib:$LD_LIBRARY_PATH'
        } >> ~/.bashrc
    fi
}
run_optional "Elastix could not be installed, so the registrations that use it can't be run. Run this script again to retry." install_elastix

if [ "$FRAXINUS_SKIP_MODELS" = "1" ]; then
    echo "FRAXINUS_SKIP_MODELS=1: skipping the AI models and their Python environments."
else

# ---------------------------------------------------------------------------
# Download Raidionics AI models (shared across the Fraxinus family)
# ---------------------------------------------------------------------------
RAIDIONICS_MODELS_URL="https://github.com/raidionics/Raidionics-models/releases/download/v1.3.0-rc/"
RAIDIONICS_MODELS=(
    "Raidionics-CT_Airways-v13.zip"
    "Raidionics-CT_Lungs-v13.zip"
    "Raidionics-CT_LymphNodes-v13.zip"
    "Raidionics-CT_MediumOrgansMediastinum-v13.zip"
    "Raidionics-CT_PulmSystHeart-v13.zip"
    "Raidionics-CT_SmallOrgansMediastinum-v13.zip"
    "Raidionics-CT_Tumor-v13.zip"
)

mkdir -p ~/Fraxinus/models/raidionics_models

download_raidionics_model() {
    cd ~/Fraxinus/models/raidionics_models/
    echo "Downloading $1..."
    download_with_retry -N "${RAIDIONICS_MODELS_URL}$1"
    unzip -o "$1"
}
for MODEL in "${RAIDIONICS_MODELS[@]}"; do
    run_optional "The Raidionics model $MODEL could not be installed. Run this script again to retry." download_raidionics_model "$MODEL"
done

# ---------------------------------------------------------------------------
# Create virtual Python environments (shared across the Fraxinus family)
# ---------------------------------------------------------------------------
mkdir -p ~/Fraxinus/virtualEnvironments

create_raidionics_venv() {
    cd ~/Fraxinus/virtualEnvironments
    echo "Creating Raidionics virtual environment..."
    rm -rf raidionicsVenv
    $PYTHON_CMD -m venv raidionicsVenv
    raidionicsVenv/bin/pip install --upgrade pip
    raidionicsVenv/bin/pip install "git+https://github.com/dbouget/raidionics-rads-lib.git@v1.2.0"
}
run_optional "The Raidionics Python environment could not be installed, so the Raidionics segmentations can't be run. Run this script again to retry." create_raidionics_venv

# TotalSegmentator, with the weights for the lung tasks. The script comes from
# CustusX, so the script filters and all installers use the same versions. A
# venv that already has them is kept.
TOTALSEG_SCRIPT="$HOME/Fraxinus/Fraxinus/config/filter_scripts/cxCreateTotalSegmentatorVenv.sh"
# Exit code 3: installed, but some weights are missing. Repeated in the summary at the end
TOTALSEG_ARGS=("$HOME/Fraxinus/virtualEnvironments/TotalSegmentator/venv" total total_fast lung_vessels lung_nodules)
TOTALSEG_WARNING=""
TOTALSEG_RESULT=0
if [ ! -f "$TOTALSEG_SCRIPT" ]; then
    TOTALSEG_WARNING="TotalSegmentator is not installed: $TOTALSEG_SCRIPT is missing."
else
    bash "$TOTALSEG_SCRIPT" "${TOTALSEG_ARGS[@]}" || TOTALSEG_RESULT=$?
fi
if [ "$TOTALSEG_RESULT" -eq 3 ]; then
    TOTALSEG_WARNING="Some TotalSegmentator weights could not be downloaded (see the warnings above). The segmentation filters then need internet the first time they run. To download only them, with internet, run: bash $TOTALSEG_SCRIPT ${TOTALSEG_ARGS[*]}"
elif [ "$TOTALSEG_RESULT" -ne 0 ]; then
    TOTALSEG_WARNING="TotalSegmentator could not be installed, so its segmentation filters can't be used. Run this script again to retry."
fi
if [ -n "$TOTALSEG_WARNING" ]; then
    add_warning "$TOTALSEG_WARNING"
fi

fi # FRAXINUS_SKIP_MODELS

# ---------------------------------------------------------------------------
# Swap space for AI inference: at least 10 GB.
#
# Existing swap is detected with swapon, not by a line in /etc/fstab: Ubuntu's
# own 2 GB /swapfile has the line "/swapfile none swap sw 0 0", which the old
# check didn't match, so it ran fallocate on the active /swapfile, which
# failed with "Text file busy" and stopped the install.
# Ubuntu's /swapfile is resized to 10 GB, with swapoff first: fallocate and
# mkswap must never run on an active swap file. A swap partition, or another
# swap file, gets /swapfile added. /etc/fstab gets a /swapfile line only if it
# has none.
# ---------------------------------------------------------------------------
SWAP_SIZE_GB=10
setup_swap() {
    local gib=$((1024 * 1024 * 1024))
    local target=$((SWAP_SIZE_GB * gib))
    local active
    active=$(swapon --show=SIZE --bytes --noheadings 2>/dev/null | awk '{s += $1} END {print s + 0}')
    # A 10 GB swap file is shown as slightly smaller (its header page)
    if [ "$active" -ge $((target - gib)) ]; then
        echo "Swap space is already $((active / gib)) GB, skipping."
        return 0
    fi

    local swapfile_active=false created=false existing_size=0
    if swapon --show=NAME --noheadings 2>/dev/null | grep -qx /swapfile; then
        swapfile_active=true
    fi
    if [ -e /swapfile ]; then
        existing_size=$(stat -c %s /swapfile)
        if [ "$swapfile_active" = false ] && ! sudo swaplabel /swapfile > /dev/null 2>&1; then
            echo "/swapfile exists, but is not a swap file: not changing it."
            return 1
        fi
    else
        created=true
    fi

    local available
    available=$(df --output=avail -B1 / | tail -1)
    if [ "$available" -lt $((target - existing_size + 2 * gib)) ]; then
        echo "Not enough free disk space for a ${SWAP_SIZE_GB} GB swap file."
        return 1
    fi

    echo "Setting up ${SWAP_SIZE_GB} GB swap space in /swapfile for AI inference..."
    if [ "$swapfile_active" = true ] && ! sudo swapoff /swapfile; then
        echo "Could not turn off /swapfile to resize it (not enough free memory?)."
        return 1
    fi
    # dd if the filesystem can't fallocate
    if ! sudo fallocate -l "${SWAP_SIZE_GB}G" /swapfile \
        && ! sudo dd if=/dev/zero of=/swapfile bs=1M count=$((SWAP_SIZE_GB * 1024)) status=none; then
        echo "Could not make /swapfile ${SWAP_SIZE_GB} GB."
        restore_swapfile "$created" "$existing_size"
        return 1
    fi
    sudo chmod 600 /swapfile
    if ! sudo mkswap /swapfile || ! sudo swapon /swapfile; then
        echo "Could not turn on /swapfile."
        restore_swapfile "$created" "$existing_size"
        return 1
    fi
    if ! awk '$1 == "/swapfile" {found = 1} END {exit !found}' /etc/fstab; then
        echo '/swapfile none swap sw 0 0' | sudo tee -a /etc/fstab > /dev/null
    fi
    echo "Swap space is now $(( $(swapon --show=SIZE --bytes --noheadings | awk '{s += $1} END {print s + 0}') / gib )) GB."
}
# After a failed resize: remove a /swapfile this script created, or turn the
# old one on again, at its old size if possible
restore_swapfile() {
    if [ "$1" = true ]; then
        sudo rm -f /swapfile
        return 0
    fi
    sudo truncate -s "$2" /swapfile 2>/dev/null || true
    sudo chmod 600 /swapfile
    sudo mkswap /swapfile > /dev/null && sudo swapon /swapfile \
        || echo "Could not turn /swapfile on again. It is turned on at the next restart."
}

if [ "$FRAXINUS_SKIP_SWAP" = "1" ]; then
    echo "FRAXINUS_SKIP_SWAP=1: skipping the swap space."
else
    run_optional "The swap space could not be set to ${SWAP_SIZE_GB} GB (see the message above), so large AI segmentations may run out of memory." setup_swap
fi

echo ""
echo "---------- Fraxinus installation complete ----------"
echo "Launch Fraxinus from the desktop shortcut or run:"
echo "  cd $HOME/Fraxinus/Fraxinus/bin && ./Fraxinus"
if [ ${#WARNINGS[@]} -gt 0 ]; then
    echo ""
    for WARNING in "${WARNINGS[@]}"; do
        echo "WARNING: $WARNING"
    done
fi
