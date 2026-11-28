#ifndef HENGE_WINDOWS_INPUT_H
#define HENGE_WINDOWS_INPUT_H
#include <stdint.h>
#include <stddef.h>
void hv_winvirt_send_key(uint8_t usage, int down);
/* Read-only preflight: 1 ARM64 loader, 2 x86/x64 loader, 0 unknown,
 * -1 unreadable/malformed. Unknown is not evidence of incompatibility. */
int henge_windows_probe_iso(const char *path, char *message, size_t capacity);
#endif
