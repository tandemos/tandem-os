/* Tandem OS - LZFSE and LZVN, with Apple's own decoder (third_party/lzfse, BSD license) */
#include "emu/libc/tandem_libc.h"
#undef malloc
#undef free
#define malloc(n) 0
#define free(p) ((void)(p))
#include "../third_party/lzfse/lzfse_decode_base.c"
#include "../third_party/lzfse/lzfse_fse.c"
#include "../third_party/lzfse/lzvn_decode_base.c"
#include "../third_party/lzfse/lzfse_decode.c"
size_t unlzvn(void *dst, size_t dn, const void *src, size_t sn) { lzvn_decoder_state s; memset(&s, 0, sizeof s); s.src = src; s.src_end = s.src + sn; s.dst = s.dst_begin = dst; s.dst_end = s.dst + dn; lzvn_decode(&s); return (size_t)(s.dst - s.dst_begin); }
