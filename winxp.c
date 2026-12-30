// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#define WIN32_LEAN_AND_MEAN
#include "platform.h"

// No Vista SRW locks on XP. Initialise once per loaded plugin, before the
// host can enter any WCX callback, and release on FreeLibrary.
CRITICAL_SECTION wcx_debug_lock, blast_lock;

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    (void)module;
    if (reason==DLL_PROCESS_ATTACH) {
        if (!InitializeCriticalSectionAndSpinCount(&wcx_debug_lock,0)) return FALSE;
        if (!InitializeCriticalSectionAndSpinCount(&blast_lock,0)) {
            DeleteCriticalSection(&wcx_debug_lock);
            return FALSE;
        }
    } else if (reason==DLL_PROCESS_DETACH && !reserved) {
        DeleteCriticalSection(&blast_lock);
        DeleteCriticalSection(&wcx_debug_lock);
    }
    return TRUE;
}
