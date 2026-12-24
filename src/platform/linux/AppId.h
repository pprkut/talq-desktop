#pragma once

// The name the desktop knows TalQ by: the .desktop file, the icon, the autostart entry and the
// secrets schema all use it. Wayland matches a window to its .desktop file by this and nothing else.
namespace talq::linuxdesktop {
inline constexpr char kAppId[] = "io.github.kalinbogatzevski.talq";
}
