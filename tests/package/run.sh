#!/bin/sh
# tests/package/run.sh [arch]. Installs this version's package from dist/ in four throwaway containers at once and tests it with real systemd and sudo.
cd "$(dirname "$0")/../.." || exit 1
T=$(mktemp -d); N=kindred-test-$$
V=$(sed -n 's/.*version: "\(.*\)".*/\1/p' package.blood)
I=localhost/kindred-build; G="kindred-$V-*.rpm"; [ "$1" = arch ] && { I=localhost/kindred-arch; G="kindred-$V-*.pkg.tar.zst"; }
mkdir "$T/dist" && cp dist/$G "$T/dist/" || exit 1
trap 'podman rm -f -t 0 $N-service $N-face $N-other $N-lock >/dev/null 2>&1; rm -rf "$T"' EXIT
part() {
    podman run -d --name $N-$1 --systemd=always --security-opt label=disable -v "$T/dist:/dist:ro" -v "$PWD/tests:/tests:ro" -v "$PWD/csrc:/csrc:ro" $I /sbin/init >/dev/null || return 1
    for _ in $(seq 40); do podman exec $N-$1 systemctl is-system-running 2>/dev/null | grep -qE 'running|degraded' && break; sleep 0.25; done
    podman exec -t $N-$1 python3 /tests/package/inside.py $1
}
for p in service face other lock; do { part $p > "$T/$p" 2>&1; echo $? > "$T/$p.exit"; } & done
wait
cat "$T/service" "$T/face" "$T/other" "$T/lock"
[ "$(cat "$T"/*.exit | tr -d '\n')" = 0000 ] && echo "ALL PASS" || { echo "SOME FAILED"; exit 1; }
