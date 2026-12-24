#pragma once

#include <QStringList>

// The GStreamer elements a call cannot do without. TalQ links GStreamer directly, and webrtcsrc
// (Rust) aborts the whole process, past every handler, when it does not find an element it needs
// (this is how 0.29.5 killed the called party: decodebin3 was not deployed). So what is missing has
// to be known before the first call.
//
// On Windows the installer brings every plugin, so a gap means a broken installation and main.cpp
// refuses to start. On Linux the plugins come from packages of their own, some of them optional:
// there TalQ runs without calls and says what is missing (CallManager::callsUnavailableReason).
namespace talq {

// Empty when calls can work. Call after gst_init().
QStringList missingMediaComponents();

} // namespace talq
