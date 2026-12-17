#!/bin/sh
# Installs Salut Salut for the current user (no root needed):
#   ./install.sh             install or update, with a menu entry and a desktop icon
#   ./install.sh --uninstall remove it (your conversations are kept)
# On Debian, Ubuntu or Linux Mint, the .deb package is an alternative.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
DATA="${XDG_DATA_HOME:-$HOME/.local/share}"
DEST="$DATA/salut-salut/app"
BIN="$HOME/.local/bin/salut-salut"
MENU="$DATA/applications/salut-salut.desktop"
ICONS="$DATA/icons/hicolor"
DESKTOP_DIR=$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")
SHORTCUT="$DESKTOP_DIR/salut-salut.desktop"

if [ "$1" = "--uninstall" ]; then
    rm -rf "$DEST" "$BIN" "$MENU" "$SHORTCUT"
    rm -f "$ICONS"/*/apps/salut-salut.png
    rmdir "$DATA/salut-salut" 2>/dev/null || true
    gtk-update-icon-cache -q -t "$ICONS" 2>/dev/null || true
    echo "Salut Salut removed."
    exit 0
fi

rm -rf "$DEST"
mkdir -p "$DEST" "$(dirname "$BIN")" "$(dirname "$MENU")"
cp -a "$HERE/salut-salut" "$DEST/"
ln -sf "$DEST/salut-salut/salut-salut" "$BIN"
for f in "$HERE"/icons/*.png; do
    s=$(basename "$f" .png)
    mkdir -p "$ICONS/${s}x${s}/apps"
    cp "$f" "$ICONS/${s}x${s}/apps/salut-salut.png"
done
sed "s|@EXEC@|$DEST/salut-salut/salut-salut|" "$HERE/salut-salut.desktop.in" > "$MENU"
gtk-update-icon-cache -q -t "$ICONS" 2>/dev/null || true
update-desktop-database "$(dirname "$MENU")" >/dev/null 2>&1 || true

# Desktop icon: launchers on the desktop must be executable, and Xfce/GNOME
# also want them marked as trusted before running them
if [ -d "$DESKTOP_DIR" ]; then
    cp "$MENU" "$SHORTCUT"
    chmod +x "$SHORTCUT"
    gio set "$SHORTCUT" metadata::trusted true 2>/dev/null || true
    gio set -t string "$SHORTCUT" metadata::xfce-exe-checksum \
        "$(sha256sum "$SHORTCUT" | cut -d' ' -f1)" 2>/dev/null || true
fi
echo "Salut Salut installed: find it in your applications menu or on your desktop."
