// ============================================================================
//  mk3_core.cpp - Mark III / Master System の本体のうち、コア0で動く部分(mk3.h)
// ============================================================================
#pragma GCC optimize("O3")
#include "mk3.h"
#include <string.h>
#include <esp_attr.h>
#ifndef likely
#define likely(x) __builtin_expect(!!(x), 1)
#endif

z80_t cpu;
VDP vdp;
VideoMode currentVideoMode = VideoMode::MODE4;

uint8_t *main_ram = nullptr;
uint8_t *game_rom_ptr = nullptr;
uint32_t rom_size = 0, bank_mask = 0;
uint8_t *bank_ptrs[3];
uint8_t cart_ram[32 * 1024];
volatile uint32_t sramChanges = 0;
bool sram_enabled = false;
uint8_t sram_bank = 0;
SmsMapperType smsMapper = SMS_MAPPER_SEGA;
bool sega_mapper_locked = false;

uint8_t sms_joy_state_a = 0xFF, sms_joy_state_b = 0xFF;
uint8_t sms_memory_control = 0x00;
uint8_t sms_io_port_3F = 0xFF;
static const bool smsRegionExport = true;
bool ym2413_enabled = false, psg2scc = false;
int current_scanline = 0;
volatile bool nmiRequest = false;

static inline __attribute__((always_inline)) void mapPages(int p, int n, const uint8_t *m) {
  const intptr_t v = (intptr_t)m - ((intptr_t)p << 10);
  intptr_t *d = &cpu.rd[p];
  for (int i = 0; i < n; i++) d[i] = v;
}
static inline __attribute__((always_inline)) void codeRange(int p, int n, int lo, int hi) {
  uint32_t *l = (uint32_t *)(void *)&cpu.code_lo[p], *h = (uint32_t *)(void *)&cpu.code_hi[p];
  const uint32_t lw = (uint32_t)lo * 0x01010101u, hw = (uint32_t)hi * 0x01010101u;
  for (int i = 0; i < n / 4; i++) { l[i] = lw; h[i] = hw; }
}
static void IRAM_ATTR codeLow() {
  const bool j0 = cpu.rd[0] == cpu.rd[1], j1 = cpu.rd[1] == cpu.rd[16];
  const int lo = j0 ? 0 : 1, hi = j1 ? 32 : 16;
  codeRange(0, 16, lo, hi);
  cpu.code_lo[0] = 0;
  cpu.code_hi[0] = (uint8_t)(j0 ? hi : 1);
  codeRange(16, 16, j1 ? lo : 16, 32);
  if (cpu.code_at < 32) cpu.map_changed = 1;
}
static void IRAM_ATTR mapSlot0() {
  mapPages(0, 16, bank_ptrs[0]);
  if (smsMapper == SMS_MAPPER_SEGA) cpu.rd[0] = (intptr_t)game_rom_ptr;
  codeLow();
}
static void IRAM_ATTR mapSlot1() {
  mapPages(16, 16, bank_ptrs[1]);
  codeLow();
}
static void IRAM_ATTR mapSlot2() {
  mapPages(32, 16, sram_enabled ? &cart_ram[sram_bank * 0x4000] : bank_ptrs[2]);
  if ((unsigned)(cpu.code_at - 32) < 16) cpu.map_changed = 1;
}

void update_memory_map() {
  mapSlot0();
  mapSlot1();
  mapSlot2();
  mapPages(48, 8, main_ram);
  mapPages(56, 8, main_ram);
  codeRange(32, 16, 32, 48);
  codeRange(48, 8, 48, 56);
  codeRange(56, 8, 56, 64);
  memset(cpu.wr, 0, sizeof(cpu.wr));
  for (int i = 48; i < 63; i++) cpu.wr[i] = cpu.rd[i];
  cpu.map_changed = 1;
}

