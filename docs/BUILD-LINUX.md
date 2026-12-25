# Building TalQ on Linux

On x86-64 and on 64-bit ARM, by the same steps. There are no packages yet.

TalQ needs a recent Qt 6 and GStreamer 1.24 or later. The Windows build uses Qt 6.10 and
GStreamer 1.28; Ubuntu 26.04 ships the same versions and is what the port is built and tested on.

## Install the dependencies

On Ubuntu 26.04 or a Debian with a recent enough Qt:

```bash
sudo apt install $(sed 's/#.*//' scripts/linux/build-deps-ubuntu.txt)
```

Elsewhere, install the development packages of the same projects: Qt 6 (base, its private headers,
websockets, multimedia, svg, D-Bus), libsecret, GStreamer (core, base and bad plugins), md4c, OpenSSL and, optionally,
ONNX Runtime for the background blur.

## Build

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build --target talq
```

GStreamer and ONNX Runtime are found with pkg-config; `GSTREAMER_ROOT` is for the Windows build only.
`-DTALQ_BG_ORT=OFF` leaves ONNX Runtime out even when it is installed.

## Run

What TalQ needs besides the libraries it is linked with:

```bash
sudo apt install $(sed 's/#.*//' scripts/linux/run-deps-ubuntu.txt)
```

Calls need two more GStreamer plugins, `rswebrtc` and `rsrtp` from gst-plugins-rs. Ubuntu and Debian do
not package them. This builds them (with `cargo`, in a few minutes) into `build/gst-plugins`, where a
TalQ started from `build` finds them:

```bash
scripts/linux/build-webrtc-plugins.sh
```

An installed TalQ also looks in `lib/talq/gst-plugins` beside its `bin`. Without them, or when another
part is missing, TalQ still starts for the chat and names what is missing on its Home page.

## Test

`-DTALQ_BUILD_TESTS=ON` builds a test that makes a call inside one process, from TalQ's own sender to its
own receiver. It brings its own sound system and screens, so it does not touch those of your desktop, and
needs `scripts/linux/test-deps-ubuntu.txt` for that:

```bash
GST_PLUGIN_PATH=$PWD/build/gst-plugins ctest --test-dir build --output-on-failure
```

## Install

```bash
sudo cmake --install build --prefix /usr/local
```

This adds the menu entry and the icon as well. Desktops find a window's icon, and the name shown with its
notifications, through that entry.

## What works

Chat, audio calls, video calls and screen sharing work.

Some things depend on the desktop:

- **Passwords** are kept in the desktop's password store through the Secret Service (GNOME Keyring,
  KWallet, KeePassXC). Without one TalQ never writes the password to a file; you sign in again after a
  restart.
- **Notifications**: on Wayland an application cannot place its own pop-ups on the screen, so TalQ
  always uses the desktop's notifications there. On X11 you can choose in Settings.
- **Away after a while**: works on X11 and on GNOME and Cinnamon. Other Wayland desktops do not tell
  applications how long you have been away, so there TalQ goes by the screen lock.
- **Sound** goes through PipeWire or PulseAudio. Without either, GStreamer picks a device by itself, and
  choosing one in TalQ and the echo cancelling are not available. When you choose the device that is the
  system's default at that moment, PipeWire goes on following the default.
- **The camera** is opened directly (V4L2), or through PipeWire when only PipeWire has it, as with the
  camera modules of ARM boards and newer laptops.
- **Video on the graphics card**: TalQ sends with NVIDIA's encoder, VA-API (Intel, AMD) or the encoder of
  an ARM board (V4L2), whichever works, and otherwise on the processor. VA-API needs the driver of your
  card, `intel-media-va-driver` or `mesa-va-drivers`. The Home page shows what is in use.
- **Screen sharing** goes through xdg-desktop-portal: your desktop asks what to share, and TalQ gets
  only that. GNOME, KDE and the wlroots desktops (Sway, Hyprland) have it, each in a package of its own
  such as `xdg-desktop-portal-gnome`. On an X11 desktop without it TalQ reads the screen directly and
  offers whole screens only. The border around a shared screen is Windows only.
- **Updates** come from wherever you installed TalQ; it does not look for them itself.

### On ARM boards

- **The hardware encoder** is used where the kernel offers it as a V4L2 "stateful" encoder and GStreamer
  makes a `v4l2h264enc` of it, as on the Raspberry Pi 4. This lists what your board has:

  ```bash
  gst-inspect-1.0 | grep v4l2
  ```

- **Without one**, as on the Raspberry Pi 5, TalQ encodes on the processor and lowers the picture size to
  what it takes a weak computer to be. Settings, Screen sharing, More has "Graphics performance" when
  that is wrong.
- **The camera module** of a board comes through libcamera. PipeWire needs its plugin for that,
  `libspa-0.2-libcamera` on Ubuntu and Debian.

The settings are in `~/.config/TalQ`, the message cache and the log in `~/.local/share/TalQ`.
