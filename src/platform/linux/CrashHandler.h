#pragma once

// A crash leaves its signal and a stack trace in the log, then goes on to the system's own handler
// (systemd-coredump keeps the core). The counterpart of the minidump writer in main.cpp.
namespace talq::crash {
void install();
}
