// ============================================================================
//  mk3.h - Mark III / Master System の本体のうち、コア0で動く部分(mk3_core.cpp): メモリ・I/O・フレームのループ
//  (2026-12-23 に MarkIII.ino から分けた。画面は vdp.cpp、Z80 は z80core.c)
// ============================================================================
#pragma once
#include <stdint.h>
#include "z80core.h"
#include "vdp.h"

enum SmsMapperType { SMS_MAPPER_SEGA, SMS_MAPPER_CODEMASTERS };
enum class VideoMode { TMS9918A, MODE4 };

extern z80_t cpu;
extern VDP vdp;
extern VideoMode currentVideoMode;

extern uint8_t *main_ram;
extern uint8_t *game_rom_ptr;
extern uint32_t rom_size, bank_mask;
extern uint8_t *bank_ptrs[3];
extern uint8_t cart_ram[32 * 1024];
extern volatile uint32_t sramChanges;
extern bool sram_enabled;
extern uint8_t sram_bank;
extern SmsMapperType smsMapper;
extern bool sega_mapper_locked;
void update_memory_map();

extern uint8_t sms_joy_state_a, sms_joy_state_b;
extern uint8_t sms_memory_control;
extern uint8_t sms_io_port_3F;
extern bool ym2413_enabled, psg2scc;
extern int current_scanline;

extern volatile bool nmiRequest;
void mk3RunFrame(volatile bool *shown);

void mk3PsgWrite(uint8_t v);
void mk3FmWrite(uint8_t isData, uint8_t v);
