#!/bin/sh
# Installs Salut Salut for the current user (no root needed):
#   ./install.sh             install or update
#   ./install.sh --uninstall remove it (your conversations are kept)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
DEST="$HOME/.local/share/salut-salut/app"
BIN="$HOME/.local/bin/salut-salut"
DESKTOP="$HOME/.local/share/applications/salut-salut.desktop"
ICON="$HOME/.local/share/icons/hicolor/512x512/apps/salut-salut.png"

if [ "$1" = "--uninstall" ]; then
    rm -rf "$DEST" "$BIN" "$DESKTOP" "$ICON"
    echo "Salut Salut removed."
    exit 0
fi

rm -rf "$DEST"
mkdir -p "$DEST" "$(dirname "$BIN")" "$(dirname "$DESKTOP")" "$(dirname "$ICON")"
cp -a "$HERE/salut-salut" "$DEST/"
ln -sf "$DEST/salut-salut/salut-salut" "$BIN"
cp "$HERE/salut-salut.png" "$ICON"
cat > "$DESKTOP" <<DESKTOP_EOF
[Desktop Entry]
Type=Application
Name=Salut Salut
Comment=Chat and share files on your local network
Comment[fr]=Messagerie et partage de fichiers sur le réseau local
Exec=$DEST/salut-salut/salut-salut
Icon=salut-salut
Categories=Network;Chat;
Terminal=false
StartupNotify=true
DESKTOP_EOF
update-desktop-database "$(dirname "$DESKTOP")" >/dev/null 2>&1 || true
echo "Salut Salut installed: find it in your applications menu, or run salut-salut."
