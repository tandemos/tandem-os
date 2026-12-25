/* Tandem OS - USB devices that talk like a serial port (CDC-ACM: robots, boards), through the firmware's own USB driver. And FTDI chips, which QEMU
 * imitates, so the tests can put a pretend robot at the other end. Nothing is sent to a device before somebody opens it. */
#include "../../ccl/efi.h"
#include "../os.h"
static EFI_BOOT_SERVICES *BS; static EFI_USB_IO *io; static u8 epi, epo; static int ftdi, inmax;
void usbser_init(void *systab) { BS = ((EFI_SYSTEM_TABLE *)systab)->BootServices; }
static int look(EFI_USB_IO *u, u32 want, u32 *id, int *ft) {                  /* is this interface the data part of a serial port? */
    static union { EFI_USB_IF_DESC d; u8 room[256]; } f; static union { u16 a[9]; u8 room[256]; } dd; memset(&f, 0, sizeof f); memset(&dd, 0, sizeof dd);
    if (((EFI_STATUS (*)(EFI_USB_IO *, void *))u->GetDeviceDescriptor)(u, &dd)) return 0; *id = (u32)dd.a[4] << 16 | dd.a[5]; *ft = *id == 0x04036001; if (want && *id != want && !*ft) return 0;
    if (((EFI_STATUS (*)(EFI_USB_IO *, void *))u->GetInterfaceDescriptor)(u, &f)) return 0; if (f.d.InterfaceClass != 0x0A && !*ft) return 0;
    int i = 0, o = 0; for (int k = 0; k < f.d.NumEndpoints && k < 16; k++) { static union { u8 b[8]; u8 room[64]; } e; memset(&e, 0, sizeof e); if (((EFI_STATUS (*)(EFI_USB_IO *, u8, void *))u->GetEndpointDescriptor)(u, (u8)k, &e)) continue; if ((e.b[3] & 3) != 2) continue; if (e.b[2] & 0x80) { i = e.b[2]; inmax = e.b[4] | e.b[5] << 8; } else o = e.b[2]; }
    if (!i || !o) return 0; epi = (u8)i; epo = (u8)o; return 1;
}
int usbser_find(u32 want) { EFI_GUID gu = GUID_USB_IO; UINTN n = 0; EFI_HANDLE *h = 0; int hit = 0; if (!BS || io || BS->LocateHandleBuffer(2, &gu, 0, &n, &h) || !h) return io != 0; for (UINTN i = 0; i < n && !hit; i++) { EFI_USB_IO *u; u32 id; int ft; if (!BS->HandleProtocol(h[i], &gu, (void **)&u)) hit = look(u, want, &id, &ft); } BS->FreePool(h); return hit; }
int usbser_open(u32 want) {
    EFI_GUID gu = GUID_USB_IO; UINTN n = 0; EFI_HANDLE *h = 0; io = 0; if (!BS || BS->LocateHandleBuffer(2, &gu, 0, &n, &h) || !h) return 0;
    for (UINTN i = 0; i < n && !io; i++) { EFI_USB_IO *u; u32 id; if (!BS->HandleProtocol(h[i], &gu, (void **)&u) && look(u, want, &id, &ftdi)) io = u; } BS->FreePool(h); if (io) { if (!ftdi) { static EFI_USB_IF_DESC f; static u8 lc[7] = {0x48, 0xE8, 1, 0, 0, 0, 8}; u32 st; io->GetInterfaceDescriptor(io, &f); u16 c = (u16)(f.InterfaceNumber ? f.InterfaceNumber - 1 : 0); EFI_USB_REQ q = {0x21, 0x20, 0, c, 7}, r = {0x21, 0x22, 3, c, 0}; io->Control(io, &q, EfiUsbDataOut, 300, lc, 7, &st); io->Control(io, &r, EfiUsbNoData, 300, 0, 0, &st); }      /* speed, and "somebody is here", as macOS does when a port is opened */ u8 b[64]; for (int k = 0; k < 8 && usbser_read(b, 64) > 0; k++) ; } return io != 0;
}
void usbser_close(void) { io = 0; }
int usbser_write(const u8 *d, int n) {                                        /* 1: all of it went out */
    typedef EFI_STATUS (*Bulk)(EFI_USB_IO *, u8, void *, UINTN *, UINTN, u32 *); while (io && n > 0) { static u8 b[512]; UINTN k = n > 512 ? 512 : (UINTN)n; u32 st = 0; memcpy(b, d, k); if (((Bulk)io->Bulk)(io, epo, b, &k, 200, &st) || !k) return 0; d += k; n -= (int)k; } return io && !n;
}
int usbser_read(u8 *d, int max) {                                             /* bytes, 0 nothing yet, -1 gone */
    typedef EFI_STATUS (*Bulk)(EFI_USB_IO *, u8, void *, UINTN *, UINTN, u32 *); static u8 b[512]; u32 st = 0; UINTN k = (UINTN)(inmax && inmax < 512 ? inmax : 64); if (!io) return -1;
    EFI_STATUS e = ((Bulk)io->Bulk)(io, epi, b, &k, 1, &st); if (e) return st & 0x40 || st == 0 || st & 0x20 ? 0 : -1;      /* timeout or not ready yet */ int o = ftdi ? 2 : 0, m = (int)k - o; if (m <= 0) return 0; if (m > max) m = max; memcpy(d, b + o, (size_t)m); return m;
}
