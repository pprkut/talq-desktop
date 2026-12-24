#pragma once

#include <QString>

// What main() sets up differently on Linux, before the application object exists (all but
// useSystemFonts(), which needs it).
namespace talq::startup {

// TalQ's settings, message cache and log are for this user's eyes only, as they are on Windows; where
// home folders are open to everybody the default permissions would not see to that. Temporary files
// (pictures from chats, copies of the log) go to a folder of the user's own instead of /tmp.
void keepFilesPrivate();

// Plugins that come with TalQ rather than with the system's GStreamer (webrtcsrc, which most
// distributions do not package): "gst-plugins" beside the program, or ../lib/talq/gst-plugins when
// it is installed. They are added to the system's, never put in their place.
void addOwnMediaPlugins();

// A file for the running instance (its lock, its socket): in the user's runtime folder, so that
// two users of one computer never meet.
QString runtimeFile(const QString &name);

// Where talq_debug.log lives. The same folder as TalQ's other data; asked for by a name of its own
// because the application's name is not set yet when the log is opened.
QString logDir();

// The interface asks for fonts that come with Windows: "Segoe Fluent Icons" for its icons and
// Consolas for fixed-width text. Gives those names something to stand for.
void useSystemFonts();

} // namespace talq::startup
