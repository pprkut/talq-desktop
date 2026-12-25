#pragma once

#include <QString>
#include <QVector>

// The graphics cards as the kernel lists them (/sys/class/drm). What DXGI's adapters are on Windows.
namespace talq::gpu {

struct Card {
    QString name;     // "Intel Iris Xe Graphics", or the driver's name where there is no PCI id (ARM boards)
    QString id;       // "8086:9a49", or the device tree's "brcm,bcm2711-vc5"
    QString driver;   // "i915"
};

QVector<Card> cards();

// Changes when a card, the kernel, GStreamer or a video driver does. Empty without a card.
QString signature();

} // namespace talq::gpu
