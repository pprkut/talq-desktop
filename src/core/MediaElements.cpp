#include "core/MediaElements.h"
#include <gst/base/gstbasesrc.h>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QThread>

namespace talq::media {

namespace {

const char *factoryName(GstElement *e)
{
    GstElementFactory *f = e ? gst_element_get_factory(e) : nullptr;
    const char *name = f ? gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(f)) : nullptr;
    return name ? name : "";
}

bool isOneOf(GstElement *e, const char *a, const char *b)
{
    const char *name = factoryName(e);
    return !g_strcmp0(name, a) || !g_strcmp0(name, b);
}

bool hasProperty(GstElement *e, const char *property)
{
    return e && g_object_class_find_property(G_OBJECT_GET_CLASS(e), property);
}

#ifndef Q_OS_WIN

constexpr char kDefaultMicrophone[] = "@DEFAULT_SOURCE@";
constexpr char kDefaultSpeaker[] = "@DEFAULT_SINK@";
constexpr char kDefaultReference[] = "@DEFAULT_MONITOR@";

// A pulse element whose server answers, in NULL again. A plugin that is installed says nothing about
// a sound server running, and finding out here leaves room for the next element.
GstElement *makePulse(const char *factory, const char *name)
{
    GstElement *e = gst_element_factory_make(factory, name);
    if (!e) return nullptr;
    g_object_set(e, "client-name", "TalQ", nullptr);
    const bool answers = gst_element_set_state(e, GST_STATE_READY) != GST_STATE_CHANGE_FAILURE;
    gst_element_set_state(e, GST_STATE_NULL);
    if (answers) return e;
    qWarning() << "MediaElements: no sound server answers" << factory;
    gst_object_unref(e);
    return nullptr;
}

// Tells the sound server this stream is a conversation: it may route, duck or pick a headset profile
// by that, and lists it under TalQ's name and icon.
void markAsCall(GstElement *pulse)
{
    GstStructure *props = gst_structure_new("props",
        "media.role", G_TYPE_STRING, "phone",
        "application.icon_name", G_TYPE_STRING, "io.github.kalinbogatzevski.talq", nullptr);
    g_object_set(pulse, "stream-properties", props, nullptr);
    gst_structure_free(props);
}

void setPulseDevice(GstElement *e, const QByteArray &id, const char *defaultName)
{
    if (!isOneOf(e, "pulsesrc", "pulsesink")) return;   // the auto elements choose by themselves
    if (!id.isEmpty()) {
        g_object_set(e, "device", id.constData(), nullptr);
        return;
    }
    // A stream opened without a name follows the default from then on. One that plays is moved, and
    // a move needs a name.
    GstState now = GST_STATE_NULL;
    gst_element_get_state(e, &now, nullptr, 0);
    g_object_set(e, "device", now > GST_STATE_READY ? defaultName : nullptr, nullptr);
}

#endif

} // namespace

#ifdef Q_OS_WIN

const char *const kMicrophoneFactories[] = { "wasapi2src", "wasapisrc", "autoaudiosrc", nullptr };
const char *const kSpeakerFactories[] = { "wasapi2sink", "wasapisink", "directsoundsink", "autoaudiosink", nullptr };
const char *const kCameraFactories[] = { "mfvideosrc", "ksvideosrc", nullptr };

GstElement *makeMicrophone(const char *name, const QByteArray &deviceId, Latency latency)
{
    if (GstElement *e = gst_element_factory_make("wasapi2src", name)) {
        // The echo canceller's reference runs with low-latency=TRUE. With the capture at default
        // buffering the two legs were asymmetric: the reference stayed close to real time while the
        // mic sat behind extra device buffering, which inflates the capture<->reference delay AEC3
        // has to model (its delay search window is finite). Measured overnight in a silent room:
        // only ~10.9 dB mean cancellation (healthy AEC3 is 30-40 dB) despite a fully continuous
        // reference (77/82 samples steady at -24.42..-24.43 dB) -- ruling out a starved-reference
        // cause and pointing at delay/convergence instead. low-latency is documented by the plugin
        // itself as "Optimize all settings for lowest latency. Always safe to enable."
        if (latency == Latency::Call) g_object_set(e, "low-latency", TRUE, nullptr);
        if (!deviceId.isEmpty()) g_object_set(e, "device", deviceId.constData(), nullptr);
        return e;
    }
    if (GstElement *e = gst_element_factory_make("wasapisrc", name)) {
        g_object_set(e, "low-latency", FALSE, nullptr);
        if (!deviceId.isEmpty()) g_object_set(e, "device", deviceId.constData(), nullptr);
        return e;
    }
    return gst_element_factory_make("autoaudiosrc", name);
}

