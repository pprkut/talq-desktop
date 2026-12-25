#!/bin/bash
# build-webrtc-plugins.sh [folder]: builds the two GStreamer plugins calls need that Ubuntu and
# Debian do not package, from gst-plugins-rs (MPL-2.0) as published on crates.io:
#
#   rswebrtc   webrtcsrc, which receives the other side of a call
#   rsrtp      rtpgccbwe, which fits the picture to the connection
#
# TalQ looks for them in "gst-plugins" beside its program file and in ../lib/talq/gst-plugins, so the
# default folder suits a TalQ run from "build". Needs curl, cargo (Rust 1.92 or later), a C compiler and the
# development packages of build-deps-ubuntu.txt.
set -euo pipefail

version=0.15.4
declare -A sha256=(
    [gst-plugin-webrtc]=109f4436f64ad986eac95b5a17995ea110d19bfad65b5b9cddca80af012b5e79
    [gst-plugin-rtp]=7a3b08f5de8474a907c9ecd4dd9fae331ba099c2246ef1661e14aab0cf3cca23
)

here=$(cd "$(dirname "$0")/../.." && pwd)
into=${1:-$here/build/gst-plugins}
mkdir -p "$into"
into=$(cd "$into" && pwd)
work=${TALQ_PLUGIN_BUILD_DIR:-$here/build/webrtc-plugins}
mkdir -p "$work"
cd "$work"

fetch() {
    [ -d "$1-$version" ] && return
    curl -sSfL -o "$1.crate" "https://static.crates.io/crates/$1/$1-$version.crate"
    echo "${sha256[$1]}  $1.crate" | sha256sum -c --quiet
    tar xzf "$1.crate"
}

export CARGO_TARGET_DIR=$work/target
fetch gst-plugin-webrtc
fetch gst-plugin-rtp
# Without the features for hosted services (AWS, LiveKit, ...); rustls with ring, which needs neither
# cmake nor assembler tools.
(cd gst-plugin-webrtc-$version &&
    cargo rustc --locked --release --lib --no-default-features --features rustls-ring --crate-type cdylib)
(cd gst-plugin-rtp-$version && cargo rustc --locked --release --lib --crate-type cdylib)

install -m 644 target/release/libgstrswebrtc.so target/release/libgstrsrtp.so "$into/"
echo "Installed in $into"
