#!/bin/bash
# Tray icon of libnativegui against a real tray host, headless: run it inside
# an Xvfb (never on a real desktop) with a private session dbus-daemon.
#
#   xvfb-exec.sh tools/sni-real-host.sh <host> <demo binary> <out dir> [menu]
#
# <host>: xfce-systray       xfce4-panel 4.18+ "systray" plugin (SNI host + watcher)
#         xfce-statusnotifier xfce4-statusnotifier-plugin (SNI host + watcher)
#         lxqt               lxqt-panel with its statusnotifier plugin
#         stalonetray        XEmbed tray (checks the XEmbed fallback)
# <demo>: build of examples/nui_wsi_tray_host_demo.c
# <out>:  logs and PNG screenshots go there
# menu:   the demo sets a menu (nui_wsi_set_tray_menu); files are <host>-menu-*
#
# Steps: start the host, wait for org.kde.StatusNotifierWatcher (or the
# _NET_SYSTEM_TRAY_S0 selection), start the demo, record the bus with
# dbus-monitor (which Properties calls the host made to the item), take a
# screenshot, find the icon on it by its colour and click it with xdotool
# (left: CLICK -> the icon turns green; right: RIGHT_CLICK -> new tooltip),
# then call Activate / ContextMenu over D-Bus as a host would, and end the
# demo with a double Activate. Exit status 0 when every check passed.
#
# With "menu", each right click must open the menu (drawn by the host, or by
# us on XEmbed) instead of giving RIGHT_CLICK: the script chooses "Open" and
# then "Pause" with the keyboard (Pause loses its check mark: an update), and
# the last item with the mouse. On SNI hosts it then calls ContextMenu, as a
# host without dbusmenu would, and chooses in our own popup.
set -u
host=$1 demo=$2 out=$3 mode=${4:-}
tag=$host${mode:+-$mode}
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
python3 -c 'import pty, sys; pty.spawn(sys.argv[1:])' dbus-monitor --session </dev/null 2>&1 | tr -d '\r' >"$out/$tag-dbus.log" &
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
    xfce-systray) xfce_config systray; xfce4-panel >"$out/$tag-host.log" 2>&1 & pids+=($!) ;;
    xfce-statusnotifier) xfce_config statusnotifier; xfce4-panel >"$out/$tag-host.log" 2>&1 & pids+=($!) ;;
    lxqt) lxqt_config; lxqt-panel >"$out/$tag-host.log" 2>&1 & pids+=($!) ;;
    stalonetray) stalonetray --geometry 4x1+0+0 --icon-size 22 --background '#404040' >"$out/$tag-host.log" 2>&1 & pids+=($!) ;;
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

"$demo" 90 $mode >"$out/$tag-demo.log" 2>&1 &
demo_pid=$!
pids+=($demo_pid)
for _ in $(seq 100); do grep -q READY "$out/$tag-demo.log" && break; sleep 0.1; done
check "demo created its tray icon" 'grep -q READY "$out/$tag-demo.log"'
sleep 3

shot() { xwd -root -silent | magick xwd:- "$out/$tag-$1.png"; }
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
pos=$(find_icon '#2040C0' "$out/$tag-1-registered.png")
check "the icon is on screen (blue pixel at ${pos:-none})" '[ -n "$pos" ]'
if [ -n "$pos" ]; then
    set -- $pos
    cx=$(($1 + 10)) cy=$(($2 + 10))
    xdotool mousemove $cx $cy; sleep 0.3
    xdotool click 1; sleep 1.5
    shot 2-after-left-click
    check "left click on the icon -> CLICK" 'grep -q "action=CLICK" "$out/$tag-demo.log"'
    check "icon redrawn green after NewIcon" '[ -n "$(find_icon "#F0C000" "$out/$tag-2-after-left-click.png")" ]'
    # Hover for the tooltip, then right click.
    xdotool mousemove $((cx + 1)) $cy; sleep 2.5
    shot 3-tooltip
    if [ "$mode" = menu ]; then
        # Waits until the demo logged item $1 (count $2), then a little more
        # for the menu to go and an update to reach the host.
        chose() { for _ in $(seq 50); do [ "$(grep -c "action=MENU item=$1\$" "$out/$tag-demo.log")" -ge "$2" ] && break; sleep 0.1; done
                  sleep 0.7; [ "$(grep -c "action=MENU item=$1\$" "$out/$tag-demo.log")" = "$2" ]; }
        # Bounding box "w h x y" of what changed between screenshots $1 and $2.
        changed() { magick "$out/$tag-$1.png" "$out/$tag-$2.png" -compose difference -composite -colorspace gray -threshold 4% \
                        -format '%@' info: | tr 'x+' '  '; }
        xdotool mousemove 600 600; sleep 1.5; shot 3b-before-menu
        open_menu() { xdotool mousemove $cx $cy; sleep 0.3; xdotool click 3; sleep 1.5; }
        open_menu
        shot 4-menu
        set -- $(changed 3b-before-menu 4-menu)
        check "right click opened a menu (${1:-0}x${2:-0} at ${3:-},${4:-})" '[ "${1:-0}" -ge 60 ] && [ "${2:-0}" -ge 80 ]'
        xdotool key Down; sleep 0.3; xdotool key Return
        check "keyboard: Open -> item 10" 'chose 10 1'
        open_menu
        xdotool key Down; sleep 0.2; xdotool key Down; sleep 0.3
        shot 4b-menu-pause
        xdotool key Return
        check "keyboard: Pause -> item 20" 'chose 20 1'
        xdotool mousemove 600 600; sleep 1.5; shot 4c-before-menu
        open_menu
        shot 4d-menu-updated
        set -- $(changed 4c-before-menu 4d-menu-updated)
        if [ "${2:-0}" -ge 80 ]; then
            # The last item: just above the bottom edge.
            xdotool mousemove $(($3 + 45)) $(($4 + $2 - 18)); sleep 0.5
            shot 4e-menu-hover
            xdotool click 1
        fi
        check "mouse: the last item -> item 0" 'chose 0 1'
        check "no RIGHT_CLICK with a menu" '! grep -q "action=RIGHT_CLICK" "$out/$tag-demo.log"'
    else
    xdotool click 3; sleep 1.5
    shot 4-after-right-click
    case $host in
        xfce-*) # xfce4-panel pops up the item's dbusmenu ("Menu") on a right
                # click and never calls ContextMenu: without a menu it shows
                # the panel's own plugin menu.
            if grep -q "action=RIGHT_CLICK" "$out/$tag-demo.log"; then echo "note right click reached the app on $host"
            else echo "note right click on $host: no ContextMenu call (host only opens a dbusmenu Menu)"; fi ;;
        *) check "right click on the icon -> RIGHT_CLICK" 'grep -q "action=RIGHT_CLICK" "$out/$tag-demo.log"' ;;
    esac
    fi
    xdotool key Escape 2>/dev/null; xdotool mousemove 600 600; sleep 0.5
