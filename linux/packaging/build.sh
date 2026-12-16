#!/bin/sh
# Builds the standalone Linux release archive in a Docker container (Ubuntu
# 22.04, so the binary runs on glibc 2.35 and newer: Ubuntu 22.04+, Mint 21+,
# Debian 12+, Fedora 36+). Usage, from the repository root:
#   linux/packaging/build.sh 1.0
# Result: dist/salut-salut-<version>-linux-x86_64.tar.gz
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
    cp /src/linux/packaging/install.sh /src/linux/resources/salut-salut.png /src/LICENSE $NAME/
    tar czf /out/$NAME.tar.gz $NAME
    chown $HOST_UID /out/$NAME.tar.gz
  '
ls -la "$ROOT/dist"
