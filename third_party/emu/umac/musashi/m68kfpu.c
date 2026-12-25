/* Tandem: a Macintosh Plus has no floating point chip and no memory management chip, so Musashi's m68kfpu.c and m68kmmu.h are left out. */
void m68040_fpu_op0(void) {}
void m68040_fpu_op1(void) {}
void m68881_mmu_ops(void) {}
uint pmmu_translate_addr(uint addr_in) { return addr_in; }
