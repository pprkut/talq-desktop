// AudioDeviceLog.h for Linux: what the sound server says about its devices, through GStreamer's
// PulseAudio device provider (PipeWire answers it as well). The provider is one object per process
// and MediaDeviceManager's hotplug monitor keeps it running, so its list is current and cheap.
#include "core/AudioDeviceLog.h"

#include <QDebug>
#include <QMetaObject>
#include <QObject>
#include <QStringList>

#include <atomic>
#include <mutex>
#include <vector>

#include <gst/gst.h>

namespace talq {

namespace {

struct Device {
    QString id;       // MediaDevice::id: the sound server's name for it
    QString name;
    QString bus;      // "pci", "usb", "bluetooth", "platform"; empty when unknown
    bool render = false;
    bool monitor = false;   // what an output plays, offered as a source: not a microphone
    bool isDefault = false;
};

GstDeviceProvider *soundServer()
{
    return gst_device_provider_factory_get_by_name("pulsedeviceprovider");
}

// The server's names say where a device is ("alsa_input.usb-...", "bluez_input..."), for the servers
// that leave device.bus out.
QString busOf(const GstStructure *props, const QString &id)
{
    if (const gchar *bus = props ? gst_structure_get_string(props, "device.bus") : nullptr)
        return QString::fromUtf8(bus);
    if (id.startsWith(QLatin1String("bluez"))) return QStringLiteral("bluetooth");
    for (const char *bus : {"pci", "usb", "platform"})
        if (id.section(QLatin1Char('.'), 1).startsWith(QLatin1String(bus) + QLatin1Char('-')))
            return QLatin1String(bus);
    return {};
}

Device describe(GstDevice *dev)
{
    Device out;
    gchar *text = nullptr;
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(dev), "internal-name"))
        g_object_get(dev, "internal-name", &text, nullptr);
    out.id = QString::fromUtf8(text);
    g_free(text);
    text = gst_device_get_display_name(dev);
    out.name = QString::fromUtf8(text);
    g_free(text);
    out.render = gst_device_has_classes(dev, "Audio/Sink");
    GstStructure *props = gst_device_get_properties(dev);
    out.bus = busOf(props, out.id);
    if (props) {
        gboolean isDefault = FALSE;
        gst_structure_get_boolean(props, "is-default", &isDefault);
        out.isDefault = isDefault;
        out.monitor = !g_strcmp0(gst_structure_get_string(props, "device.class"), "monitor");
        gst_structure_free(props);
    }
    return out;
}

std::vector<Device> devices()
{
    std::vector<Device> out;
    GstDeviceProvider *server = soundServer();
    if (!server) return out;
    GList *list = gst_device_provider_get_devices(server);
    for (GList *l = list; l; l = l->next) out.push_back(describe(GST_DEVICE(l->data)));
    g_list_free_full(list, gst_object_unref);
    gst_object_unref(server);
    return out;
}

Device find(const QString &id, bool render)
{
    // The server's default input can be a monitor when somebody chose that; it is still the default.
    for (const Device &d : devices())
        if (d.render == render && (id.isEmpty() ? d.isDefault : d.id == id)) return d;
    return {};
}

} // namespace

QString describeDefaultAudioEndpoints()
{
    QStringList parts;
    for (const bool render : {false, true}) {
        const Device d = find({}, render);
        const QString shown = d.id.isEmpty()
            ? QStringLiteral("none")
            : QStringLiteral("\"%1\" %2 bus=%3").arg(d.name, d.id, d.bus.isEmpty() ? QStringLiteral("?") : d.bus);
        parts << (render ? QStringLiteral("render=") : QStringLiteral("capture=")) + shown;
    }
    return parts.join(QStringLiteral("; "));
}

QString audioEndpointFriendlyName(const QByteArray &endpointId, bool render)
{
    return find(QString::fromUtf8(endpointId), render).name;
}

CaptureEndpointInfo describeCaptureEndpoint(const QByteArray &endpointId, bool)
{
    CaptureEndpointInfo info;
    const Device d = find(QString::fromUtf8(endpointId), /*render=*/false);
    if (d.id.isEmpty()) return info;
    info.found = true;
    info.name = d.name;
    info.bus = d.bus;
    info.bluetoothBus = d.bus == QLatin1String("bluetooth");
    info.usbBus = d.bus == QLatin1String("usb");
    // The computer's own sound hardware. A virtual source has no bus: what is behind it is not known.
    info.pcContainer = d.bus == QLatin1String("pci") || d.bus == QLatin1String("platform");
    info.containerKnown = info.pcContainer;
    return info;
}

struct DefaultAudioDeviceWatch::Impl {
    // What the bus callback works on. It can still be running, or have queued a call, when stop()
    // returns, so it holds a share of this and nothing of the watch.
    struct Cell {
        std::mutex mx;
        QObject *context = nullptr;   // null once stopped
        std::function<void(const QString &)> onChange;
        std::atomic<bool> alive{true};
    };
    std::shared_ptr<Cell> cell = std::make_shared<Cell>();
    GstDeviceProvider *server = nullptr;
    GstBus *bus = nullptr;
    gulong handler = 0;
};

DefaultAudioDeviceWatch::DefaultAudioDeviceWatch() = default;
DefaultAudioDeviceWatch::~DefaultAudioDeviceWatch() { stop(); }

bool DefaultAudioDeviceWatch::start(QObject *context, std::function<void(const QString &)> onChange)
{
    if (d || !context || !onChange) return false;
    GstDeviceProvider *server = soundServer();
    if (!server) return false;
    if (!gst_device_provider_start(server)) {   // counted: the hotplug monitor's own start stays
        gst_object_unref(server);
        qWarning() << "[AUDDEV] default audio device watch unavailable (no sound server)";
        return false;
    }
    d = std::make_unique<Impl>();
    d->server = server;
    d->cell->context = context;
    d->cell->onChange = std::move(onChange);
    d->bus = gst_device_provider_get_bus(server);
    // The signal, not a sync handler: the bus has room for one handler, and others listen as well.
    gst_bus_enable_sync_message_emission(d->bus);
    using CellPtr = std::shared_ptr<Impl::Cell>;
    d->handler = g_signal_connect_data(d->bus, "sync-message::device-changed",
        G_CALLBACK(+[](GstBus *, GstMessage *msg, gpointer user) {
            GstDevice *now = nullptr;
            gst_message_parse_device_changed(msg, &now, nullptr);
            if (!now) return;
            const Device dev = describe(now);
            gst_object_unref(now);
            if (!dev.isDefault) return;
            const QString what = dev.render ? QStringLiteral("render/console") : QStringLiteral("capture/console");
            const CellPtr cell = *static_cast<CellPtr *>(user);
            std::lock_guard<std::mutex> lk(cell->mx);
            if (!cell->context) return;
            QMetaObject::invokeMethod(cell->context, [cell, what]() {
                if (cell->alive.load()) cell->onChange(what);
            }, Qt::QueuedConnection);
        }),
        new CellPtr(d->cell), [](gpointer user, GClosure *) { delete static_cast<CellPtr *>(user); },
        GConnectFlags(0));
    return true;
}

void DefaultAudioDeviceWatch::stop()
{
    if (!d) return;
    {
        std::lock_guard<std::mutex> lk(d->cell->mx);
        d->cell->context = nullptr;
        d->cell->alive.store(false);
    }
    g_signal_handler_disconnect(d->bus, d->handler);
    gst_bus_disable_sync_message_emission(d->bus);
    gst_object_unref(d->bus);
    gst_device_provider_stop(d->server);
    gst_object_unref(d->server);
    d.reset();
}

} // namespace talq
