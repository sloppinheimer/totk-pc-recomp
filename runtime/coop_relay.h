// coop_relay.c: what it gives other files.
#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// leave, and stop the relay here if any
void coop_end(void);
// The relay inside this game (coop_relay.c): Host starts it and joins it at 127.0.0.1.
int coop_relay_start(int port);
void coop_relay_stop(void);
int coop_relay_port(void);
// the session code of the relay here ("" when none runs here)
const char *coop_relay_code(void);
// this PC's LAN address, for the other players
int coop_local_address(char *out, size_t n);
// the relay here, joined at 127.0.0.1
void coop_host(const char *name);
void coop_session_tests(int64_t world_us);

#ifdef __cplusplus
}
#endif
