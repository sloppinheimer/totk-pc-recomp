// coop_upnp.c: what it gives other files.
#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// COOP_UPNP_*; detail: the internet address, or why it failed
int coop_upnp_status(char *out, size_t n);
void coop_upnp_open(void);
void coop_upnp_close(void);

#ifdef __cplusplus
}
#endif
