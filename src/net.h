#ifndef NET_H
#define NET_H

#include <stddef.h>
#include <stdint.h>

/* Online play's wire: TCP connections carrying framed messages, without
   ever blocking the frame. POSIX sockets, or Winsock on Windows.

   A message is a 4-byte length (little-endian, counting what follows), a
   1-byte type, then the payload. Anything longer than NET_MESSAGE_MAX, or
   anything that doesn't add up, closes the connection: nothing from the
   other end is trusted. */

#define NET_MESSAGE_MAX (8u << 20)   // 8 MiB: the world on joining is the biggest
#define NET_PORT_DEFAULT 27960

typedef struct NetConn NetConn;
typedef struct NetListener NetListener;

int  net_init(void);       // once, before anything else here; 0 if sockets won't start
void net_shutdown(void);

// Listens on `port` on every address. NULL if it can't (in use, say).
NetListener* net_listen(int port);
void         net_listen_close(NetListener* l);
// A new connection if one has come in, else NULL.
NetConn*     net_accept(NetListener* l);

/* Starts connecting to `host` (a name or an address) on `port`. Returns
   NULL if the name can't be looked up; otherwise the connection, which
   becomes net_connected() or net_failed() in a moment. */
NetConn* net_connect(const char* host, int port);
int      net_connected(const NetConn* c);
int      net_failed(const NetConn* c);   // closed, refused, or broken
void     net_close(NetConn* c);           // frees it

// Queues a message. Returns 0 if the connection is gone.
int  net_send(NetConn* c, uint8_t type, const void* data, size_t len);
// Bytes queued and not yet sent: for holding back when the line is slow.
size_t net_pending(const NetConn* c);
/* Sends what it can and reads what has come, without waiting. Call once a
   frame (or more). */
void net_pump(NetConn* c);
/* The next whole message that has come in: its type, and a pointer to its
   payload, good until the next call on this connection. Returns 0 if none. */
int  net_next(NetConn* c, uint8_t* type, const uint8_t** data, size_t* len);

// The address at the other end, for the log.
const char* net_peer(const NetConn* c);

#endif // NET_H
