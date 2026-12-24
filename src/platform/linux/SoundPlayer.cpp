#include "platform/linux/SoundPlayer.h"

#include <QAudioFormat>
#include <QAudioSink>
#include <QDebug>
#include <QIODevice>
#include <QMediaDevices>
#include <QPointer>
#include <QStandardPaths>
#include <QtEndian>
#include <cstring>
#include <memory>

namespace talq::sound {

namespace {

struct Pcm {
    QAudioFormat format;
    QByteArray data;
};

// The fmt and data chunks of a RIFF file; an invalid format for anything but 16-bit PCM.
Pcm parseWav(const QByteArray &wav)
{
    Pcm out;
    if (wav.size() < 12 || !wav.startsWith("RIFF") || wav.mid(8, 4) != "WAVE")
        return out;
    const auto *p = reinterpret_cast<const uchar *>(wav.constData());
    qsizetype at = 12;
    while (at + 8 <= wav.size()) {
        const QByteArray id = wav.mid(at, 4);
        const qsizetype size = qMin<qsizetype>(qFromLittleEndian<quint32>(p + at + 4), wav.size() - at - 8);
        const uchar *body = p + at + 8;
        if (id == "fmt " && size >= 16) {
            const quint16 tag = qFromLittleEndian<quint16>(body);
            const quint16 bits = qFromLittleEndian<quint16>(body + 14);
            if (tag != 1 || bits != 16)
                return {};
            out.format.setChannelCount(qFromLittleEndian<quint16>(body + 2));
            out.format.setSampleRate(int(qFromLittleEndian<quint32>(body + 4)));
            out.format.setSampleFormat(QAudioFormat::Int16);
        } else if (id == "data") {
            out.data = wav.mid(at + 8, size);
        }
        at += 8 + size + (size & 1);   // chunks are padded to an even length
    }
    return out;
}

// Hands the samples out once, or for ever.
class PcmSource : public QIODevice
{
public:
    PcmSource(QByteArray data, bool loop) : m_data(std::move(data)), m_loop(loop)
    {
        open(QIODevice::ReadOnly);
    }
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override
    {
        return (m_loop ? m_data.size() : m_data.size() - m_at) + QIODevice::bytesAvailable();
    }

protected:
    qint64 readData(char *out, qint64 max) override
    {
        qint64 done = 0;
        while (done < max && !m_data.isEmpty()) {
            if (m_at == m_data.size()) {
                if (!m_loop)
                    break;
                m_at = 0;
            }
            const qint64 n = qMin<qint64>(max - done, m_data.size() - m_at);
            std::memcpy(out + done, m_data.constData() + m_at, size_t(n));
            m_at += n;
            done += n;
        }
        return done;
    }
    qint64 writeData(const char *, qint64) override { return -1; }

private:
    const QByteArray m_data;
    qint64 m_at = 0;
    const bool m_loop;
};

struct Playing {
    std::unique_ptr<PcmSource> source;
    std::unique_ptr<QAudioSink> sink;   // after source: destroyed first, as it reads from it
};
std::unique_ptr<Playing> g_playing;

} // namespace

void stop()
{
    if (!g_playing)
        return;
    g_playing->sink->disconnect();
    g_playing->sink->stop();
    // Later, not now: stop() can come out of the sink's own stateChanged.
    g_playing->sink.release()->deleteLater();
    g_playing->source.release()->deleteLater();
    g_playing.reset();
}

void play(const QByteArray &wav, bool loop)
{
    stop();
    Pcm pcm = parseWav(wav);
    if (!pcm.format.isValid() || pcm.data.isEmpty()) {
        qWarning() << "SoundPlayer: not a 16-bit PCM WAV";
        return;
    }
    const QAudioDevice out = QMediaDevices::defaultAudioOutput();
    if (out.isNull()) {
        qInfo() << "SoundPlayer: no sound output, staying silent";
        return;
    }
    auto now = std::make_unique<Playing>();
    now->source = std::make_unique<PcmSource>(std::move(pcm.data), loop);
    now->sink = std::make_unique<QAudioSink>(out, pcm.format);
    QAudioSink *sink = now->sink.get();
    g_playing = std::move(now);
    QObject::connect(sink, &QAudioSink::stateChanged, sink, [sink](QAudio::State state) {
        // Idle: everything has been played. Only for the sound that is still the current one.
        if (g_playing && g_playing->sink.get() == sink
            && (state == QAudio::IdleState || state == QAudio::StoppedState))
            stop();
    }, Qt::QueuedConnection);
    sink->start(g_playing->source.get());
}

QString systemMessageSound()
{
    for (const char *ext : {"oga", "ogg", "wav"}) {
        const QString file = QStandardPaths::locate(
            QStandardPaths::GenericDataLocation,
            QStringLiteral("sounds/freedesktop/stereo/message-new-instant.") + QLatin1String(ext));
        if (!file.isEmpty())
            return file;
    }
    return {};
}

} // namespace talq::sound
