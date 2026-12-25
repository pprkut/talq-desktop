#pragma once

#include <QByteArray>
#include <QtGlobal>
#include <gst/gst.h>

// Which GStreamer elements reach the microphone, the speakers and the camera on this system, and how a device is
// named to them. The pipelines ask here and name no such element themselves, so a system is added in
// one place.
//
//   Windows  wasapi2src / wasapi2sink, then the older WASAPI and DirectSound elements; for the camera
//            mfvideosrc, then ksvideosrc
//   Linux    pulsesrc / pulsesink, which PipeWire serves as well; without a sound server whatever
//            GStreamer's auto elements find (ALSA, JACK). For the camera v4l2src, and pipewiresrc for
//            one that only PipeWire has (libcamera's, on many ARM boards and newer laptops)
//
// A device id is MediaDevice::id as MediaDeviceManager lists it. Empty is the system's default.

namespace talq::media {

// The names, most wanted first and null-terminated: for the warm-up, the requirements check and the
// diagnostics. The first is the one a call normally uses.
extern const char *const kMicrophoneFactories[];
extern const char *const kSpeakerFactories[];
extern const char *const kCameraFactories[];

enum class Latency {
    Call,      // as short as the system does well: what a call wants
    Default,   // the element's own setting
};

// A microphone, a speaker: the first element of the ladder that exists (on Linux: and reaches a sound
// server). Floating, in NULL. nullptr when the system has none.
GstElement *makeMicrophone(const char *name, const QByteArray &deviceId, Latency latency);
GstElement *makeSpeaker(const char *name);

// What an output device is playing right now, as a source: the reference of the echo canceller.
// nullptr when this system cannot give it.
GstElement *makePlaybackReference(const char *name, const QByteArray &outputDeviceId);

// Point an element made above at a device. The element keeps what it was given while it is stopped;
// see switchesDeviceLive() for one that plays. May block on the sound system: not on the Qt thread
// for an element that is open.
void setMicrophoneDevice(GstElement *mic, const QByteArray &deviceId);
void setSpeakerDevice(GstElement *speaker, const QByteArray &deviceId);
void setPlaybackReferenceDevice(GstElement *reference, const QByteArray &outputDeviceId);

// Whether the element changes to another device while it plays, without a rebuild.
bool switchesDeviceLive(GstElement *element);

// After a live switch: whether the element really is on `deviceId`. Windows reports a failed switch
// as an ERROR on the bus; a PulseAudio server refuses one without a word, so there it is asked, for up
// to two seconds. True for the default device and where there is nothing to ask. Not on the Qt thread.
bool isOnDevice(GstElement *element, const QByteArray &deviceId);

// The device the element was given: empty for the default, or when it takes none.
QByteArray deviceOf(GstElement *element);

// A camera, both ways a system may name one.
struct Camera {
    int index = 0;    // Windows: its place in the system's list
    QByteArray id;    // Linux: MediaDevice::id. Empty: the first there is
};

// Not linked and in NULL, floating. nullptr when the element is not installed.
GstElement *makeCamera(const char *name, const Camera &camera);

#ifndef Q_OS_WIN
// The id makeCamera() takes for a camera the device monitor lists: its device file under a name that
// stays the same when cameras are plugged in another order, or "pipewire:<node>". Empty when TalQ
// cannot use it: no picture formats it knows, or only the infrared sensor of a face login.
QByteArray cameraId(GstDevice *device);

// pipewiresrc on the time of the pipeline. By itself it stamps its pictures with the time since the
// computer started, and offers the pipeline a clock that stands at 0 until its stream runs and jumps
// then. Floating, in NULL; nullptr when the element is not installed.
GstElement *makePipeWireSource(const char *name);
#endif

} // namespace talq::media
