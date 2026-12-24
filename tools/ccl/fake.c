/* Pretends to be another system's boot loader: says where it was started from and with which options, then goes back. For tools/ccltest.py */
#include "../../ccl/efi.h"
EFI_STATUS efi_main(EFI_HANDLE img, EFI_SYSTEM_TABLE *st) {
    EFI_GUID gl = GUID_LOADED_IMAGE; EFI_LOADED_IMAGE *li; st->BootServices->HandleProtocol(img, &gl, (void **)&li); u8 *p = li->FilePath; static CHAR16 b[300]; int n = 0;
    for (const CHAR16 *s = L"\r\nHELLO-FROM "; *s; s++) b[n++] = *s;
    while (p && p[0] != 0x7F && n < 150) { int l = p[2] | p[3] << 8; if (p[0] == 4 && p[1] == 4) for (int i = 4; i + 1 < l; i += 2) { CHAR16 c = p[i] | p[i + 1] << 8; if (c) b[n++] = c; } p += l; }
    for (const CHAR16 *s = L" OPT["; *s; s++) b[n++] = *s;
    for (u32 i = 0; i + 1 < li->LoadOptionsSize && i < 200 && ((CHAR16 *)li->LoadOptions)[i / 2]; i += 2) b[n++] = ((CHAR16 *)li->LoadOptions)[i / 2];
    b[n++] = ']'; b[n++] = '\r'; b[n++] = '\n'; st->ConOut->OutputString(st->ConOut, b); return 0;
}
