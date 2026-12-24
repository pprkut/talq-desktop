#pragma once

// "Start with the computer": an entry in ~/.config/autostart (the XDG Autostart specification),
// where Windows has a value under the Run key.
namespace talq::autostart {
bool isEnabled();
bool setEnabled(bool on);
}