fi

if [ -n "$item" ]; then
    # As a host would: the D-Bus calls directly.
    n0=$(grep -c "action=CLICK" "$out/$tag-demo.log")
    dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.kde.StatusNotifierItem.Activate int32:0 int32:0 >/dev/null
    sleep 1
    check "dbus-send Activate -> CLICK" '[ "$(grep -c "action=CLICK" "$out/$tag-demo.log")" -gt "$n0" ]'
    if [ "$mode" = menu ]; then
        xdotool mousemove 300 300; sleep 0.3
        dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.kde.StatusNotifierItem.ContextMenu int32:300 int32:300 >/dev/null
        sleep 1
        shot 5-contextmenu-popup
        check "ContextMenu opened our popup" 'xdotool search --onlyvisible --name "^nui-popup-menu\$" >/dev/null 2>&1'
        xdotool key Down; sleep 0.3; xdotool key Return
        check "ContextMenu popup: Open -> item 10" 'chose 10 2'
    else
    n0=$(grep -c "action=RIGHT_CLICK" "$out/$tag-demo.log")
    dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.kde.StatusNotifierItem.ContextMenu int32:0 int32:0 >/dev/null
    sleep 1
    check "dbus-send ContextMenu -> RIGHT_CLICK" '[ "$(grep -c "action=RIGHT_CLICK" "$out/$tag-demo.log")" -gt "$n0" ]'
    title=$(dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.freedesktop.DBus.Properties.Get \
        string:org.kde.StatusNotifierItem string:Title | grep -o '"[^"]*"' | tail -1)
    check "Title after the right clicks is $title" 'echo "$title" | grep -q "right clicks"'
    shot 5-after-dbus
    fi
    dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.kde.StatusNotifierItem.Activate int32:0 int32:0 >/dev/null
    dbus-send --session --print-reply --dest="$item" /StatusNotifierItem org.kde.StatusNotifierItem.Activate int32:0 int32:0 >/dev/null
elif [ -n "${pos:-}" ]; then
    xdotool mousemove $cx $cy click --repeat 2 --delay 100 1
fi
for _ in $(seq 50); do kill -0 $demo_pid 2>/dev/null || break; sleep 0.1; done
check "double activation ends the demo (DOUBLE_CLICK)" 'grep -q "action=DOUBLE_CLICK" "$out/$tag-demo.log"'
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
        'grep -q "path=/StatusNotifierItem; interface=org.freedesktop.DBus.Properties; member=GetAll" "$out/$tag-dbus.log" ||
         grep -A2 "path=/StatusNotifierItem; interface=org.freedesktop.DBus.Properties; member=Get\$" "$out/$tag-dbus.log" | grep -q "\"IconPixmap\""'
    check "the host re-read the item after NewIcon" \
        'awk "/member=NewIcon/{s=1} s && /path=\/StatusNotifierItem; interface=org.freedesktop.DBus.Properties/{f=1} END{exit !f}" "$out/$tag-dbus.log"'
fi
echo "--- demo log"; cat "$out/$tag-demo.log"
echo "$host: $fails failure(s)"
[ $fails = 0 ]
