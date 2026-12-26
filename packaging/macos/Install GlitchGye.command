#!/bin/bash
# Installs GlitchGye for the current user: copies the plugins that sit next to
# this script into ~/Library/Audio/Plug-Ins and clears the "downloaded from the
# internet" mark that would stop DAWs from loading them. Needs no password.

# What the plugins in this zip were built for.
MIN_MACOS=26

cd "$(dirname "$0")" || exit 1
DEST="$HOME/Library/Audio/Plug-Ins"

finish() {
    echo
    [ -t 0 ] && read -r -n 1 -s -p "Press any key to finish."
    echo
    exit "$1"
}
fail() {
    echo
    echo "NOT INSTALLED: $1"
    finish 1
}

install_plugin() { # name, folder
    local from="$1" folder="$DEST/$2"
    local new="$folder/.$1.new"
    mkdir -p "$folder" || return 1
    # Copy first and swap after, so a failed copy leaves an older version alone.
    rm -rf "$new"
    ditto "$from" "$new" && xattr -cr "$new" && codesign -v "$new" || { rm -rf "$new"; return 1; }
    rm -rf "${folder:?}/$from" && mv "$new" "$folder/$from" || return 1
    echo "  Installed $folder/$from"
}

echo "Installing GlitchGye..."
echo

[ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = "1" ] || fail "this version needs a Mac with Apple Silicon (M1 or later)."
[ "$(sw_vers -productVersion | cut -d. -f1)" -ge "$MIN_MACOS" ] || fail "this version needs macOS $MIN_MACOS or later."
for plugin in GlitchGye.vst3 GlitchGye.component; do
    [ -d "$plugin" ] || fail "$plugin isn't next to this script. Unzip the whole download and keep its files together."
done

install_plugin GlitchGye.vst3 VST3 || fail "couldn't copy the VST3 into $DEST/VST3."
install_plugin GlitchGye.component Components || fail "couldn't copy the Audio Unit into $DEST/Components."

echo
echo "Done. Restart your DAW, and rescan plugins if GlitchGye doesn't show up."
finish 0
