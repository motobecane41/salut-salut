#!/bin/bash
set -e
cd "$(dirname "$0")"
APP=harbour-salut-salut
PHONE=${PHONE:?"usage: PHONE=<IP du téléphone> ./deploy.sh"}

sfdk config --global target=SailfishOS-5.1.0.11-aarch64
sfdk build
RPM=$(ls -t RPMS/*.aarch64.rpm | head -1)

scp "$RPM" root@$PHONE:/root/
ssh root@$PHONE "killall $APP 2>/dev/null || true; pkcon -y install-local /root/$(basename "$RPM")"
ssh -f defaultuser@$PHONE "export \$(grep -h ^LANG= /var/lib/environment/nemo/*.conf /etc/locale.conf 2>/dev/null | head -1); gio launch /usr/share/applications/$APP.desktop >/dev/null 2>&1 </dev/null"
