// WCX-Observer © nr084. SPDX-License-Identifier: GPL-2.0-or-later
#include "ha_api.h"
#include <io.h>
#include <fcntl.h>
#include <functional>
#include "src/ha/HAEngine.h"

extern "C" int observer_ha_decode(FILE *source, uint64_t offset, uint32_t packed,
                                   uint32_t size, unsigned method, uint32_t crc,
                                   HANDLE output, ObserverHaProgress progress,
                                   void *context) {
    if (!source || method > 2 || packed > 0x7fffffffU || size > 0x7fffffffU)
        return 12;
    if (_fseeki64(source, (int64_t)offset, SEEK_SET)) return 18;

    FILE *dst = nullptr;
    int duplicate = -1;
    if (output) {
        HANDLE copy = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), output, GetCurrentProcess(), &copy,
                             0, FALSE, DUPLICATE_SAME_ACCESS)) return 19;
        duplicate = _open_osfhandle((intptr_t)copy, _O_WRONLY | _O_BINARY);
        if (duplicate < 0) {
            CloseHandle(copy);
            return 19;
        }
        dst = _fdopen(duplicate, "wb");
        if (!dst) {
            _close(duplicate);
            return 19;
        }
    }

    int result = 12;
    try {
        HAEngine engine;
        engine.progress = [progress, context](int amount) {
            if (progress && !progress(context, amount)) throw 21;
        };
        const uint32_t actual = engine.run((int)method, false, source, dst,
                                           packed, size);
        result = actual == crc ? 0 : 12;
    } catch (int error) {
        result = error;
    } catch (...) {
        result = 11;
    }
    if (dst) {
        if (fclose(dst) && !result) result = 19;
    }
    return result;
}
