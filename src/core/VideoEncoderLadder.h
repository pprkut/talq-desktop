#pragma once

#include <QtGlobal>

// The H.264 encoders TalQ knows, most wanted first and null-terminated. The last is software and
// always works; the others are hardware, tried out by HwEncoderProbe. One list, so the encoder that
// is built, the one that is warmed up, the ones that are probed and the ones that count for the GPU
// class cannot differ.
//
//   Windows  NVENC, Quick Sync, Media Foundation (AMD reaches us through it)
//   Linux    NVENC, VA-API (Intel, AMD), VA-API's low-power entry point (the only one on newer Intel),
//            V4L2 stateful codecs (Raspberry Pi 4 and older, Qualcomm and other ARM boards)
inline constexpr const char *kH264EncoderLadder[] = {
#ifdef Q_OS_WIN
    "nvh264enc", "qsvh264enc", "mfh264enc",
#else
    "nvh264enc", "vah264enc", "vah264lpenc", "v4l2h264enc",
#endif
    "x264enc", nullptr
};
inline constexpr char kSoftwareH264Encoder[] = "x264enc";
