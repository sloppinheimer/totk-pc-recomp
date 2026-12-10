// coop_upnp.c: what it gives other files.
#pragma once
#include <stdint.h>
#include <stddef.h>

// The router (coop_upnp.c): Host asks it to forward UDP COOP_PORT here (UPnP), Leave takes that back.
enum { COOP_UPNP_NONE, COOP_UPNP_WORKING, COOP_UPNP_OPEN, COOP_UPNP_OPEN_NOIP, COOP_UPNP_SHARED, COOP_UPNP_FAILED };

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
