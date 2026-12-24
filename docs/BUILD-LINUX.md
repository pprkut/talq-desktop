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
websockets, multimedia, svg), GStreamer (core, base and bad plugins), md4c, OpenSSL and, optionally,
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
