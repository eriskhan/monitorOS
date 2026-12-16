# monitoros-camera (Mac receiver for the iMac camera)

Receives the iMac camera from `imac-camera` (TCP 5205, `MOSCAM01`), shows it
in a window, and re-serves it as MJPEG on `http://127.0.0.1:5285/stream`
(localhost only). OBS Studio then turns that into a webcam that Zoom,
FaceTime, browsers and QuickTime can pick. No Apple Developer account and no
code signing needed.

## Run

```sh
swift build -c release --package-path apps/camera-receiver-macos
apps/camera-receiver-macos/.build/release/monitoros-camera
```

It finds the iMac over Bonjour. To skip discovery:
`monitoros-camera --host fe80::xxxx%bridge0`. The first run may ask for
Local Network access for Terminal; allow it.

## OBS Virtual Camera (one-time setup)

1. Install OBS Studio 30 or newer (free, signed by OBS).
2. Sources, `+`, Media Source. Untick "Local File".
   - Input: `http://127.0.0.1:5285/stream`
   - Input Format: `mpjpeg`
   - Tick "Restart playback when source becomes active".
3. Fit it to the canvas (right click, Transform, Fit to screen).
4. Click "Start Virtual Camera". The first time, macOS asks to allow the OBS
   camera extension: System Settings, General, Login Items & Extensions,
   Camera Extensions (macOS 15+), or Privacy & Security (macOS 13/14).
5. In Zoom, FaceTime or the browser, pick the camera "OBS Virtual Camera".

Keep `monitoros-camera` and OBS running while you use the camera. The iMac
camera light is on only while `monitoros-camera` is connected.

## Why not a native virtual camera

A CoreMediaIO camera extension needs the System Extension capability, which
Apple only grants to paid developer accounts. See the root README.
