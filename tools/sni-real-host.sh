#!/bin/bash
# Tray icon of libnativegui against a real tray host, headless: run it inside
# an Xvfb (never on a real desktop) with a private session dbus-daemon.
#
#   xvfb-exec.sh tools/sni-real-host.sh <host> <demo binary> <out dir>
#
# <host>: xfce-systray       xfce4-panel 4.18+ "systray" plugin (SNI host + watcher)
#         xfce-statusnotifier xfce4-statusnotifier-plugin (SNI host + watcher)
#         lxqt               lxqt-panel with its statusnotifier plugin
#         stalonetray        XEmbed tray (checks the XEmbed fallback)
# <demo>: build of examples/nui_wsi_tray_host_demo.c
# <out>:  logs and PNG screenshots go there
#
# Steps: start the host, wait for org.kde.StatusNotifierWatcher (or the
# _NET_SYSTEM_TRAY_S0 selection), start the demo, record the bus with
# dbus-monitor (which Properties calls the host made to the item), take a
# screenshot, find the icon on it by its colour and click it with xdotool
# (left: CLICK -> the icon turns green; right: RIGHT_CLICK -> new tooltip),
# then call Activate / ContextMenu over D-Bus as a host would, and end the
# demo with a double Activate. Exit status 0 when every check passed.
set -u
host=$1 demo=$2 out=$3
mkdir -p "$out"
[ -n "${DISPLAY:-}" ] || { echo "no DISPLAY: run it under xvfb-exec.sh" >&2; exit 2; }
unset WAYLAND_DISPLAY XDG_RUNTIME_DIR DBUS_SESSION_BUS_ADDRESS NUI_X11_TRAY
export NO_AT_BRIDGE=1 GTK_A11Y=none
work=$(mktemp -d "${TMPDIR:-/tmp}/sni-real-host.XXXXXX")
export HOME=$work XDG_CONFIG_HOME=$work/config XDG_CACHE_HOME=$work/cache XDG_DATA_HOME=$work/data

fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
pids=()
cleanup() { for p in "${pids[@]}"; do kill "$p" 2>/dev/null; done; wait 2>/dev/null; rm -rf "$work"; }
trap cleanup EXIT

# Private session bus.
dbus-daemon --session --nofork --nopidfile --print-address=3 3>"$work/addr" >/dev/null 2>&1 &
bus_pid=$!
pids+=($bus_pid)
for _ in $(seq 100); do [ -s "$work/addr" ] && break; sleep 0.1; done
export DBUS_SESSION_BUS_ADDRESS=$(head -1 "$work/addr")
[ -n "$DBUS_SESSION_BUS_ADDRESS" ] || { echo "no private bus"; exit 2; }
echo "bus: $DBUS_SESSION_BUS_ADDRESS display: $DISPLAY host: $host"
# dbus-monitor block-buffers its output into a file and loses the tail when
# killed: give it a pty (python3 pty.spawn) so it writes line by line.
python3 -c 'import pty, sys; pty.spawn(sys.argv[1:])' dbus-monitor --session </dev/null 2>&1 | tr -d '\r' >"$out/$host-dbus.log" &
mon_pid=$!

xfce_config() { # $1 = plugin name
    mkdir -p "$XDG_CONFIG_HOME/xfce4/xfconf/xfce-perchannel-xml"
    cat >"$XDG_CONFIG_HOME/xfce4/xfconf/xfce-perchannel-xml/xfce4-panel.xml" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<channel name="xfce4-panel" version="1.0">
  <property name="configver" type="int" value="2"/>
  <property name="panels" type="array">
    <value type="int" value="1"/>
    <property name="panel-1" type="empty">
      <property name="position" type="string" value="p=6;x=0;y=0"/>
      <property name="length" type="uint" value="100"/>
      <property name="position-locked" type="bool" value="true"/>
      <property name="size" type="uint" value="32"/>
      <property name="plugin-ids" type="array"><value type="int" value="1"/></property>
    </property>
  </property>
  <property name="plugins" type="empty">
    <property name="plugin-1" type="string" value="$1"/>
  </property>
</channel>
EOF
}