GstElement *makeSpeaker(const char *name)
{
    for (const char *const *f = kSpeakerFactories; *f; ++f)
        if (GstElement *e = gst_element_factory_make(*f, name)) {
            if (!g_strcmp0(*f, "wasapisink")) g_object_set(e, "low-latency", FALSE, nullptr);
            return e;
        }
    return nullptr;
}

GstElement *makePlaybackReference(const char *name, const QByteArray &outputDeviceId)
{
    // WASAPI render loopback: what the endpoint emits, after its volume and its effects.
    // low-latency keeps it close to real time; silence-on-device-mute keeps its timeline going
    // while the output is muted.
    GstElement *e = gst_element_factory_make("wasapi2src", name);
    if (!e) return nullptr;
    g_object_set(e, "loopback", TRUE, "low-latency", TRUE, "loopback-silence-on-device-mute", TRUE, nullptr);
    if (!outputDeviceId.isEmpty()) g_object_set(e, "device", outputDeviceId.constData(), nullptr);
    return e;
}

static void setWasapiDevice(GstElement *e, const QByteArray &id)
{
    // NULL for the default, explicitly: leaving the property alone would keep the old endpoint.
    if (hasProperty(e, "device"))
        g_object_set(e, "device", id.isEmpty() ? nullptr : id.constData(), nullptr);
}

void setMicrophoneDevice(GstElement *mic, const QByteArray &id) { setWasapiDevice(mic, id); }
void setSpeakerDevice(GstElement *speaker, const QByteArray &id) { setWasapiDevice(speaker, id); }
void setPlaybackReferenceDevice(GstElement *reference, const QByteArray &id) { setWasapiDevice(reference, id); }

bool switchesDeviceLive(GstElement *e)
{
    // By factory, not by the "device" property: the older elements have one too, without a live switch.
    return isOneOf(e, "wasapi2src", "wasapi2sink");
}

bool isOnDevice(GstElement *, const QByteArray &) { return true; }

GstElement *makeCamera(const char *name, const Camera &camera)
{
    for (const char *const *f = kCameraFactories; *f; ++f)
        if (GstElement *e = gst_element_factory_make(*f, name)) {
            g_object_set(e, "device-index", camera.index, nullptr);
            return e;
        }
    return nullptr;
}

#else

const char *const kMicrophoneFactories[] = { "pulsesrc", "autoaudiosrc", nullptr };
const char *const kSpeakerFactories[] = { "pulsesink", "autoaudiosink", nullptr };
const char *const kCameraFactories[] = { "v4l2src", "pipewiresrc", nullptr };

static constexpr char kPipeWireCamera[] = "pipewire:";

GstElement *makeMicrophone(const char *name, const QByteArray &deviceId, Latency)
{
    // pulsesrc reads in 10 ms pieces as it is: nothing to ask for.
    if (GstElement *e = makePulse("pulsesrc", name)) {
        markAsCall(e);
        setMicrophoneDevice(e, deviceId);
        return e;
    }
    return gst_element_factory_make("autoaudiosrc", name);
}

GstElement *makeSpeaker(const char *name)
{
    if (GstElement *e = makePulse("pulsesink", name)) {
        markAsCall(e);
        // The element's own 200 ms would all be heard as delay in a conversation.
        g_object_set(e, "buffer-time", gint64(60'000), "latency-time", gint64(10'000), nullptr);
        return e;
    }
    return gst_element_factory_make("autoaudiosink", name);
}

GstElement *makePlaybackReference(const char *name, const QByteArray &outputDeviceId)
{
    // Every output has a monitor: a source that gives what the output is playing.
    GstElement *e = makePulse("pulsesrc", name);
    if (e) setPlaybackReferenceDevice(e, outputDeviceId);
    return e;
}

void setMicrophoneDevice(GstElement *mic, const QByteArray &id) { setPulseDevice(mic, id, kDefaultMicrophone); }
void setSpeakerDevice(GstElement *speaker, const QByteArray &id) { setPulseDevice(speaker, id, kDefaultSpeaker); }

void setPlaybackReferenceDevice(GstElement *reference, const QByteArray &id)
{
    // Always by name: a source opened without one is the microphone.
    setPulseDevice(reference, id.isEmpty() ? QByteArray(kDefaultReference) : id + ".monitor", kDefaultReference);
}

bool switchesDeviceLive(GstElement *e)
{
    return isOneOf(e, "pulsesrc", "pulsesink");
}

bool isOnDevice(GstElement *e, const QByteArray &id)
{
    if (id.isEmpty() || !hasProperty(e, "current-device")) return true;
    for (int i = 0; i < 20; ++i) {
        GstState now = GST_STATE_NULL;
        gst_element_get_state(e, &now, nullptr, 0);
        if (now < GST_STATE_PAUSED) return true;   // not open: it will open on the device it was given
        gchar *current = nullptr;
        g_object_get(e, "current-device", &current, nullptr);
        const bool there = id == current;
        g_free(current);
        if (there) return true;
        QThread::msleep(100);
    }
    return false;
}

