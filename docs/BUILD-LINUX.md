# Building TalQ on Linux

The Linux port is in progress, in stages:
[talq-desktop#2](https://github.com/kalinbogatzevski/talq-desktop/issues/2).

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

## Install

```bash
sudo cmake --install build --prefix /usr/local
```

This adds the menu entry and the icon as well. Desktops find a window's icon, and the name shown with its
notifications, through that entry.

## What works

Chat works. Calls do not yet: the call buttons are off, and TalQ says so when somebody calls you.

Some things depend on the desktop:

- **Passwords** are kept in the desktop's password store through the Secret Service (GNOME Keyring,
  KWallet, KeePassXC). Without one TalQ never writes the password to a file; you sign in again after a
  restart.
- **Notifications**: on Wayland an application cannot place its own pop-ups on the screen, so TalQ
  always uses the desktop's notifications there. On X11 you can choose in Settings.
- **Away after a while**: works on X11 and on GNOME and Cinnamon. Other Wayland desktops do not tell
  applications how long you have been away, so there TalQ goes by the screen lock.
- **Updates** come from wherever you installed TalQ; it does not look for them itself.

The settings are in `~/.config/TalQ`, the message cache and the log in `~/.local/share/TalQ`.
