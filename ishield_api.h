// Internal bridge for the InstallShield reader.
// The parser is compiled as C++ while the WCX entry points remain C17.
#ifndef WCX_ISHIELD_API_H
#define WCX_ISHIELD_API_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Archive Archive;

int observer_read_at(const struct Archive *archive, uint64_t pos, void *data,
                     size_t size);
uint64_t observer_archive_length(const struct Archive *archive);
const wchar_t *observer_archive_path(const struct Archive *archive);
void observer_ishield_attach(struct Archive *archive, void *context);
void *observer_ishield_context(const struct Archive *archive);
void observer_ishield_set_current(struct Archive *archive, const wchar_t *name,
                                  uint64_t size, uint64_t packed,
                                  uint64_t stamp, int is_dir);
int observer_ishield_progress(const struct Archive *archive, int amount);

int observer_ishield_open(struct Archive *archive, int probe, uint64_t overlay,
                          uint64_t end);
int observer_ishield_next(struct Archive *archive);
int observer_ishield_transfer(struct Archive *archive, void *out_handle);
void observer_ishield_close(struct Archive *archive);

#ifdef __cplusplus
}
#endif

#endif
