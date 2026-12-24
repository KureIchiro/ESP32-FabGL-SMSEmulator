/* z80core_config.h - Mark III / Master System: the memory map of mk3_core.cpp for z80core
   2026-12-23: the page tables (1 KB pages: the Sega mapper keeps the first 1 KB fixed) are in z80_t. rd[] = the memory
   of the page less its address, so that [address] is the byte; wr[] the same for the RAM, 0 = mk3Write() (the mapper
   registers FFFCh-FFFFh, the cartridge RAM, the Codemasters mapper).
   mk3_core.cpp also keeps code_lo[] / code_hi[] (the pages that lie one after the other in the memory), so nothing is
   searched when the program jumps to another bank: 8000h-BFFFh, C000h-DFFFh and E000h-FFFFh are always taken alone,
   0000h-7FFFh together when its two banks follow each other.
   An I/O call never touches the memory map, the cycles, z->irq, z->nmi, z->halted or R here (interrupts are taken at
   the end of each line, mk3RunFrame), so the run loop need not look at anything after it. */
#ifndef Z80CORE_CONFIG_H
#define Z80CORE_CONFIG_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
void mk3Write(uint32_t a, uint32_t v);
uint32_t mk3In(uint32_t port);
void mk3Out(uint32_t port, uint32_t v);
#ifdef __cplusplus
}
#endif

#define Z80CORE_FIELDS \
  intptr_t rd[64], wr[64];

#define Z80CORE_CODE_BITS 10
#define Z80CORE_CODE_PAGES 64
#define Z80CORE_CODE_BASE(a) ((const uint8_t *)z->rd[a])
#define Z80CORE_CODE_CUT(a) ((a) == 32 || (a) == 48 || (a) == 56)
#define Z80CORE_CODE_FORGET() ((void)0)

#define Z80CORE_RD(a) (((const uint8_t *)z->rd[(a) >> 10])[a])
#define Z80CORE_WR(a, v) do { const intptr_t pw_ = z->wr[(a) >> 10]; \
  if (__builtin_expect(pw_ != 0, 1)) ((uint8_t *)pw_)[a] = (v); \
  else { mk3Write((a), (v)); if (z->map_changed) Z80CORE_EV(); } } while (0)
#define Z80CORE_IO_LOOP 1
#define Z80CORE_IN(p) ({ Z80CORE_SYNC_OUT_MEM(); (uint8_t)mk3In(p); })
#define Z80CORE_OUT(p, v) do { Z80CORE_SYNC_OUT_MEM(); mk3Out((p), (v)); } while (0)

#endif
