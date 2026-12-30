// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#ifndef WCX_PLATFORM_H
#define WCX_PLATFORM_H
#include <windows.h>

#ifdef WCX_WINXP
#if defined(_WIN64) || _WIN32_WINNT != 0x0501
#error The XP build requires the Windows 5.1 x86 target
#endif
#ifdef __cplusplus
extern "C" {
#endif
extern CRITICAL_SECTION wcx_debug_lock, blast_lock;
#ifdef __cplusplus
}
#endif
#define wcx_lock EnterCriticalSection
#define wcx_unlock LeaveCriticalSection
typedef DWORD WcxTick;
#define wcx_ticks GetTickCount
#define WCX_UTF8_FLAGS 0
#else
static SRWLOCK wcx_debug_lock=SRWLOCK_INIT;
#define wcx_lock AcquireSRWLockExclusive
#define wcx_unlock ReleaseSRWLockExclusive
typedef ULONGLONG WcxTick;
#define wcx_ticks GetTickCount64
#define WCX_UTF8_FLAGS WC_ERR_INVALID_CHARS
#endif
#endif