void IRAM_ATTR mk3Write(uint32_t addr, uint32_t val) {
  if (addr >= 0xC000) {
    main_ram[addr & 0x1FFF] = (uint8_t)val;
    if (addr < 0xFFFC) return;
    sega_mapper_locked = true;
    if (addr == 0xFFFC) {
      if (rom_size > 0x80000) return;
      const bool en = (val & 0x08) != 0;
      const uint8_t bank = (uint8_t)((val & 0x04) >> 2);
      if (sram_enabled == en && sram_bank == bank) return;
      sram_enabled = en;
      sram_bank = bank;
      mapSlot2();
      return;
    }
    const int n = (int)(addr - 0xFFFD);
    uint8_t *const b = &game_rom_ptr[(val & bank_mask) * 0x4000];
    if (bank_ptrs[n] == b) return;
    bank_ptrs[n] = b;
    if (n == 0) mapSlot0();
    else if (n == 1) mapSlot1();
    else if (!sram_enabled) mapSlot2();
    return;
  }
  if (addr >= 0x8000 && sram_enabled) {
    uint8_t &d = cart_ram[(sram_bank * 0x4000) + (addr & 0x3FFF)];
    if (d != val) { d = (uint8_t)val; sramChanges++; }
    return;
  }
  if (sega_mapper_locked || rom_size > 0x80000 || (addr & 0x3FFF)) return;
  smsMapper = SMS_MAPPER_CODEMASTERS;
  bank_ptrs[addr >> 14] = &game_rom_ptr[(val & bank_mask) * 0x4000];
  mapSlot0();
  mapSlot1();
  mapSlot2();
}

uint32_t IRAM_ATTR mk3In(uint32_t port) {
  const uint32_t p = port & 0xFF;
  if (likely((p & 0xC0) == 0x80)) {
    if (likely(currentVideoMode == VideoMode::MODE4)) return (p & 1) ? vdp.readControl() : vdp.readData();
    return vdp.tmsRead(p & 1);
  }
  if ((p & 0xC1) == 0x40) {
    const int ln = current_scanline;
    return (uint8_t)(ln <= 0xDA ? ln : ln - 6);
  }
  if (p == 0xF2) return ym2413_enabled ? 0x01 : 0x00;
  if ((p & 0xC1) == 0xC0) {
    uint32_t v = sms_joy_state_a & 0x3F;
    v |= (sms_joy_state_b & 0x01) << 6;
    v |= (sms_joy_state_b & 0x02) << 6;
    return v;
  }
  if ((p & 0xC1) == 0xC1) {
    uint32_t v = ((sms_joy_state_b >> 2) & 0x0F) | 0x30;
    const uint32_t c = sms_io_port_3F;
    if (smsRegionExport) {
      v |= (c & 0x02) ? ((c & 0x20) ? 0x40 : 0x00) : 0x40;
      v |= (c & 0x08) ? ((c & 0x80) ? 0x80 : 0x00) : 0x80;
    } else {
      v |= 0xC0;
    }
    return v;
  }
  return 0xFF;
}

void IRAM_ATTR mk3Out(uint32_t port, uint32_t v) {
  const uint32_t p = port & 0xFF;
  if (likely((p & 0xC0) == 0x80)) {
    if (likely(currentVideoMode == VideoMode::MODE4)) {
      if (p & 1) vdp.writeControl(v);
      else vdp.writeData(v);
    } else {
      vdp.tmsWrite(p & 1, v);
    }
    return;
  }
  if ((p & 0xC0) == 0x40) { mk3PsgWrite((uint8_t)v); return; }
  if ((p & 0xC0) == 0) {
    if (p & 1) sms_io_port_3F = (uint8_t)v;
    else sms_memory_control = (uint8_t)v;
    return;
  }
  if (p == 0xF0 || p == 0xF1) { mk3FmWrite((uint8_t)(p & 1), (uint8_t)v); return; }
  if (p == 0xF2) {
    ym2413_enabled = (v & 0x01);
    psg2scc = !ym2413_enabled;
  }
}

#define CPU_CYCLE_NOWAIT 228

static inline __attribute__((always_inline)) void runLine(int i) {
  current_scanline = i;
  z80core_run(&cpu, CPU_CYCLE_NOWAIT);
  if (nmiRequest) { nmiRequest = false; z80core_nmi_now(&cpu); }
}

void IRAM_ATTR mk3RunFrame(volatile bool *shown) {
  if (likely(currentVideoMode == VideoMode::MODE4)) {
    for (int i = 0; i < 262; i++) {
      runLine(i);
      vdp.lineEnd(i);
      if (i < 192) vdp.renderLine(i);
      else if (i == 192) *shown = true;
      if (vdp.irqPending() && cpu.iff1) z80core_int(&cpu, 0xFF);
    }
  } else {
    for (int i = 0; i < 262; i++) {
      runLine(i);
      if (i == 192) {
        vdp.tmsRenderFrame();
        *shown = true;
      }
      if (vdp.tmsIrqPending() && cpu.iff1) z80core_int(&cpu, 0xFF);
    }
  }
}
