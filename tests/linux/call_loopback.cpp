// A call inside one process: the real PublishPipeline sends to the real SubscribeWebrtcSrc over
// WebRTC, without a server between them. The microphones and speakers are those of
// sound-session.sh, which is how this is run. Each microphone hears a tone of its own, and the test
// listens to what comes out of each output.
//
//   tests/linux/sound-session.sh build/talq-call-loopback [part of a check's name]

#include "core/AudioDeviceLog.h"
#include "core/MediaDeviceManager.h"
#include "core/MediaElements.h"
#include "core/MediaRequirements.h"
#include "core/PublishPipeline.h"
#include "core/SubscribeWebrtcSrc.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QProcess>
#include <QSettings>
#include <QTimer>

#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

#include <gst/app/gstappsink.h>
#include <gst/gst.h>

namespace {

constexpr double kTone1 = 440.0;   // what mic1 hears
constexpr double kTone2 = 1000.0;  // what mic2 hears
int failures = 0;

bool check(bool ok, const QString &what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
    std::fflush(stdout);
    if (!ok) ++failures;
    return ok;
}

void spin(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

bool waitFor(const std::function<bool()> &done, int ms)
{
    QElapsedTimer t;
    t.start();
    while (!done()) {
        if (t.elapsed() > ms) return false;
        spin(50);
    }
    return true;
}

GstElement *play(const QString &description)
{
    GstElement *p = gst_parse_launch(qPrintable(description), nullptr);
    gst_element_set_state(p, GST_STATE_PLAYING);
    return p;
}

void end(GstElement *p)
{
    gst_element_set_state(p, GST_STATE_NULL);
    gst_object_unref(p);
}

// What an output is playing: the share of a tone in the last quarter of a second. "dont-reconnect"
// keeps it there: PipeWire has a stream opened on the default device follow the default later.
class Listener
{
public:
    explicit Listener(const QString &output)
        : m_pipeline(play(QStringLiteral(
              "pulsesrc device=%1.monitor stream-properties=\"props,node.dont-reconnect=(string)true\" ! audioconvert ! audioresample "
              "! audio/x-raw,format=F32LE,rate=48000,channels=1 ! appsink name=out sync=false").arg(output)))
    {
        m_sink = gst_bin_get_by_name(GST_BIN(m_pipeline), "out");
        GstAppSinkCallbacks cb = {};
        cb.new_sample = [](GstAppSink *sink, gpointer user) {
            GstSample *sample = gst_app_sink_pull_sample(sink);
            GstMapInfo map;
            GstBuffer *buf = gst_sample_get_buffer(sample);
            if (gst_buffer_map(buf, &map, GST_MAP_READ)) {
                static_cast<Listener *>(user)->add(reinterpret_cast<const float *>(map.data), map.size / sizeof(float));
                gst_buffer_unmap(buf, &map);
            }
            gst_sample_unref(sample);
            return GST_FLOW_OK;
        };
        gst_app_sink_set_callbacks(GST_APP_SINK(m_sink), &cb, this, nullptr);
    }
    ~Listener()
    {
        gst_element_set_state(m_pipeline, GST_STATE_NULL);
        gst_object_unref(m_sink);
        gst_object_unref(m_pipeline);
    }

    // Amplitude of `hz` in dBFS (Goertzel).
    double level(double hz)
    {
        std::lock_guard<std::mutex> lk(m_mx);
        if (m_heard.size() < kWindow) return -200;
        const double k = 2 * std::cos(2 * M_PI * hz / 48000);
        double a = 0, b = 0;
        for (const float x : m_heard) { const double c = x + k * a - b; b = a; a = c; }
        const double amplitude = 2 * std::sqrt(std::max(0.0, a * a + b * b - k * a * b)) / kWindow;
        return amplitude > 1e-10 ? 20 * std::log10(amplitude) : -200;
    }
    bool hears(double hz) { return level(hz) > -45; }

private:
    static constexpr size_t kWindow = 12000;
    void add(const float *x, size_t n)
    {
        std::lock_guard<std::mutex> lk(m_mx);
        m_heard.insert(m_heard.end(), x, x + n);
        if (m_heard.size() > kWindow) m_heard.erase(m_heard.begin(), m_heard.end() - kWindow);
    }
    GstElement *m_pipeline;
    GstElement *m_sink;
    std::mutex m_mx;
    std::vector<float> m_heard;
};

// A sender and a receiver, joined.
struct Call {
    PublishPipeline pub;
    std::unique_ptr<SubscribeWebrtcSrc> sub = std::make_unique<SubscribeWebrtcSrc>(QStringLiteral("loopback"));
    QTimer poll;
    QStringList errors;
    int offers = 0;
    bool micSwitchFailed = false;
    bool silentMic = false;

    Call()
    {
        QObject::connect(&poll, &QTimer::timeout, &pub, &PublishPipeline::pollBus);
        QObject::connect(&pub, &PublishPipeline::localOfferReady, &pub, [this](const QString &sdp) {
            ++offers;
            // What the media server does: name the video's sender in the offer it passes on.
            const QString line = QStringLiteral("a=ssrc:%1 cname:video\r\n").arg(pub.videoSsrc());
            QString named = sdp;
            const int at = named.indexOf(QLatin1String("a=mid:video"));
            if (at >= 0) named.insert(at, line);
            sub->setRemoteOffer(named);
        });
        QObject::connect(sub.get(), &SubscribeWebrtcSrc::localAnswerReady, &pub, &PublishPipeline::setRemoteAnswer);
        QObject::connect(&pub, &PublishPipeline::iceCandidateReady, sub.get(), &SubscribeWebrtcSrc::addIceCandidate);
        QObject::connect(sub.get(), &SubscribeWebrtcSrc::iceCandidateReady, &pub, &PublishPipeline::addIceCandidate);
        QObject::connect(&pub, &PublishPipeline::error, &pub, [this](const QString &e) { errors << e; });
        QObject::connect(sub.get(), &SubscribeWebrtcSrc::error, &pub, [this](const QString &e) { errors << e; });
        QObject::connect(&pub, &PublishPipeline::audioError, &pub, [this] { silentMic = true; });
        QObject::connect(&pub, &PublishPipeline::micSwitchFailed, &pub, [this] { micSwitchFailed = true; });
        // One stream, as to a weak machine: without a server nobody picks one of three.
        pub.setGpuClass(talq::GpuClass::Software);
    }

    bool start(const QString &mic, const QString &speaker)
    {
        poll.start(20);
        return sub->start({}, {}, speaker) && pub.start({}, {}, mic);
    }

    ~Call()
    {
        poll.stop();
        pub.stop();
        sub->stop();
        spin(300);   // the teardowns finish on threads of their own
    }
};

void pactl(const QStringList &args)
{
    QProcess::execute(QStringLiteral("pactl"), args);
}

// ---- The checks -----------------------------------------------------------------------------------

void devices()
{
    MediaDeviceManager m;
    m.refresh();
    QStringList in, out;
    for (const MediaDevice &d : m.audioInputs()) in << d.id;
    for (const MediaDevice &d : m.audioOutputs()) out << d.id;
    in.sort();
    out.sort();
    check(in == QStringList({"mic1", "mic2"}), "the microphones, without what the outputs play: " + in.join(' '));
    check(out == QStringList({"out1", "out2", "voice1", "voice2"}), "each output once: " + out.join(' '));
    check(m.audioInputNames().contains("Microphone1"), "their names: " + m.audioInputNames().join(' '));
    check(talq::audioEndpointFriendlyName("out2", true) == "Speakers2", "the name of an output by its id");
    const QString defaults = talq::describeDefaultAudioEndpoints();
    check(defaults.contains("mic1") && defaults.contains("out1"), "the defaults: " + defaults);
}

void call()
{
    Listener out1("out1"), out2("out2");
    Call c;
    c.pub.setEchoCancellation(true);
    c.pub.setFarEndOutputDevice({});
    if (!check(c.start("mic1", {}), "the pipelines start")) return;
    check(waitFor([&] { return out1.hears(kTone1); }, 15000), "the default output plays what the microphone hears");
    check(!out1.hears(kTone2) && !out2.hears(kTone1), "and nothing else");

    check(c.pub.aecPlayoutActive(), "the echo canceller has its reference");
    check(waitFor([&] { return c.pub.aecReferenceAgeMs() >= 0; }, 5000), "which delivers");

    check(c.pub.switchMicrophoneInPlace("mic2"), "switching the microphone in the call");
    check(waitFor([&] { return out1.hears(kTone2) && !out1.hears(kTone1); }, 6000), "the other microphone is heard");
    check(c.pub.switchMicrophoneInPlace({}), "back to the default microphone");
    check(waitFor([&] { return out1.hears(kTone1) && !out1.hears(kTone2); }, 6000), "which is heard again");

    c.sub->setAudioOutputDevice("out2");
    check(waitFor([&] { return out2.hears(kTone1) && !out1.hears(kTone1); }, 6000), "switching the output moves the sound");
    c.sub->setAudioOutputDevice({});
    check(waitFor([&] { return out1.hears(kTone1) && !out2.hears(kTone1); }, 6000), "and back to the default");

    pactl({"set-default-sink", "out2"});
    check(waitFor([&] { return out2.hears(kTone1) && !out1.hears(kTone1); }, 6000), "a new default output is followed");
    spin(3000);
    check(c.pub.aecReferenceAgeMs() >= 0 && c.pub.aecReferenceAgeMs() < 1000,
          QStringLiteral("by the echo canceller's reference as well (%1 ms old)").arg(c.pub.aecReferenceAgeMs()));
    pactl({"set-default-sink", "out1"});
    check(waitFor([&] { return out1.hears(kTone1); }, 6000), "and back");

    c.pub.setMuted(true);
    check(waitFor([&] { return !out1.hears(kTone1); }, 3000), "muted is silent");
    c.pub.setMuted(false);
    check(waitFor([&] { return out1.hears(kTone1); }, 3000), "unmuted is heard");

    check(c.offers == 1, QStringLiteral("all of it on one offer (%1)").arg(c.offers));
    check(c.errors.isEmpty(), "no error: " + c.errors.join("; "));

    c.pub.switchMicrophoneInPlace("no-such-microphone");
    check(waitFor([&] { return c.micSwitchFailed; }, 8000), "a microphone that is not there is reported");
}

void missingMicrophone()
{
    Listener out1("out1");
    Call c;
    if (!check(c.start("no-such-microphone", {}), "a call with an unplugged microphone starts")) return;
    check(waitFor([&] { return out1.hears(kTone1); }, 15000), "on the default one");
    check(!c.silentMic && c.errors.isEmpty(), "without an error: " + c.errors.join("; "));
}

void noSoundServer()
{
    qputenv("PULSE_SERVER", "unix:/nowhere");
    qputenv("PIPEWIRE_REMOTE", "nowhere");
    Call c;
    QString ice;
    QObject::connect(&c.pub, &PublishPipeline::iceStateChanged, &c.pub, [&ice](const QString &s) { ice = s; });
    if (!check(c.start({}, {}), "a call without any sound starts")) return;
    check(waitFor([&] { return ice == "connected" || ice == "completed"; }, 15000), "and connects");
    spin(2000);
    check(c.errors.isEmpty(), "without an error: " + c.errors.join("; "));
}

} // namespace

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    if (!qEnvironmentVariableIsSet("TALQ_SOUND_SESSION")) {
        std::fputs("Run this through tests/linux/sound-session.sh.\n", stderr);
        return 2;
    }
    gst_init(&argc, &argv);
    QGuiApplication app(argc, argv);

    const QStringList missing = talq::missingMediaComponents();
    if (!check(missing.isEmpty(), "every media component is installed: " + missing.join(", "))) return 1;

    // Noise suppression takes a steady tone for noise.
    QSettings s("TalQ", "TalQ");
    s.setValue("Audio/noiseSuppression", false);
    s.setValue("Audio/audioAutoGainControl", false);
    s.sync();

    GstElement *voices = play(QStringLiteral(
        "audiotestsrc is-live=true volume=0.3 freq=%1 ! audioconvert ! pulsesink device=voice1 "
        "audiotestsrc is-live=true volume=0.3 freq=%2 ! audioconvert ! pulsesink device=voice2").arg(kTone1).arg(kTone2));

    const struct { const char *name; void (*run)(); } all[] = {
        {"devices", devices}, {"call", call}, {"missing-microphone", missingMicrophone},
        {"no-sound-server", noSoundServer},
    };
    const QString only = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    for (const auto &t : all) {
        if (!QString::fromLatin1(t.name).contains(only)) continue;
        std::printf("-- %s\n", t.name);
        t.run();
    }
    end(voices);
    std::printf("%d failed\n", failures);
    return failures ? 1 : 0;
}