lxqt_config() {
    mkdir -p "$XDG_CONFIG_HOME/lxqt"
    cat >"$XDG_CONFIG_HOME/lxqt/panel.conf" <<EOF
[General]
__userfile__=true
panels=panel1

[panel1]
alignment=-1
position=Top
panelSize=32
iconSize=22
plugins=statusnotifier

[statusnotifier]
type=statusnotifier
EOF
}

case $host in
    xfce-systray) xfce_config systray; xfce4-panel >"$out/$host-host.log" 2>&1 & pids+=($!) ;;
    xfce-statusnotifier) xfce_config statusnotifier; xfce4-panel >"$out/$host-host.log" 2>&1 & pids+=($!) ;;
    lxqt) lxqt_config; lxqt-panel >"$out/$host-host.log" 2>&1 & pids+=($!) ;;
    stalonetray) stalonetray --geometry 4x1+0+0 --icon-size 22 --background '#404040' >"$out/$host-host.log" 2>&1 & pids+=($!) ;;
    *) echo "unknown host $host"; exit 2 ;;
esac

has_watcher() {
    dbus-send --session --print-reply --dest=org.freedesktop.DBus /org/freedesktop/DBus \
        org.freedesktop.DBus.NameHasOwner string:org.kde.StatusNotifierWatcher 2>/dev/null | grep -q 'boolean true'
}
has_xembed() { xdotool search --classname stalonetray >/dev/null 2>&1; }
up=0
for _ in $(seq 300); do
    if [ "$host" = stalonetray ]; then has_xembed && up=1; else has_watcher && up=1; fi
    [ $up = 1 ] && break
    sleep 0.1
done
check "host $host is up" '[ $up = 1 ]'
[ $up = 1 ] || exit 1
sleep 2 # let the host finish drawing and register itself as a host

"$demo" 60 >"$out/$host-demo.log" 2>&1 &
demo_pid=$!
pids+=($demo_pid)
for _ in $(seq 100); do grep -q READY "$out/$host-demo.log" && break; sleep 0.1; done
check "demo created its tray icon" 'grep -q READY "$out/$host-demo.log"'
sleep 3

shot() { xwd -root -silent | magick xwd:- "$out/$host-$1.png"; }
shot 1-registered

item=
if [ "$host" != stalonetray ]; then
    reg=$(dbus-send --session --print-reply --dest=org.kde.StatusNotifierWatcher /StatusNotifierWatcher \
        org.freedesktop.DBus.Properties.Get string:org.kde.StatusNotifierWatcher \
        string:RegisteredStatusNotifierItems 2>&1)
    echo "RegisteredStatusNotifierItems: $(echo "$reg" | grep string | tr -s ' ' | tr '\n' ' ')"
    item=$(echo "$reg" | grep -o 'org.kde.StatusNotifierItem-[0-9-]*' | head -1)
    check "the watcher lists the item ($item)" '[ -n "$item" ]'
fi

# Find the icon by its colours (red disc #E02020 on blue #2040C0).
find_icon() { # prints "x y" of the first pixel near colour $1 on screenshot $2 (hosts may scale it)
    magick "$2" -crop 1280x64+0+0 +repage -fuzz 12% -fill '#FF00FF' -opaque "$1" txt:- | grep -i '#FF00FF' |
        head -1 | sed 's/^\([0-9]*\),\([0-9]*\):.*/\1 \2/'
}
pos=$(find_icon '#2040C0' "$out/$host-1-registered.png")
check "the icon is on screen (blue pixel at ${pos:-none})" '[ -n "$pos" ]'
if [ -n "$pos" ]; then
    set -- $pos
    cx=$(($1 + 10)) cy=$(($2 + 10))
    xdotool mousemove $cx $cy; sleep 0.3
    xdotool click 1; sleep 1.5
    shot 2-after-left-click
    check "left click on the icon -> CLICK" 'grep -q "action=CLICK" "$out/$host-demo.log"'
    check "icon redrawn green after NewIcon" '[ -n "$(find_icon "#F0C000" "$out/$host-2-after-left-click.png")" ]'
    # Hover for the tooltip, then right click.
    xdotool mousemove $((cx + 1)) $cy; sleep 2.5
    shot 3-tooltip
    xdotool click 3; sleep 1.5
    shot 4-after-right-click
    case $host in
        xfce-*) # xfce4-panel pops up the item's dbusmenu ("Menu") on a right
                # click and never calls ContextMenu: without a menu it shows
                # the panel's own plugin menu.
            if grep -q "action=RIGHT_CLICK" "$out/$host-demo.log"; then echo "note right click reached the app on $host"
            else echo "note right click on $host: no ContextMenu call (host only opens a dbusmenu Menu)"; fi ;;
        *) check "right click on the icon -> RIGHT_CLICK" 'grep -q "action=RIGHT_CLICK" "$out/$host-demo.log"' ;;
    esac
    xdotool key Escape 2>/dev/null; xdotool mousemove 600 600; sleep 0.5
