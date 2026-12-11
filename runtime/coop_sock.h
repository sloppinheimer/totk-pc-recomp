// The sockets of the co-op network code (coop_net.c, coop_relay.c, coop_upnp.c), one name for Windows' and POSIX's:
// Sock, SOCK_BAD (a socket not made) and closesocket.
#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET Sock;
#define SOCK_BAD INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
typedef int Sock;
#define SOCK_BAD (-1)
#define closesocket close
#endif
