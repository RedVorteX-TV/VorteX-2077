#!/bin/bash
# End-to-end test of the AppImage self-update on an ARM64 machine with X (CI: xvfb-run).
#
#   update_test.sh <old AppImage> <name>
#
# Copies the old AppImage into a scratch folder with its own $HOME and starts it. A helper presses Return on every
# "VorteX 2077" message box: "Update" on the offer, OK on the "updated" note, and the default button on the
# game-folder question that the restarted (game-less) process asks. Passes when the file was replaced by the latest
# release and the restarted process logged that it started after the update.
set -u
OLD=$1
NAME=$2
DIR=$(mktemp -d "/tmp/vx-update-${NAME}.XXXXXX")
mkdir -p "$DIR/home"
cp "$OLD" "$DIR/VorteX2077-aarch64.AppImage"
chmod +x "$DIR/VorteX2077-aarch64.AppImage"
before=$(sha256sum "$DIR/VorteX2077-aarch64.AppImage" | cut -c1-64)

(
    for _ in $(seq 1 90); do
        sleep 2
        # No window manager here: focus the box directly (windowactivate would wait for one) and press Return.
        # xwininfo finds the box by its title (xdotool search misses it without a window manager).
        for w in $(xwininfo -root -tree 2>/dev/null | sed -n 's/^ *\(0x[0-9a-f]*\) "VorteX 2077".*/\1/p'); do
            echo "$(date +%T) Return on window $w" >> "$DIR/clicks.txt"
            xdotool windowfocus "$w" 2>/dev/null
            xdotool key --window "$w" Return 2>/dev/null
            xdotool key Return 2>/dev/null
        done
        [ -s "$DIR/clicks.txt" ] || xwininfo -root -tree 2>/dev/null | grep -v "has no name" | tail -8 > "$DIR/windows.txt"
    done
) &
clicker=$!

cd "$DIR"
HOME="$DIR/home" XDG_CONFIG_HOME="$DIR/home/.config" XDG_DATA_HOME="$DIR/home/.local/share" timeout 150 ./VorteX2077-aarch64.AppImage --game "$DIR/no-game-here" > "$DIR/run.txt" 2>&1
rc=$?
kill "$clicker" 2>/dev/null
after=$(sha256sum "$DIR/VorteX2077-aarch64.AppImage" | cut -c1-64)

echo "===== ${NAME}: exit code ${rc}"
echo "--- output"; tail -40 "$DIR/run.txt"
echo "--- clicks"; cat "$DIR/clicks.txt" 2>/dev/null || cat "$DIR/windows.txt" 2>/dev/null
echo "--- update.log"; cat "$DIR/home/.local/share/vortex-2077/logs/update.log" 2>/dev/null
echo "--- version now"; "$DIR/VorteX2077-aarch64.AppImage" --version 2>&1
echo "--- leftover mounts"; grep -c "mount_VorteX" /proc/mounts || true

ok=1
[ "$before" != "$after" ] || { echo "FAIL: the AppImage was not replaced"; ok=0; }
grep -qE "Updated to|installed v" "$DIR/run.txt" "$DIR/home/.local/share/vortex-2077/logs/update.log" 2>/dev/null ||
    { echo "FAIL: no install step logged"; ok=0; }
# The restart: a new process printed its banner or (new updater) logged its start after the update.
if grep -q "after the update from" "$DIR/home/.local/share/vortex-2077/logs/update.log" 2>/dev/null; then
    echo "restart: logged by the new version"
elif grep -q "up to date" "$DIR/home/.local/share/vortex-2077/logs/update.log" 2>/dev/null; then
    echo "restart: the new version ran its own update check (the old updater sets no start note)"
else
    echo "FAIL: no sign that the new version started"; ok=0
fi
[ $ok = 1 ] && echo "PASS: ${NAME}" || echo "FAILED: ${NAME}"
[ $ok = 1 ]