fi

if [ -n "$item" ]; then
    # As a host would: the D-Bus calls directly.
    n0=$(grep -c "action=CLICK" "$out/$host-demo.log")
    dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.kde.StatusNotifierItem.Activate int32:0 int32:0 >/dev/null
    sleep 1
    check "dbus-send Activate -> CLICK" '[ "$(grep -c "action=CLICK" "$out/$host-demo.log")" -gt "$n0" ]'
    n0=$(grep -c "action=RIGHT_CLICK" "$out/$host-demo.log")
    dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.kde.StatusNotifierItem.ContextMenu int32:0 int32:0 >/dev/null
    sleep 1
    check "dbus-send ContextMenu -> RIGHT_CLICK" '[ "$(grep -c "action=RIGHT_CLICK" "$out/$host-demo.log")" -gt "$n0" ]'
    title=$(dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.freedesktop.DBus.Properties.Get \
        string:org.kde.StatusNotifierItem string:Title | grep -o '"[^"]*"' | tail -1)
    check "Title after the right clicks is $title" 'echo "$title" | grep -q "right clicks"'
    shot 5-after-dbus
    dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.kde.StatusNotifierItem.Activate int32:0 int32:0 >/dev/null
    dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.kde.StatusNotifierItem.Activate int32:0 int32:0 >/dev/null
elif [ -n "${pos:-}" ]; then
    xdotool mousemove $cx $cy click --repeat 2 --delay 100 1
fi
for _ in $(seq 50); do kill -0 $demo_pid 2>/dev/null || break; sleep 0.1; done
check "double activation ends the demo (DOUBLE_CLICK)" 'grep -q "action=DOUBLE_CLICK" "$out/$host-demo.log"'
sleep 1
shot 6-after-exit
if [ -n "$item" ]; then
    left=$(dbus-send --session --print-reply --dest=org.kde.StatusNotifierWatcher /StatusNotifierWatcher \
        org.freedesktop.DBus.Properties.Get string:org.kde.StatusNotifierWatcher string:RegisteredStatusNotifierItems 2>&1)
    check "the watcher dropped the item after destroy" '! echo "$left" | grep -q "$item"'
fi
kill $bus_pid 2>/dev/null
for _ in $(seq 50); do kill -0 $mon_pid 2>/dev/null || break; sleep 0.1; done
kill $mon_pid 2>/dev/null
if [ "$host" != stalonetray ]; then
    # Properties calls the host (not this script) made on the item.
    check "the host fetched IconPixmap (GetAll, or Get \"IconPixmap\", on /StatusNotifierItem)" \
        'grep -q "path=/StatusNotifierItem; interface=org.freedesktop.DBus.Properties; member=GetAll" "$out/$host-dbus.log" ||
         grep -A2 "path=/StatusNotifierItem; interface=org.freedesktop.DBus.Properties; member=Get\$" "$out/$host-dbus.log" | grep -q "\"IconPixmap\""'
    check "the host re-read the item after NewIcon" \
        'awk "/member=NewIcon/{s=1} s && /path=\/StatusNotifierItem; interface=org.freedesktop.DBus.Properties/{f=1} END{exit !f}" "$out/$host-dbus.log"'
fi
echo "--- demo log"; cat "$out/$host-demo.log"
echo "$host: $fails failure(s)"
[ $fails = 0 ]
