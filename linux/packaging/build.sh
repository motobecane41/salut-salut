#!/bin/sh
# Builds the standalone Linux release archive in a Docker container (Ubuntu
# 22.04, so the binary runs on glibc 2.35 and newer: Ubuntu 22.04+, Mint 21+,
# Debian 12+, Fedora 36+). Usage, from the repository root:
#   linux/packaging/build.sh 1.0
# Result: dist/salut-salut-<version>-linux-x86_64.tar.gz and dist/salut-salut_<version>_amd64.deb
set -e
VERSION=${1:?usage: build.sh <version>}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$ROOT/dist"
docker run --rm -v "$ROOT":/src:ro -v "$ROOT/dist":/out -e VERSION="$VERSION" -e HOST_UID="$(id -u)" \
  ubuntu:22.04 sh -ec '
    export DEBIAN_FRONTEND=noninteractive
    # runtime libraries too: PyInstaller loads Qt to find the plugins to bundle
    apt-get update -qq
    apt-get install -y -qq python3 python3-pip binutils libglib2.0-0 libdbus-1-3 libgl1 libegl1 libfontconfig1 \
      libxkbcommon0 libxkbcommon-x11-0 libx11-xcb1 libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 \
      libxcb-randr0 libxcb-render-util0 libxcb-shape0 libxcb-xinerama0 libxcb-xkb1 libwayland-client0 \
      libwayland-cursor0 libwayland-egl1 >/dev/null
    pip3 install -q --timeout 120 --retries 10 pyinstaller zeroconf==0.150.0 ifaddr==0.2.0 PySide6-Essentials==6.11.1
    mkdir /build && cd /build && cp -r /src/linux/salut .
    pyinstaller -y --noconfirm --log-level WARN --name salut-salut --windowed --paths /build \
      --add-data "salut/resources:salut/resources" /src/linux/packaging/launcher.py
    NAME=salut-salut-$VERSION-linux-x86_64
    mkdir $NAME && mv dist/salut-salut $NAME/
    cp /src/linux/packaging/install.sh /src/linux/packaging/salut-salut.desktop.in /src/LICENSE $NAME/
    cp -r /src/linux/resources/icons $NAME/
    tar czf /out/$NAME.tar.gz $NAME

    # .deb for Debian, Ubuntu, Linux Mint: the same files under /opt
    PKG=/build/deb
    mkdir -p $PKG/DEBIAN $PKG/opt $PKG/usr/bin $PKG/usr/share/applications $PKG/usr/share/doc/salut-salut
    cp -a $NAME/salut-salut $PKG/opt/
    ln -s /opt/salut-salut/salut-salut $PKG/usr/bin/salut-salut
    sed "s|@EXEC@|/usr/bin/salut-salut|" /src/linux/packaging/salut-salut.desktop.in \
      > $PKG/usr/share/applications/salut-salut.desktop
    for f in /src/linux/resources/icons/*.png; do
      s=$(basename $f .png); install -Dm644 $f $PKG/usr/share/icons/hicolor/${s}x${s}/apps/salut-salut.png
    done
    cp /src/LICENSE $PKG/usr/share/doc/salut-salut/copyright
    SIZE=$(du -sk $PKG --exclude=DEBIAN | cut -f1)
    sed -e "s|@VERSION@|$VERSION|" -e "s|@SIZE@|$SIZE|" /src/linux/packaging/deb-control.in > $PKG/DEBIAN/control
    cp /src/linux/packaging/deb-postinst $PKG/DEBIAN/postinst && chmod 755 $PKG/DEBIAN/postinst
    cp /src/linux/packaging/deb-postinst $PKG/DEBIAN/postrm && chmod 755 $PKG/DEBIAN/postrm
    chmod -R go-w $PKG
    dpkg-deb --root-owner-group -Zxz --build $PKG /out/salut-salut_${VERSION}_amd64.deb
    chown $HOST_UID /out/$NAME.tar.gz /out/salut-salut_${VERSION}_amd64.deb
  '
ls -la "$ROOT/dist"
