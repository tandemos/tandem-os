/* Tandem OS - networking. Addresses and ports are in host byte order. Errors are negative Linux errno values. */
#pragma once
#include "os.h"
enum { SO_TCP = 1, SO_UDP, SO_ICMP };
typedef struct { int card, link, up, dhcp, leased; u8 mac[6]; u32 ip, mask, gw, dns[2]; u64 rx, tx; char why[64]; } NetInfo;
extern NetInfo net;
int net_active(void);                                    /* packets arrived in the last few milliseconds */
void net_poll(void);                                     /* move packets and run timers; cheap, call often */
void net_static(u32 ip, u32 mask, u32 gw, u32 dns);
void net_dhcp(void);
int dns_find(const char *name, u32 *ip);                 /* 1 found, 0 still asking, -1 no such name, -2 no answer */
int ip_parse(const char *s, u32 *ip);
char *ip_str(u32 ip, char *b);                           /* b: 16 bytes */
/* sockets */
int so_new(int type);
void so_ref(int s);
void so_close(int s);
int so_bind(int s, u32 ip, int port);
int so_connect(int s, u32 ip, int port);                 /* TCP: starts, see so_state */
int so_state(int s);                                     /* TCP: 0 idle, 1 connecting, 2 connected, 3 listening, -errno failed */
int so_listen(int s, int backlog);
int so_accept(int s);                                    /* new socket or -11 */
int so_send(int s, const void *b, int n);                /* TCP: how much fitted, or -11 */
int so_sendto(int s, const void *b, int n, u32 ip, int port);
int so_recv(int s, void *b, int n, int peek, u32 *ip, int *port);   /* 0 = closed by the other side */
int so_shut(int s, int how);
int so_ready(int s, int wr);
int so_avail(int s);
u32 so_seq(int s, int wr);                               /* changes whenever something new happens (for edge triggers) */
int so_take_err(int s);
void so_name(int s, int peer, u32 *ip, int *port);
int so_type(int s);
u64 net_ms(void);
/* platform: raw Ethernet */
int plat_net_open(int i, u8 mac[6]);                     /* card i: 1 ok, 0 no such card, -1 broken */
int plat_net_link(void);
void net_newcard(void);

int plat_net_send(const void *frame, int n);
int plat_net_recv(void *frame, int max);                 /* bytes, or 0 */
/* secure random bytes */
void rand_bytes(void *b, u32 n);
int plat_entropy(void *b, u32 n);                        /* hardware or firmware randomness; 1 if it was real */
