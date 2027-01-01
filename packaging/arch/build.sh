#!/bin/sh
# Builds dist/kindred-*.pkg.tar.zst from PKGBUILD in an Arch container, and .SRCINFO beside it for the AUR.
# Until the files it names are published, put them into dist/arch-sources under the names PKGBUILD gives them.
cd "$(dirname "$0")/../.." || exit 1
set -e
podman build -q -t localhost/kindred-arch packaging/arch >/dev/null
mkdir -p dist/arch-sources
podman run --rm --security-opt label=disable -v "$PWD/packaging/arch:/recipe:ro" -v "$PWD/dist:/out" localhost/kindred-arch sh -ec '
    mkdir /home/build/w; cd /home/build/w; cp /recipe/PKGBUILD /recipe/kindred.install .; cp /out/arch-sources/* . 2>/dev/null || true; chown -R build .
    su build -c "makepkg --noconfirm" > /tmp/log 2>&1 || { tail -40 /tmp/log; exit 1; }
    su build -c "makepkg --printsrcinfo" > /out/SRCINFO; cp kindred-[0-9]*.pkg.tar.zst /out/; grep passed= /tmp/log'
/usr/bin/ls -l dist
