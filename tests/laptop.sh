#!/bin/sh
# laptop.sh HOST start|photo|video|off|check|clean: shows one thing on a Hyprland laptop over SSH, for
# spoof.sh. Files live in memory there ($XDG_RUNTIME_DIR/kindred-test, private) and are deleted by `clean`, or by
# the laptop itself 20 minutes after `start` if the connection is lost. `check` fails unless the player is
# still fullscreen, bright and, for the video, moving. Only stops the player it started itself.
H=$1; what=$2
exec ssh -o BatchMode=yes -o ConnectTimeout=6 "$H" sh -s "$what" <<'REMOTE'
export XDG_RUNTIME_DIR=/run/user/$(id -u)
export HYPRLAND_INSTANCE_SIGNATURE=$(/usr/bin/ls -t "$XDG_RUNTIME_DIR/hypr" | head -1)
for s in "$XDG_RUNTIME_DIR"/wayland-[0-9]; do [ -S "$s" ] && export WAYLAND_DISPLAY=${s##*/}; done
D=$XDG_RUNTIME_DIR/kindred-test
fail() { echo "laptop: $1"; exit 1; }
level() { brightnessctl -c backlight -m | cut -d, -f"$1"; }
# The desktop session may set the brightness, an SSH login may not, so the desktop is asked to.
bright() { hyprctl dispatch "hl.dsp.exec_cmd('brightnessctl -q -c backlight set $1')" >/dev/null; sleep 0.7; }
ours() { [ -n "$1" ] && [ -r "/proc/$1/cmdline" ] && tr '\0' ' ' 2>/dev/null < "/proc/$1/cmdline" | grep -q "^mpv .*$D/"; }
end() {
    ours "$1" || return 0
    kill "$1"; for _ in 1 2 3 4 5 6 7 8 9 10; do ours "$1" || return 0; sleep 0.2; done
    kill -KILL "$1"; sleep 0.3; ! ours "$1"
}
visible() {
    hyprctl -j clients | python3 -c '
import json, sys
c = [x for x in json.load(sys.stdin) if x["pid"] == int(sys.argv[1])]
sys.exit(0 if c and c[0]["fullscreen"] and c[0]["mapped"] and not c[0]["hidden"] else 1)' "$1"
}
check() {
    p=$(cat "$D/pid"); ours "$p" || fail "the player is gone"
    visible "$p" || fail "not visible fullscreen"
    hyprctl monitors | grep -q "dpmsStatus: 1" || fail "the screen is asleep"
    pgrep -x hyprlock >/dev/null && fail "the laptop is locked"
    case $(cat "$D/kind") in
        off) [ "$(level 3)" = 0 ] || fail "the screen is not dark" ;;
        *) [ "$(level 4)" = 100% ] || fail "not at full brightness" ;;
    esac
    if [ "$(cat "$D/kind")" = video ]; then
        a=$(tail -c 60 "$D/log"); sleep 1; [ "$a" != "$(tail -c 60 "$D/log")" ] || fail "the video is not moving"
    fi
}
play() {
    old=$(cat "$D/pid" 2>/dev/null)
    setsid mpv --no-config --fs --loop-file=inf --no-audio --no-osc --osd-level=0 --cursor-autohide=always \
        --image-display-duration=inf --msg-level=all=error,statusline=status --term-status-msg='${=time-pos} ' "$2" </dev/null >"$D/log" 2>&1 &
    echo $! > "$D/pid"; echo "$1" > "$D/kind"
    # The first start is slow.
    for _ in 1 2 3 4 5 6 7 8 9 10; do visible "$(cat "$D/pid")" && break; sleep 0.5; done
    end "$old" || fail "the previous player will not close"
    [ "$1" = off ] && bright 0 || bright 100%
    check
}
case $1 in
    start)
        [ ! -e "$D" ] || fail "a test is already there"
        mkdir -m 700 "$D" && level 3 > "$D/brightness" || exit 1
        # Independent of this connection: tidies up even if nobody comes back.
        systemd-run --user --quiet --collect --on-active=20min --unit=kindred-test-expiry sh -c "pkill -f 'mpv .*$D/'; rm -rf '$D'" ;;
    photo) play photo "$D/face.png" ;;
    video) play video "$D/face.mp4" ;;
    off) play off "$D/black.png" ;;
    check) check ;;
    clean)
        [ -d "$D" ] || { echo "laptop: nothing left there"; exit 0; }
        end "$(cat "$D/pid" 2>/dev/null)"; ok=$?
        bright "$(cat "$D/brightness")"
        rm -rf "$D"; systemctl --user stop kindred-test-expiry.timer 2>/dev/null
        [ $ok = 0 ] && [ ! -e "$D" ] || fail "could not clean up $D"
        echo "laptop: player closed, files deleted, brightness restored" ;;
    *) exit 2 ;;
esac
REMOTE