GstElement *makePipeWireSource(const char *name)
{
    GstElement *e = gst_element_factory_make("pipewiresrc", name);
    if (!e) return nullptr;
    g_object_set(e, "client-name", "TalQ", "provide-clock", FALSE, nullptr);
    // GstBaseSrc holds each picture back until its own time has come: with these times, for as long as
    // the computer has been on. do-timestamp only shifts them by the first, and a desktop's first picture
    // can be an empty one stamped 0. They are live, so there is nothing to wait for. (This is the class
    // of pipewiresrc, which nothing but TalQ uses in this process.)
    GST_BASE_SRC_GET_CLASS(e)->get_times = [](GstBaseSrc *, GstBuffer *, GstClockTime *start, GstClockTime *end) {
        *start = *end = GST_CLOCK_TIME_NONE;
    };
    GstPad *pad = gst_element_get_static_pad(e, "src");
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, [](GstPad *p, GstPadProbeInfo *info, gpointer) {
        GstElement *element = gst_pad_get_parent_element(p);
        GstBuffer *buffer = gst_buffer_make_writable(GST_PAD_PROBE_INFO_BUFFER(info));
        GST_BUFFER_PTS(buffer) = element ? gst_element_get_current_running_time(element) : GST_CLOCK_TIME_NONE;
        GST_BUFFER_DTS(buffer) = GST_CLOCK_TIME_NONE;
        GST_PAD_PROBE_INFO_DATA(info) = buffer;
        if (element) gst_object_unref(element);
        return GST_PAD_PROBE_OK;
    }, nullptr, nullptr);
    gst_object_unref(pad);
    return e;
}

GstElement *makeCamera(const char *name, const Camera &camera)
{
    if (camera.id.startsWith(kPipeWireCamera)) {
        GstElement *e = makePipeWireSource(name);
        if (!e) return nullptr;
        // The element tells PipeWire what kind of stream it is only when the pipeline names a format.
        // Before a decodebin it does not, and a stream of no kind is not connected to anything.
        GstStructure *props = gst_structure_new("props",
            "media.type", G_TYPE_STRING, "Video", "media.category", G_TYPE_STRING, "Capture",
            "media.role", G_TYPE_STRING, "Camera", nullptr);
        g_object_set(e, "target-object", camera.id.constData() + qstrlen(kPipeWireCamera),
                     "stream-properties", props, nullptr);
        gst_structure_free(props);
        return e;
    }
    // Without a camera in the list v4l2src tries /dev/video0 and says what is wrong with it.
    GstElement *e = gst_element_factory_make("v4l2src", name);
    if (e && !camera.id.isEmpty()) g_object_set(e, "device", camera.id.constData(), nullptr);
    return e;
}

QByteArray cameraId(GstDevice *device)
{
    GstCaps *caps = gst_device_get_caps(device);
    bool usable = false;
    for (guint i = 0; caps && i < gst_caps_get_size(caps) && !usable; ++i) {
        const GstStructure *s = gst_caps_get_structure(caps, i);
        if (gst_structure_has_name(s, "image/jpeg")) usable = true;
        if (!gst_structure_has_name(s, "video/x-raw")) continue;
        const gchar *format = gst_structure_get_string(s, "format");   // null: a list of several
        usable = !format || !g_str_has_prefix(format, "GRAY");
    }
    if (caps) gst_caps_unref(caps);
    if (!usable) return {};

    GstStructure *props = gst_device_get_properties(device);
    if (!props) return {};
    // GStreamer's own list and PipeWire's name the device file differently.
    const gchar *path = gst_structure_get_string(props, "api.v4l2.path");
    if (!path && !g_strcmp0(gst_structure_get_string(props, "device.api"), "v4l2"))
        path = gst_structure_get_string(props, "device.path");
    const gchar *node = gst_structure_get_string(props, "node.name");
    QByteArray id;
    if (path) id = path;
    else if (node) id = kPipeWireCamera + QByteArray(node);
    gst_structure_free(props);

    if (!path) return id;
    for (const char *names : { "/dev/v4l/by-id", "/dev/v4l/by-path" })
        for (const QFileInfo &link : QDir(QString::fromLatin1(names)).entryInfoList(QDir::System | QDir::Files, QDir::Name))
            if (link.canonicalFilePath() == QFile::decodeName(id)) return QFile::encodeName(link.filePath());
    return id;
}

#endif

QByteArray deviceOf(GstElement *e)
{
    GParamSpec *p = e ? g_object_class_find_property(G_OBJECT_GET_CLASS(e), "device") : nullptr;
    if (!p || p->value_type != G_TYPE_STRING) return {};
    gchar *device = nullptr;
    g_object_get(e, "device", &device, nullptr);
    const QByteArray id(device);
    g_free(device);
    return id.startsWith("@DEFAULT_") ? QByteArray() : id;
}

} // namespace talq::media
