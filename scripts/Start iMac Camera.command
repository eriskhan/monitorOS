#!/usr/bin/env bash
# One click: start the iMac camera receiver, then OBS with its virtual camera on.
# Then pick "OBS Virtual Camera" in Zoom, FaceTime, browsers. Quit OBS to stop.
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
R="$ROOT/apps/camera-receiver-macos/.build/release/monitoros-camera"
[ -x "$R" ] || swift build -c release --package-path "$ROOT/apps/camera-receiver-macos" || exit 1
pgrep -x monitoros-camera >/dev/null || nohup "$R" >/tmp/monitoros-camera.log 2>&1 &
for _ in $(seq 20); do curl -s -m 1 -o /dev/null http://127.0.0.1:5285/ && break; sleep 0.5; done
open -a OBS --args --collection "iMac Camera" --startvirtualcam --disable-shutdown-check
