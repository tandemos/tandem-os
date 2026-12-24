/* Tandem OS - Wi-Fi (kernel/efi/wifi.c) */
#pragma once
#define WIFI_MAX 40
typedef struct { char name[33]; u8 bssid[6]; int len, rssi, chan, five, locked, wpa2, wpa3; u32 akm, caps; } Bss;        /* wpa2, wpa3: which of them the network offers, maybe both */
int wifi_start(void);                                       /* load the chip's program; 1 when it answers */
int wifi_scan(void);
int wifi_count(void);
const Bss *wifi_net(int i);                                 /* strongest first */
int wifi_join(const char *name, int len, const char *pass, int want3);     /* want3: WPA3 where a network has both */
int wifi_online(void);
const char *wifi_why(void);                                 /* why the last call said 0 */
void wifi_describe(Sb *o);
void wifi_poll(void);
int wifi_send(const void *f, int n);
int wifi_recv(void *f, int max);
void wifi_mac(u8 m[6]);
u32 wifi_settings(const u8 *text, u32 n, u8 *out);
