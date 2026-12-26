// Lauki — is a key physically down right now? Copied from SpinDrum: SpaceKey.h (guide) for any key with
// an X keysym: on Linux JUCE only knows the key events it received, so a lost key-up would leave Space, V or Esc
// "held", and the next press would do nothing. There we ask the X server.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#if JUCE_LINUX || JUCE_BSD
 #include <dlfcn.h>
#endif

namespace lauki
{

/** keysym: for ASCII digits and lower-case letters it is the character itself ('0'..'9', 'e'). */
inline bool isKeyReallyDown (int keysym)
{
   #if JUCE_LINUX || JUCE_BSD
    struct X
    {
        using OpenFn = void* (*) (const char*);
        using KeymapFn = int (*) (void*, char*);
        using KeycodeFn = unsigned char (*) (void*, unsigned long);
        void* display = nullptr;
        KeymapFn queryKeymap = nullptr;
        KeycodeFn toKeycode = nullptr;
        X()
        {
            void* lib = dlopen ("libX11.so.6", RTLD_LAZY | RTLD_NOLOAD);
            if (lib == nullptr) return;
            auto open = (OpenFn) dlsym (lib, "XOpenDisplay");
            toKeycode = (KeycodeFn) dlsym (lib, "XKeysymToKeycode");
            queryKeymap = (KeymapFn) dlsym (lib, "XQueryKeymap");
            if (open != nullptr && toKeycode != nullptr && queryKeymap != nullptr) display = open (nullptr);
        }
    };
    static X x;
    if (x.display != nullptr)
    {
        const int code = x.toKeycode (x.display, (unsigned long) keysym);
        if (code > 0)
        {
            char keys[32] = {};
            x.queryKeymap (x.display, keys);
            return (keys[code >> 3] & (1 << (code & 7))) != 0;
        }
    }
   #endif
    return juce::KeyPress::isKeyCurrentlyDown (keysym);
}

} // namespace lauki
