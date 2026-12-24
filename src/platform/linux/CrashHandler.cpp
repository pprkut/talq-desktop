#include "platform/linux/CrashHandler.h"

#include <csignal>
#include <cstring>
#include <execinfo.h>
#include <initializer_list>
#include <unistd.h>

namespace talq::crash {

namespace {

// A stack overflow leaves no room to run a handler on, so it gets a stack of its own.
alignas(16) char g_stack[64 * 1024];

void put(const char *text)
{
    // stderr is the log file (main.cpp). Only async-signal-safe calls from here on.
    [[maybe_unused]] const ssize_t n = ::write(STDERR_FILENO, text, std::strlen(text));
}

const char *nameOf(int sig)
{
    switch (sig) {
    case SIGSEGV: return "SIGSEGV (invalid memory access)";
    case SIGBUS:  return "SIGBUS";
    case SIGILL:  return "SIGILL";
    case SIGFPE:  return "SIGFPE";
    case SIGABRT: return "SIGABRT (a GLib fatal log, an assertion, a plugin panic or an uncaught "
                         "exception; see the lines above)";
    default:      return "a fatal signal";
    }
}

void onFatal(int sig)
{
    put("\n[TalQ FATAL] ");
    put(nameOf(sig));
    put(" -- stack:\n");
    void *frames[64];
    ::backtrace_symbols_fd(frames, ::backtrace(frames, 64), STDERR_FILENO);
    ::fsync(STDERR_FILENO);
    // SA_RESETHAND put the default action back: this ends the process with the right signal.
    ::raise(sig);
}

} // namespace

void install()
{
    // The first call loads libgcc; inside a crash that could deadlock on the heap's lock.
    void *warm[1];
    ::backtrace(warm, 1);

    stack_t alt{};
    alt.ss_sp = g_stack;
    alt.ss_size = sizeof(g_stack);
    ::sigaltstack(&alt, nullptr);

    struct sigaction sa{};
    sa.sa_handler = onFatal;
    sa.sa_flags = int(SA_RESETHAND) | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    for (const int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT})
        ::sigaction(sig, &sa, nullptr);
}

} // namespace talq::crash
