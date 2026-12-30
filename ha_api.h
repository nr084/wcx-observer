// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#ifndef WCX_OBSERVER_HA_API_H
#define WCX_OBSERVER_HA_API_H

#include <windows.h>
#include <stdint.h>
#include <stdio.h>

typedef int (WINAPI *ObserverHaProgress)(void *context, int amount);

// Decode one HA entry from an already open archive. The source stream is not
// closed or repositioned permanently by the function. A null output performs
// a CRC-only test.
#ifdef __cplusplus
extern "C" {
#endif
int observer_ha_decode(FILE *source, uint64_t offset, uint32_t packed,
                       uint32_t size, unsigned method, uint32_t crc,
                       HANDLE output, ObserverHaProgress progress,
                       void *context);
#ifdef __cplusplus
}
#endif

#endif
