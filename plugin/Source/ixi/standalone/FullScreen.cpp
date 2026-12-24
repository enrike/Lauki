/*
    ixi audio — Linux part of FullScreen.h (from Slicer). SPDX-License-Identifier: GPL-3.0-or-later
    Its own file because the X11 headers clash with JUCE's names. Empty on the other platforms.
*/
namespace ixi { bool x11RequestFullScreen (unsigned long window, bool shouldBeFullScreen); }

#if defined (__linux__) || defined (__FreeBSD__)

#include <X11/Xlib.h>
#include <dlfcn.h>

// libX11 is opened at run time, as JUCE does, so the binaries do not link to it.
bool ixi::x11RequestFullScreen (unsigned long window, bool shouldBeFullScreen)
{
    static void* const lib = dlopen ("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
    if (lib == nullptr || window == 0) return false;
    const auto open       = reinterpret_cast<decltype (&XOpenDisplay)>          (dlsym (lib, "XOpenDisplay"));
    const auto close      = reinterpret_cast<decltype (&XCloseDisplay)>         (dlsym (lib, "XCloseDisplay"));
    const auto internAtom = reinterpret_cast<decltype (&XInternAtom)>           (dlsym (lib, "XInternAtom"));
    const auto rootWindow = reinterpret_cast<decltype (&XDefaultRootWindow)>    (dlsym (lib, "XDefaultRootWindow"));
    const auto sendEvent  = reinterpret_cast<decltype (&XSendEvent)>            (dlsym (lib, "XSendEvent"));
    const auto sync       = reinterpret_cast<decltype (&XSync)>                 (dlsym (lib, "XSync"));
    if (! open || ! close || ! internAtom || ! rootWindow || ! sendEvent || ! sync) return false;

    // The message goes to the root window, so any connection can send it: a short-lived one of our own.
    Display* const display = open (nullptr);
    if (display == nullptr) return false;
    XEvent e {};
    e.xclient.type = ClientMessage;
    e.xclient.display = display;
    e.xclient.window = window;
    e.xclient.message_type = internAtom (display, "_NET_WM_STATE", False);
    e.xclient.format = 32;
    e.xclient.data.l[0] = shouldBeFullScreen ? 1 : 0;   // add / remove
    e.xclient.data.l[1] = (long) internAtom (display, "_NET_WM_STATE_FULLSCREEN", False);
    e.xclient.data.l[3] = 1;                            // from a normal application
    sendEvent (display, rootWindow (display), False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
    sync (display, False);
    close (display);
    return true;
}

#else
bool ixi::x11RequestFullScreen (unsigned long, bool) { return false; }
#endif
