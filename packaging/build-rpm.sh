#!/bin/sh
# Builds dist/kindred-*.rpm in a Fedora container. Takes Blood from ~/.blood. Never copies captures/.
cd "$(dirname "$0")/.." || exit 1
set -e
V=0.4.1; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
podman build -q -t localhost/kindred-build packaging >/dev/null 2>&1
tar -cf "$T/kindred-$V.tar" --transform "s,^,kindred-$V/," Makefile LICENSE README.md docs/LOGIN.md package.blood vendor pam csrc packaging \
    models/SHA256SUMS models/yunet.kndm models/sface.kndm models/LICENSE.yunet models/LICENSE.sface $(/usr/bin/ls *.blood | grep -v '^package.blood$')
mkdir -p dist
podman run --rm --security-opt label=disable -v "$T:/src:ro" -v "$PWD/packaging/kindred.spec:/kindred.spec:ro" -v "$HOME/.blood:/blood:ro" -v "$PWD/dist:/out" localhost/kindred-build sh -ec '
    cp -r /blood /root/.blood; export BLOOD=/root/.blood/bin/blood
    rpmbuild -bb --define "_sourcedir /src" /kindred.spec > /tmp/log 2>&1 || { tail -40 /tmp/log; exit 1; }
    cp /root/rpmbuild/RPMS/x86_64/*.rpm /out/'
/usr/bin/ls -l dist
