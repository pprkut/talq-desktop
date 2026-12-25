#include "core/MediaRequirements.h"

#include <QtGlobal>
#include <gst/gst.h>

namespace talq {

QStringList missingMediaComponents()
{
    auto have = [](const char *f) {
        GstElementFactory *e = gst_element_factory_find(f);
        if (e) { gst_object_unref(e); return true; }
        return false;
    };
    // Every one of these must exist (one representative element per
    // plugin TalQ's publish/subscribe/audio pipelines depend on).
    const char *required[] = {
        "tee","queue","capsfilter","valve","fakesink","funnel",   // coreelements
        "appsrc","appsink",                                       // app
        "decodebin3","uridecodebin3",                             // playback (THE 0.29.5 killer)
        "webrtcbin",                                              // webrtc (publish)
        "webrtcsrc",                                              // rswebrtc (subscribe)
        "rtpbin","rtpjitterbuffer",                               // rtpmanager
        "rtph264pay","rtph264depay","rtpopuspay","rtpopusdepay",  // rtp
        "dtlssrtpenc","dtlssrtpdec",                              // dtls
        "nicesrc","nicesink",                                     // nice
        "srtpenc","srtpdec",                                      // srtp
        "opusenc","opusdec","opusparse",                          // opus + audioparsers
        "audioconvert","audioresample","videoconvert","videorate", // conv/resample/CFR
        "h264parse","jpegdec","level","webrtcdsp",                // parsers/jpeg/meter/aec
    };
    // Hardware-optional capabilities: at least one provider must exist.
    struct Group { const char *label; QStringList alts; };
    const Group groups[] = {
#ifdef Q_OS_WIN
        { "camera capture",       {"mfvideosrc","ksvideosrc"} },
        { "microphone capture",   {"wasapi2src","wasapisrc"} },
        { "speaker output",       {"wasapi2sink","wasapisink","autoaudiosink"} },
        { "H.264 encoder",        {"nvh264enc","qsvh264enc","mfh264enc","x264enc","openh264enc"} },
        { "H.264 decoder",        {"avdec_h264","nvh264dec","qsvh264dec","d3d11h264dec","openh264dec"} },
#else
        { "microphone capture",   {"pulsesrc","autoaudiosrc"} },
        { "speaker output",       {"pulsesink","autoaudiosink"} },
        { "camera capture",       {"v4l2src","pipewiresrc"} },
        { "H.264 encoder",        {"x264enc","vah264enc","vah264lpenc","v4l2h264enc","nvh264enc"} },
        { "H.264 decoder",        {"avdec_h264","openh264dec","vah264dec","v4l2h264dec","v4l2slh264dec","nvh264dec"} },
#endif
        { "VP8/VP9 decoder",      {"vp8dec","vp9dec"} },
    };
    QStringList missing;
    for (const char *f : required)
        if (!have(f)) missing << QString::fromLatin1(f);
    for (const Group &g : groups) {
        bool any = false;
        for (const QString &a : g.alts) if (have(a.toLatin1().constData())) { any = true; break; }
        if (!any) missing << (QString::fromLatin1(g.label) + " (need one of: " + g.alts.join(", ") + ")");
    }
    return missing;
}

} // namespace talq
