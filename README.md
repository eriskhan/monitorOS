<p align="center">
  <img src="assets/monitorOS-logo.png" alt="monitorOS" width="180">
</p>

<p align="center">
  <strong>Turn a 2017 27-inch Retina 5K iMac into a 5K external display for your Mac.</strong>
</p>

<p align="center">
  <a href="https://github.com/eriskhan/monitorOS/actions/workflows/ci.yml">
    <img src="https://github.com/eriskhan/monitorOS/actions/workflows/ci.yml/badge.svg" alt="CI">
  </a>
  <a href="LICENSE">
    <img src="https://img.shields.io/badge/license-MIT-007AFF" alt="MIT License">
  </a>
  <img src="https://img.shields.io/badge/hardware-iMac18%2C3-000000?logo=apple" alt="iMac18,3">
  <img src="https://img.shields.io/badge/display-5K%20%40%2060Hz-007AFF" alt="5K at 60 Hz">
</p>

<p align="center">
  <a href="#why">Why</a> ·
  <a href="#how-it-works">How it works</a> ·
  <a href="#getting-started">Getting started</a> ·
  <a href="#created-by">Created by</a> ·
  <a href="#thanks">Thanks</a> ·
  <a href="#license">License</a>
</p>

---

> [!NOTE]
> **Personal fork.** This is Max Blaauw's personal fork of
> [eriskhan/monitorOS](https://github.com/eriskhan/monitorOS) by Eriskhan
> Geshaev, MIT licensed. It adds a headphone jack output, the iMac camera as a
> Mac webcam, USB sharing through VirtualHere, and link-scoped listeners. It is
> for personal use, not distributed, and much of it is not yet tested on real
> hardware: see [Fork additions](#fork-additions) and
> [Unverified](#unverified).

**monitorOS** turns a **2017 27-inch Retina 5K iMac (iMac18,3)** into a
cable-connected external display for a modern Mac.

It keeps the original iMac logic board, Radeon Pro GPU, 5120×2880 panel and
speakers in use. The source Mac gets a Retina virtual display, while the iMac
runs as a dedicated display appliance and renders the incoming desktop through
its own GPU.

No display-controller conversion board or internal hardware modification is
required.

monitorOS provides:

- **5120×2880 at 60 Hz** native stitched scanout on the iMac panel;
- a **Retina 5K virtual display** on macOS;
- automatic **Display P3** color profile initialization;
- low-latency video transport over **ThunderboltIP**;
- dirty-region transport for low-change desktop content;
- automatic discovery and reconnect through **Bonjour**;
- native-style **macOS brightness controls**, including fine adjustment;
- an **iMac Speakers** macOS audio output with volume and mute controls;
- a dedicated appliance boot mode while preserving regular Omarchy for
  recovery and development.

## Why

The 27-inch Retina 5K iMac still has an exceptional display.

Getting pixels into it is the difficult part.

Retina 5K iMacs do not support Apple's old Target Display Mode, and the common
way to reuse the panel is to remove much of the original hardware and install a
third-party display controller.

monitorOS takes a software-first approach.

macOS creates a virtual Retina display and captures it. The image is sent over
Thunderbolt to the iMac, where the Radeon Pro GPU converts and presents it
directly to the original 5K panel.

The same Thunderbolt connection carries brightness controls and audio.

The result is an iMac that behaves much more like a purpose-built external
display while keeping its original hardware intact.

## How it works

monitorOS runs on both sides of the Thunderbolt connection.

```text
Mac                                                   iMac18,3
───                                                   ────────

monitorOS                                             monitorosd
│                                                     │
├─ CGVirtualDisplay                                   ├─ Bonjour discovery
│    5120×2880 Retina                                 ├─ connection lifecycle
│                                                     └─ brightness / audio control
├─ ScreenCaptureKit
│
├─ Metal
│    full-range BT.709 4:2:2
│    dirty-region / delta transport
│
│                        ThunderboltIP
│
├───────── video :5202 ─────────────────────────────► imac5k-stream
│                                                     │
│                                                     ├─ Radeon Pro GPU
│                                                     │    GLES YUV → RGB
│                                                     │
│                                                     └─ DRM/KMS
│                                                          5120×2880 @ 60 Hz
│                                                                │
│                                                                ▼
│                                                           iMac panel
│
├──────── control :5203 ─────────────────────────────► brightness
│                                                     volume / mute
│
└─ iMac Speakers
     CoreAudio
         │
         └───── audio :5204 ─────────────────────────► PipeWire
                                                               │
                                                               ▼
                                                         iMac speakers
```

### Video

The source Mac creates a **5120×2880 Retina virtual display** using
`CGVirtualDisplay`.

ScreenCaptureKit captures the display, including the cursor. Frames are
converted into packed full-range BT.709 **4:2:2** data and transported over
ThunderboltIP.

For normal desktop workloads, monitorOS tracks changed regions so that small
updates such as cursor movement do not require transmitting an entire 5K frame.

On the iMac, the Radeon Pro GPU performs the YUV → RGB conversion and the
result is presented directly to the original panel through DRM/KMS.

### Brightness

The Mac's brightness keys control the physical iMac backlight.

The normal macOS brightness experience is preserved:

- F1 / F2 use **16 brightness levels**;
- Shift + Option + F1 / F2 expose **64 fine-grained levels**.

### Audio

monitorOS installs an **iMac Speakers** CoreAudio output device on macOS.

Selecting it sends audio over Thunderbolt to the iMac, where it is played
through the original internal speakers.

macOS volume and mute controls are relayed to the iMac as well.

## Getting started

> [!IMPORTANT]
> monitorOS currently targets **iMac18,3** — the 2017 27-inch Retina 5K iMac.

### What you need

#### iMac

- 2017 27-inch Retina 5K iMac (`iMac18,3`);
- Omarchy with `linux-omarchy`;
- Limine bootloader;
- network access during installation;
- a **40 Gbps Thunderbolt 3 cable**.

For completely unattended cold boot, install Omarchy without LUKS disk
encryption. monitorOS does not remove or modify existing disk encryption.

#### Mac

- **macOS 13 Ventura or newer**;
- a Mac with Thunderbolt connectivity to the iMac;
- a **40 Gbps Thunderbolt 3 cable** between the Mac and iMac;
- an administrator account or administrator password during installation;
- **Screen Recording** permission for monitorOS.

> [!IMPORTANT]
> The cable requirement is critical. Use a **Thunderbolt 3 cable rated for
> 40 Gbps**. A regular USB-C cable or a lower-bandwidth cable is not suitable
> for monitorOS's 5K video transport.

The administrator authorization is required because the installer places the
monitorOS application components and the **iMac Speakers** CoreAudio driver in
system locations.

When installing from a GitHub Release, **Xcode, Swift and the Command Line
Tools are not required**.

monitorOS is currently tested with a **Radeon Pro 580X iMac and an M3 Pro Mac**.

Other Radeon Pro configurations of iMac18,3 are expected to work as well,
including Radeon Pro 570-class systems, but have not yet been validated to the
same extent.

### 1. Install monitorOS on the iMac

On the iMac, open a terminal and run:

```sh
curl -fsSL https://raw.githubusercontent.com/eriskhan/monitorOS/main/scripts/install | bash
```

The installer:

- verifies the supported iMac18,3 environment;
- installs the required runtime dependencies;
- verifies or installs the qualified native 5K display support;
- verifies or installs the required iMac audio support;
- installs the monitorOS runtime and services;
- configures the Thunderbolt firewall rules;
- installs a persistent **monitorOS Appliance** Limine entry;
- preserves regular Omarchy as the graphical recovery and development
  environment.

Once installation is complete, reboot into **monitorOS Appliance**.

### 2. Install monitorOS on the Mac

Download the latest release:

**[Download monitorOS →](https://github.com/eriskhan/monitorOS/releases/latest)**

Open **monitorOS.pkg** and follow the standard macOS Installer steps.

macOS Installer will ask for administrator authorization while installing the
application and the **iMac Speakers** CoreAudio driver.

After installation, open **monitorOS** once from Applications. On first launch,
monitorOS asks whether to keep local analytics markers (nothing is uploaded
automatically), registers itself to start at login, and asks for **Screen
Recording** permission. Allow Screen Recording so monitorOS can capture the
virtual display.

### 3. Connect

Power on the iMac and connect it to the Mac with the **40 Gbps Thunderbolt 3
cable**.

monitorOS automatically discovers the iMac over Bonjour, establishes the
connection and brings up the virtual display.

From there:

- arrange the iMac in **System Settings → Displays**;
- use the normal Mac brightness keys to control the iMac panel;
- select **iMac Speakers** when you want sound through the iMac;
- unplug and reconnect the Thunderbolt cable whenever needed.

Connection and reconnection are automatic during normal operation.

## Fork additions

### Installing this fork on the iMac

The one-line installer above downloads the upstream release, which does not
contain these additions. Install from a clone of this fork instead:

```sh
git clone https://github.com/maxtech20/monitorOS.git
cd monitorOS
./scripts/install-imac
```

To update later, from the same folder: `./scripts/update-imac` (pulls the
fork, re-runs the installer, offers a reboot if the kernel changed).

To update from the Mac instead, run `./scripts/install-ssh` on the iMac once
(SSH with the Mac's key only, Thunderbolt link-local only), add the
`Host imac` block it prints to `~/.ssh/config` on the Mac, then double-click
`scripts/Update iMac.command` in the fork on the Mac. Use a Mac with its own
screen: the iMac display goes dark while monitorOS restarts.

### Build fixes to v0.1.1

Upstream v0.1.1 does not build its iMac video worker
([eriskhan/monitorOS#1](https://github.com/eriskhan/monitorOS/issues/1)):
`imac5k-stream.c` calls six functions it never defines. This fork adds them
(EGL buffer-age damage repair and the self-test), plus fixes for stale tests.

### Headphone jack

Plug headphones or speakers into the iMac's 3.5 mm jack. With the default
setup the audio goes to the PipeWire default sink; WirePlumber moves it to the
Headphones route when the jack reports plugged in and back to the speakers on
unplug, and the Mac volume keys follow whichever route is active.

If the iMac shows headphones as a separate sink, or you want to pin one, edit
`/etc/monitoros/audio-output.env` (created once by the installer, never
overwritten) and run `sudo systemctl restart monitorosd.service`:

```sh
MONITOROS_AUDIO_SINK=            # node.name of the speaker/default sink
MONITOROS_HEADPHONE_SINK=        # node.name of a separate headphone sink
MONITOROS_HEADPHONE_JACK_CARD=0  # ALSA card with the "Headphone Jack" control
```

List node names with `wpctl status -n`. In split-sink mode the playback sink
is chosen when the Mac connects audio; volume and mute follow the jack per
key press.

### iMac camera as a Mac webcam

`imac-camera` runs on the iMac in appliance mode (`monitoros-camera.service`,
unprivileged) and serves the camera on TCP 5205. The camera is opened only
while a Mac is connected, so its light is off otherwise.

On the Mac, run the receiver and feed it into OBS Virtual Camera:
[apps/camera-receiver-macos/README.md](apps/camera-receiver-macos/README.md).
A native macOS camera extension is not possible without a paid Apple
developer account: [docs/camera-extension.md](docs/camera-extension.md).

The 2017 iMac's FaceTime HD camera is most likely a PCIe device that Linux
only supports through the out-of-tree `facetimehd` driver and firmware
extracted from Apple's driver package. That is not installed by monitorOS;
check `ls /dev/video*` first.

### USB ports (Stream Deck, keyboard and mouse charging)

Charging needs nothing: the iMac powers its USB ports while it is on.

To use a device plugged into the iMac (for example an Elgato Stream Deck) on
the Mac, install the VirtualHere USB server. `install-imac` offers it (default
no), or run `./scripts/install-virtualhere`. It runs only in appliance mode.
On the Mac:

1. Install the [VirtualHere client](https://www.virtualhere.com/usb_client_software)
   (macOS 12 or newer).
2. If the iMac does not appear, right click "USB Hubs", "Specify Hubs...",
   and add the iMac's Thunderbolt address with port 7575.
3. Right click the Stream Deck, choose "Use", then open the Elgato app.

The free VirtualHere tier shares **one device at a time**, without a time
limit. Webcams and microphones do not work through VirtualHere on macOS,
which is why the camera has its own bridge. VirtualHere is proprietary; it is
downloaded from virtualhere.com at install time and checked against its
published SHA1SUM.

### iMac storage in Finder

The iMac's internal drive can hold files for the Mac. `install-imac` offers
it (default no), or run `./scripts/install-storage`. It installs Samba, shares
`/srv/imac-storage` as **iMac**, and asks for a password for your iMac user.
monitorosd then advertises it over Bonjour, so on the Mac it appears in the
Finder sidebar as **monitorOS iMac**: click it, Connect As your iMac user, and
tick Remember.

Fusion Drive iMacs have two internal disks, an SSD and a hard disk, and
Omarchy is usually installed on only one. The installer looks for an internal
disk with nothing mounted from it, shows it, and offers to erase it and use it
for the share (ext4, label `imac-storage`, mounted at `/srv/imac-storage` from
`/etc/fstab` with `nofail`, so a dead disk never blocks the boot). You must
type the device name to confirm; Enter skips. To share some other folder
instead, run `MONITOROS_SHARE_DIR=/mnt/data/shared ./scripts/install-storage`
(this skips the disk check).

The share accepts only link-local peers (`hosts allow = fe80::/10`, checked
by the installer with `testparm` before it is installed) and requires the
password. Throughput is limited by Samba and the drive rather than the cable;
the hard disk half of a Fusion Drive is slow.

### Ports and security

| Port | Service | Who listens | Scope |
| --- | --- | --- | --- |
| 5202 | Video (`MOS5K002`) | `imac5k-stream` | thunderbolt0 link-local peers only |
| 5203 | Control: brightness, volume, mute | `monitorosd` | thunderbolt0 link-local peers only |
| 5204 | Speaker audio (`MOSAUD02`) | `imac5k-stream` | thunderbolt0 link-local peers only |
| 5205 | Camera (`MOSCAM01`) | `imac-camera` | thunderbolt0 link-local peers only |
| 445 | SMB storage (optional) | `smbd` | link-local peers only, password; ufw limits it to thunderbolt0 |
| 22 | SSH for updates from the Mac (optional) | `sshd` | link-local peers only (`AllowUsers`), key only; ufw limits it to thunderbolt0 |
| 7575 | VirtualHere USB (optional) | `vhusbd` | all interfaces; ufw limits it to thunderbolt0 |

None of these protocols are authenticated or encrypted. The monitorOS
listeners still bind `[::]`, but accept a connection only from an IPv6
link-local address on `thunderbolt0` (`--peer-interface thunderbolt0` in
`monitorosd.service`, `--interface thunderbolt0` for the camera). The Mac only
ever connects that way, so this is compatible with existing Mac installs and
the protocol magics are unchanged. Tradeoff: this stops anything on Wi-Fi or
Ethernet from reaching these ports, but not a device on the Thunderbolt cable
itself; a pairing token would cover that, at the cost of a protocol change on
both sides. On a point-to-point cable to your own Mac, the interface check is
the proportionate choice.

When ufw is active, the installer also allows these ports only on
`thunderbolt0`. If ufw is not active, VirtualHere's port 7575 is reachable on
every interface, since interface binding is a paid VirtualHere feature.

The boot changes are unchanged from upstream: new services hang off
`monitoros-appliance.target` only, so the normal Omarchy entry stays a clean
recovery path.

### Unverified

Built and unit tested, **not yet tested on the iMac or with real devices**:

- the v0.1.1 build fixes, including the reconstructed damage-repair rendering;
- headphone jack detection and route switching on the patched CS8409 driver,
  and whether headphones are one route or a separate sink;
- whether the iMac camera exists as a V4L2 device at all (likely needs
  `facetimehd`), its formats and frame rate, and the light behavior;
- Bonjour discovery from the camera receiver, OBS `mpjpeg` input and OBS
  Virtual Camera in FaceTime and Zoom;
- `vhusbd` in the foreground under `Type=simple` (VirtualHere documents `-b`
  with `Type=forking`), Mac client approval prompts, and the Elgato app
  driving the Stream Deck (key images, plugins) through VirtualHere;
- the link-local peer filter with the real Mac over Thunderbolt;
- the SMB share showing up in the Finder sidebar via monitorosd's Bonjour,
  and Samba's `fe80::/10` host rule on the real link.

## Created by

monitorOS is created and maintained by
**[Eriskhan Geshaev](https://geshaev.eu)**.

## Thanks

monitorOS builds on a lot of excellent open-source work.

Special thanks to:

| Project | What monitorOS uses it for |
| --- | --- |
| [Omarchy](https://github.com/basecamp/omarchy) | Linux environment running on the iMac |
| [omarchy-imac18-3](https://github.com/ahmadtv/omarchy-imac18-3) | Qualified iMac18,3 native 5K and hardware support |
| [imac18-3-cs8409-linux-audio](https://github.com/jackdanyell/imac18-3-cs8409-linux-audio) | CS8409 audio support for iMac18,3 |
| [snd_hda_macbookpro](https://github.com/davidjo/snd_hda_macbookpro) | Foundation of the CS8409 Linux audio work |
| [Limine](https://github.com/limine-bootloader/limine) | Appliance and recovery boot environment |
| [Linux](https://kernel.org/) | Kernel and hardware platform |
| [Mesa](https://www.mesa3d.org/), libdrm, GBM, EGL and OpenGL ES | Radeon rendering and display presentation |
| [PipeWire](https://pipewire.org/), [ALSA](https://www.alsa-project.org/) and [libsamplerate](https://github.com/libsndfile/libsamplerate) | iMac audio pipeline |
| [mdns-sd](https://crates.io/crates/mdns-sd) | Bonjour / mDNS discovery |
| [libc](https://crates.io/crates/libc) | Low-level Rust system interfaces |
| Apple's NullAudio AudioServerPlugIn sample | Foundation of the monitorOS CoreAudio output device |

monitorOS also relies on macOS technologies including **CGVirtualDisplay,
ScreenCaptureKit, Metal, ColorSync and CoreAudio**.

For exact provenance, pinned upstream revisions and license boundaries, see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

Except where otherwise noted, monitorOS source code is licensed under the
[MIT License](LICENSE).

Copyright © 2026 **Eriskhan Geshaev**.

Third-party and adapted components retain their original copyright and license
terms. Hardware-support and kernel components downloaded by the iMac installer
remain licensed under their respective upstream terms.

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for complete third-party
licensing information.

Built with  ❤️ in Portugal  🇵🇹 