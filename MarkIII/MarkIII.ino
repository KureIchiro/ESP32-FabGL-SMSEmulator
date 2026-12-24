/* ============================================================================
 *  Sega Mark III / Master System Emulator for ESP32
 * ============================================================================
 *
 * [ Credits & Acknowledgments ]
 *  - Graphics/Audio Engine: FabGL by Fabrizio Di Vittorio.
 *  - Z80 CPU Core: z80core, written for this collection (MIT License, Copyright Kure Ichiro; z80core.c / z80core.h).
 *  - VDP Section: Modified based on the Sega VDP core originally derived from
 *                 TMS9918A by David Latham and maintained by Marat Fayzullin.
 *  - FM Sound Unit: Modified based on "emu2413" by Mitsutaka Okazaki (MIT License).
 *  Special thanks to all authors for providing these excellent foundations.
 *
 * [ Development Environment ]
 *  - Board Manager: ESP32 by Espressif Systems (v2.0.5 recommended)
 *  - Library: FabGL v1.0.9
 *
 * [ Recommended Arduino IDE Settings ]
 *  - PSRAM: "Enabled" (required on ESP32 revision 0-2. On revision 3 or later "Disabled" also works and is ~30% faster; see README)
 *  - Partition Scheme: "Default 4MB with SPIFFS" or similar
 *  - ESP32 Dev Module
 *
 * [ Disclaimer ]
 *  IN NO EVENT SHALL FABRIZIO DI VITTORIO, MARAT FAYZULLIN, DAVID LATHAM,
 *  MITSUTAKA OKAZAKI, OR THE DEVELOPER BE LIABLE FOR ANY DIRECT, INDIRECT,
 *  INCIDENTAL, OR CONSEQUENTIAL DAMAGES ARISING IN ANY WAY OUT OF THE USE
 *  OF THIS SOFTWARE. USE AT YOUR OWN RISK.
 *
 * [ Important Notes ]
 *  - This project may contain bugs or redundant code.
 *  - Subject to the license policies of FabGL, Marat Fayzullin (fMSX License; the VDP section),
 *    Mitsutaka Okazaki (MIT License) and z80core (MIT License).
 * ============================================================================
 */

/* Japanese
 * ============================================================================
 *  Sega Mark III / Master System Emulator for ESP32
 * ============================================================================
 *
 * 【クレジットと謝辞】
 *  - グラフィック/オーディオエンジン: Fabrizio Di Vittorio氏による FabGL を使用しています。
 *  - Z80 CPUコア: このシリーズのために書いた z80core を使用しています(MIT ライセンス、Copyright Kure Ichiro。z80core.c・z80core.h)。
 *  - VDPセクション: David Latham氏およびMarat Fayzullin氏のTMS9918Aコアをベースに、
 *                  セガVDP仕様へ改変・調整を加えた実装を使用しています。
 *  - FM音源ユニット: Mitsutaka Okazaki氏による「emu2413」をベースに改変して使用しています（MITライセンス）。
 *  素晴らしい基盤を公開されている諸氏に深く感謝の意を表します。
 *
 * 【動作確認済み環境 / Required Libraries】
 *  - ボードマネージャ: ESP32 by Espressif Systems (v2.0.5 推奨)
 *  - 使用ライブラリ: FabGL v1.0.9
 *
 * 【Arduino IDE 推奨設定】
 *  - PSRAM: "Enabled"(ESP32 のリビジョン 0〜2 では必須。リビジョン 3 以降なら "Disabled" でもよく、約 3 割速い。README 参照)
 *  - Partition Scheme: "Default 4MB with SPIFFS" 等
 *  - ESP32 Dev Module
 *
 * 【免責事項】
 *  本ソフトウェアの使用によって生じたいかなる損害（直接的・間接的を問わず）
 *  についても、Fabrizio Di Vittorio氏、Marat Fayzullin氏、David Latham氏、
 *  Mitsutaka Okazaki氏、および開発者本人は一切の責任を負いません。
 *  利用者の責任において使用してください。
 *
 * 【注意事項】
 *  - 本プロジェクトには、不具合や最適化不足なコードが含まれる場合があります。
 *  - 本ソフトウェア内の各コアのライセンスは、FabGL、Marat Fayzullin氏 (fMSX License。VDP セクション)、
 *    Mitsutaka Okazaki氏 (MIT License)、z80core (MIT License) の各ポリシーに従います。
 * ============================================================================
 */

#pragma GCC optimize("O3")

#include <ctype.h>
#include <string.h>
#include <stdlib.h>
#include <SPI.h>
#include <SD.h>
#if __has_include("emu_switch.h")
#include "emu_switch.h"
#define EMU_SWITCH 1
#else
#define EMU_SWITCH 0
#endif
#include <fabgl.h>
#include "emu_settings.h"
#include <vector>
#include "soc/rtc_wdt.h"
#include "esp_task_wdt.h"
#ifndef BOARD_HAS_PSRAM
#include "esp32/spiram.h"
#include "esp_heap_caps.h"
#define ps_malloc(n) heap_caps_malloc((n), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#endif
#if defined(BOARD_HAS_PSRAM) && !defined(EMU_PSRAM_NO_ERRATA_FIX)
#define psramFixMissing() false
#else
#define psramFixMissing() (ESP.getChipRevision() < 3)
#endif
#include "mk3.h"
#include "emu2413.h"

// TTGO VGA32
#define SD_SCLK 14
#define SD_MISO 2
#define SD_MOSI 12
#define SD_CS   13

// ORANGE ESPer
// #define SD_SCLK 14
// #define SD_MISO 35
// #define SD_MOSI 12
// #define SD_CS   13

// Switch Science FabGL
// #define SD_SCLK 14
// #define SD_MISO 35
// #define SD_MOSI 2
// #define SD_CS   13

#define SD_ROOT "/SMS"

#define SOUND_RATE 32768

void listROMs();
void detectMapper(uint32_t size);
void updateKeyboard();
void updateFabGLSound();

fabgl::VGAController DisplayController;
fabgl::Canvas* canvas;
fabgl::SoundGenerator soundGenerator(SOUND_RATE);
fabgl::NoiseWaveformGenerator noiseGen;
fabgl::PS2Controller PS2Controller;

int8_t scc_waveform[6][32] = { 0 };
uint16_t scc_f[] = { 0, 0, 0, 0, 0, 0 };
uint8_t scc_v[] = { 0, 0, 0, 0, 0, 0 };
uint8_t scc_enable = 0x07;

static const int BUFFER_SIZE = 512;
const uint8_t SCC_VOL_TABLE[16] = {
  0, 2, 4, 7, 10, 15, 21, 26, 33, 39, 47, 54, 62, 68, 73, 75
};

uint8_t SCC_Ys2_Lead[32] = {
  0x00, 0x02, 0x06, 0x0A, 0x0F, 0x13, 0x18, 0x1D, 0x23, 0x2A, 0x34, 0x41, 0x53, 0x6C, 0x7C, 0x5A,
  0x00, 0xA6, 0x84, 0x94, 0xAD, 0xBF, 0xCC, 0xD6, 0xDD, 0xE3, 0xE8, 0xED, 0xF1, 0xF6, 0xFA, 0xFE
};

uint8_t SCC_Ys2_Back[32] = {
  0x29, 0x6D, 0x7C, 0x79, 0x7B, 0x79, 0x7C, 0x6D, 0x29, 0xE5, 0xD5, 0xD8, 0xD7, 0xD8, 0xD7, 0xD7,
  0xD7, 0xD7, 0xD7, 0xD7, 0xD7, 0xD7, 0xD7, 0xD7, 0xD7, 0xD7, 0xD7, 0xD8, 0xD7, 0xD8, 0xD5, 0xE5
};

uint8_t SCC_Ys2_Bass[32] = {
  0x00, 0x0B, 0x15, 0x20, 0x2B, 0x36, 0x42, 0x4D, 0x59, 0x66, 0x72, 0x7B, 0x7C, 0x71, 0x58, 0x30,
  0x00, 0xD0, 0xA8, 0x8F, 0x84, 0x85, 0x8E, 0x9A, 0xA7, 0xB3, 0xBE, 0xCA, 0xD5, 0xE0, 0xEB, 0xF5
};

void initSCCPresets() {
  for (int i = 0; i < 32; i++) {
    scc_waveform[0][i] = (int8_t)SCC_Ys2_Lead[i] - 128;
    scc_waveform[1][i] = (int8_t)SCC_Ys2_Back[i] - 128;
    scc_waveform[2][i] = (int8_t)SCC_Ys2_Bass[i] - 128;
  }
}

String selectedRom;
std::vector<String> romFiles;
String current_dir = SD_ROOT "/ROM";
String current_rom_path = "";
uint8_t renderCounter = 0;

std::vector<String> cachedRomFiles;
String cachedDir = "";

volatile bool frameReady = false;
bool displayEnabled = true;

VideoMode detectVideoModeFromHeader(const uint8_t* rom_data, uint32_t size);

bool hasSmsHeader(const uint8_t* rom_data, uint32_t size) {
  if (!rom_data || size < 0x7FF3) return false;
  return rom_data[0x7FF0] == 'T' && rom_data[0x7FF1] == 'M' && rom_data[0x7FF2] == 'R';
}

VideoMode determineVideoMode(const String& path, const uint8_t* rom_data = nullptr, uint32_t rom_size = 0) {
  if (rom_data && rom_size > 0) {
    if (hasSmsHeader(rom_data, rom_size)) {
      return VideoMode::MODE4;
    }
  }

  String ext = path.substring(path.lastIndexOf('.') + 1);
  ext.toUpperCase();
  if (ext == "SMS" || ext == "SMD" || ext == "GG" || ext == "SGX") {
    return VideoMode::MODE4;
  }
  if (ext == "SG" || ext == "SC" || ext == "SG-1000" || ext == "BIN" || ext == "ROM") {
    return VideoMode::TMS9918A;
  }

  return VideoMode::TMS9918A;
}

struct SaveState {
    char     magic[4];
    bool     valid;
    VDPState vdp;
    uint32_t cpu_state[32];
    uint8_t  ram[0x2000];
    uint8_t  sram_data[32768];
    uint8_t  bank_regs[3];
    bool     sram_enabled;
    uint8_t  sram_bank;
    uint8_t  mapper_type;
    bool     mapper_locked;
    OPLL     fm_opll;
    uint8_t  fm_patch_idx[18];
    bool     ym2413_en;
    bool     psg2scc_en;
};
static_assert(sizeof(SaveState) == 60980, "the state files of the earlier versions");
static SaveState* g_psram_state = nullptr;

class YM2413Generator : public fabgl::WaveformGenerator {
private:
  OPLL* opll = nullptr;
  int16_t sampleBuffer[BUFFER_SIZE];
  volatile int head = 0;
  volatile int tail = 0;
  int lastSample = 0;

  static const int32_t OPLL_CLOCK = 3579545;

  static const int LP_SHIFT = SOUND_RATE >= 32768 ? 3 : 2;
  int32_t lpState = 0;

  struct FMCommand {
    uint8_t adr;
    uint8_t val;
  };
  static const int CMD_QUEUE_SIZE = 128;
  FMCommand cmdQueue[CMD_QUEUE_SIZE];
  volatile int cmdHead = 0;
  volatile int cmdTail = 0;

public:
  YM2413Generator() {
    opll = OPLL_new(OPLL_CLOCK, SOUND_RATE);
  }

  ~YM2413Generator() {
    if (opll) OPLL_delete(opll);
  }

  volatile bool touched_ = false;
  bool touched() const { return touched_; }

  void writePort(uint8_t isDataPort, uint8_t val) {
    touched_ = true;
    int nextHead = (cmdHead + 1) % CMD_QUEUE_SIZE;
    if (nextHead != cmdTail) {
      cmdQueue[cmdHead] = { isDataPort, val };
      cmdHead = nextHead;
    }
  }

  void fillBuffer() {
    if (!opll) return;

    while (cmdTail != cmdHead) {
      FMCommand cmd = cmdQueue[cmdTail];
      OPLL_writeIO(opll, cmd.adr, cmd.val);
      cmdTail = (cmdTail + 1) % CMD_QUEUE_SIZE;
    }

    int nextHead = (head + 1) % BUFFER_SIZE;
    while (nextHead != tail) {
      int32_t raw = OPLL_calc(opll) >> 3;
      lpState += (raw - lpState) >> LP_SHIFT;
      sampleBuffer[head] = (int16_t)lpState;
      head = nextHead;
      nextHead = (head + 1) % BUFFER_SIZE;
    }
  }

  int getSample() override {
    if (head == tail) return lastSample;
    lastSample = sampleBuffer[tail];
    tail = (tail + 1) % BUFFER_SIZE;
    return lastSample;
  }

  void setFrequency(int value) override {}

  void resetOPLL() {
    if (opll) OPLL_reset(opll);
    touched_ = false;
  }

  void getRegs(uint8_t* dest) {
    if (opll) {
      memcpy(dest, opll->reg, 0x40);
    }
  }

  void setRegs(const uint8_t* src) {
    if (!opll) return;

    cmdHead = 0;
    cmdTail = 0;

    for (int i = 0; i < 0x40; i++) {
      OPLL_writeIO(opll, 0, i);
      OPLL_writeIO(opll, 1, src[i]);
    }

    touched_ = true;
    clearBuffer();
  }

  void getFullState(OPLL* dest, uint8_t* patch_idx) {
    if (!opll) return;
    memcpy(dest, opll, sizeof(OPLL));
    for (int i = 0; i < 18; i++)
      patch_idx[i] = (uint8_t)(opll->slot[i].patch - opll->patch);
  }

  void setFullState(const OPLL* src, const uint8_t* patch_idx) {
    if (!opll) return;
    OPLL_RateConv* keepConv = opll->conv;
    memcpy(opll, src, sizeof(OPLL));
    opll->conv = keepConv;
    for (int i = 0; i < 18; i++)
      opll->slot[i].patch = &opll->patch[patch_idx[i] < 38 ? patch_idx[i] : 0];
    touched_ = true;
    clearBuffer();
  }

  void clearBuffer() {
    cmdHead = 0;
    cmdTail = 0;
    head = 0;
    tail = 0;
    lastSample = 0;
    lpState = 0;
    memset(sampleBuffer, 0, sizeof(sampleBuffer));
  }
};
YM2413Generator* fmGen = nullptr;

class SCCGenerator : public fabgl::WaveformGenerator {
private:
  int16_t sampleBuffer[BUFFER_SIZE];
  volatile int head = 0;
  volatile int tail = 0;
  int lastSample = 0;

  int8_t waveform[32];
  uint32_t phase = 0;
  uint32_t phaseInc = 0;
  uint8_t curVol = 0;

public:
  int getSample() override {
    if (head == tail) return lastSample;
    lastSample = sampleBuffer[tail];
    tail = (tail + 1) % BUFFER_SIZE;
    return lastSample;
  }

  void setFrequency(int value) override {}

  void updateParams(int8_t* newWave, uint32_t freq, uint8_t vol) {
    if (freq == 0) {
      phaseInc = 0;
    } else {
      ++freq;
      uint32_t freqHz = 111860 / (freq + 1);
      phaseInc = (uint32_t)(((uint64_t)freqHz << 32) / SOUND_RATE);
    }
    curVol = vol;
    memcpy(waveform, newWave, 32);
  }

  void fillBuffer() {
    int nextHead = (head + 1) % BUFFER_SIZE;
    while (nextHead != tail) {
      sampleBuffer[head] = calculateNextSample();
      head = nextHead;
      nextHead = (head + 1) % BUFFER_SIZE;
    }
  }

  void clearBuffer() {
    head = 0;
    tail = 0;
    lastSample = 0;
    memset(sampleBuffer, 0, sizeof(sampleBuffer));
  }

private:
  inline int16_t calculateNextSample() {
    if (curVol == 0 || phaseInc == 0) return 0;

    int8_t sample = waveform[(phase >> 27) & 0x1F];
    phase += phaseInc;

    return (int16_t)((int)sample * curVol >> 7);
  }
};

SCCGenerator* scc_ch[6];

void IRAM_ATTR updateSCCSound() {
  for (int i = 0; i < 3; i++) {
    auto* ch = scc_ch[i];
    if ((scc_enable & (1 << i)) && scc_f[i] > 0) {
      ch->updateParams((int8_t*)scc_waveform[i], scc_f[i], SCC_VOL_TABLE[scc_v[i]]);
    } else {
      ch->updateParams((int8_t*)scc_waveform[0], 0, 0);
    }
  }
}

#define PSG_CUTOFF 6

class SN76489Generator : public fabgl::WaveformGenerator {
private:
  const uint32_t snClock = 223721;
  uint32_t tickAccum = 0;
  uint32_t tickStep = 0;
  volatile uint32_t tonePeriod[3] = { 1, 1, 1 };
  volatile uint8_t volume[4] = { 15, 15, 15, 15 };
  volatile uint8_t noiseControl = 0;
  volatile uint8_t latchedChannel = 0;
  volatile uint8_t latchedType = 0;
  int32_t toneCounter[3] = { 0, 0, 0 };
  uint8_t toneOut[3] = { 0, 0, 0 };
  int32_t noiseCounter = 0;
  uint16_t lfsr = 0x4000;
  uint8_t noiseOut = 0;
  uint8_t lastTone2Out = 0;
  int16_t volTable[16] = { 90, 87, 81, 75, 64, 57, 46, 40, 31, 26, 18, 12, 9, 5, 3, 0 };
  int16_t sampleBuffer[BUFFER_SIZE];
  volatile int head = 0;
  volatile int tail = 0;

  static const int LP_SHIFT = SOUND_RATE >= 32768 ? 3 : 2;
  int32_t lpState = 0;

public:
  void writePort(uint8_t val) {
    if (val & 0x80) {
      latchedChannel = (val >> 5) & 0x03;
      latchedType = (val >> 4) & 0x01;

      if (latchedType == 1) {
        volume[latchedChannel] = val & 0x0F;
        if (latchedChannel < 3) {
          scc_v[latchedChannel] = 15 - volume[latchedChannel];
        }
      } else {
        if (latchedChannel < 3) {
          tonePeriod[latchedChannel] = (tonePeriod[latchedChannel] & 0x3F0) | (val & 0x0F);
          scc_f[latchedChannel] = (tonePeriod[latchedChannel] <= PSG_CUTOFF) ? 0 : tonePeriod[latchedChannel];
        } else {
          noiseControl = val & 0x07;
          lfsr = 0x4000;
        }
      }
    } else {
      if (latchedType == 1) {
        volume[latchedChannel] = val & 0x0F;
        if (latchedChannel < 3) {
          scc_v[latchedChannel] = 15 - volume[latchedChannel];
        }
      } else {
        if (latchedChannel < 3) {
          tonePeriod[latchedChannel] = (tonePeriod[latchedChannel] & 0x00F) | ((val & 0x3F) << 4);
          scc_f[latchedChannel] = (tonePeriod[latchedChannel] <= PSG_CUTOFF) ? 0 : tonePeriod[latchedChannel];
        } else {
          noiseControl = val & 0x07;
          lfsr = 0x4000;
        }
      }
    }
  }

  void fillBuffer() {
    if (tickStep == 0) {
      int rate = sampleRate();
      if (rate > 0) setSampleRate(rate);
      else return;
    }

    int nextHead = (head + 1) % BUFFER_SIZE;
    while (nextHead != tail) {
      sampleBuffer[head] = calculateNextSample();
      head = nextHead;
      nextHead = (head + 1) % BUFFER_SIZE;
    }
  }

  void setSampleRate(int rate) {
    this->fabgl::WaveformGenerator::setSampleRate(rate);
    if (rate > 0) {
      tickStep = (uint32_t)(((uint64_t)snClock << 16) / rate);
    } else {
      tickStep = (uint32_t)(((uint64_t)snClock << 16) / SOUND_RATE);
    }
  }

  void clearBuffer() {
    head = 0;
    tail = 0;
    lastSample = 0;
    lpState = 0;
    memset(sampleBuffer, 0, sizeof(sampleBuffer));
  }

private:
  int16_t lastSample = 0;
  inline int calculateNextSample() {
    uint32_t curTP[3] = { tonePeriod[0], tonePeriod[1], tonePeriod[2] };
    uint8_t curVol[4] = { volume[0], volume[1], volume[2], volume[3] };
    uint8_t curNC = noiseControl;
    tickAccum += tickStep;
    uint32_t ticks = tickAccum >> 16;
    tickAccum &= 0xFFFF;

    while (ticks--) {
      for (int i = 0; i < 3; i++) {
        toneCounter[i]--;
        if (toneCounter[i] <= 0) {
          toneCounter[i] = (curTP[i] == 0) ? 1 : curTP[i];
          toneOut[i] ^= 1;
        }
      }

      bool triggerNoiseShift = false;
      int shiftRate = curNC & 0x03;

      if (shiftRate == 3) {
        if (toneOut[2] != lastTone2Out) {
          triggerNoiseShift = true;
          lastTone2Out = toneOut[2];
        }
      } else {
        noiseCounter--;
        if (noiseCounter <= 0) {
          noiseCounter = (1 << shiftRate);
          triggerNoiseShift = true;
        }
      }

      if (triggerNoiseShift) {
        int feedback;
        if (curNC & 0x04) {
          feedback = (lfsr & 1) ^ ((lfsr >> 1) & 1);
        } else {
          feedback = (lfsr & 1);
        }
        lfsr = (lfsr >> 1) | (feedback << 14);
        noiseOut = lfsr & 1;
      }
    }

    int32_t mixedSample = 0;
    for (int i = 0; i < 3; i++) {
      if (curTP[i] <= PSG_CUTOFF) mixedSample += volTable[curVol[i]] >> 1;
      else if (!psg2scc && toneOut[i]) mixedSample += volTable[curVol[i]];
    }
    if (noiseOut) mixedSample += volTable[curVol[3]];

    int32_t raw = mixedSample - 128;
    lpState += (raw - lpState) >> LP_SHIFT;
    return (int16_t)lpState;
  }

  int getSample() override {
    if (head == tail) {
      return lastSample;
    }
    lastSample = sampleBuffer[tail];
    tail = (tail + 1) % BUFFER_SIZE;
    return lastSample;
  }

  void setFrequency(int value) override {}
};
SN76489Generator psgGen;

void IRAM_ATTR mk3PsgWrite(uint8_t v) { psgGen.writePort(v); }
void IRAM_ATTR mk3FmWrite(uint8_t isData, uint8_t v) { fmGen->writePort(isData, v); }

static volatile bool cpuHold = false, cpuHeld = false;
static void holdCpu() {
  cpuHold = true;
  while (!cpuHeld) delay(1);
}
static void releaseCpu() {
  cpuHold = false;
  while (cpuHeld) delay(1);
}

void clearStatus() {
  canvas->setBrushColor(Color::Black);
  canvas->fillRectangle(48, 192, 48 + 224, 192 + 8);
}

void flashStatus(const char* msg, int waitMs = 0) {
  clearStatus();
  canvas->setPenColor(Color::White);
  canvas->setBrushColor(Color::Black);
  canvas->drawText(48, 192, msg);

  if (waitMs > 0) {
    delay(waitMs);
    clearStatus();
  }
}

String getSaveFilePath(int slotNumber) {
  if (current_rom_path.length() == 0) {
    return SD_ROOT "/ROM/SAVE/default_" + String(slotNumber) + ".sav";
  }

  int slashIndex = current_rom_path.lastIndexOf('/');
  String fileName = (slashIndex == -1) ? current_rom_path : current_rom_path.substring(slashIndex + 1);

  int dotIndex = fileName.lastIndexOf('.');
  if (dotIndex != -1) {
    fileName = fileName.substring(0, dotIndex);
  }

  String slotSuffix = "";
  slotSuffix = "_" + String(slotNumber);
  return SD_ROOT "/ROM/SAVE/" + fileName + slotSuffix + ".sav";
}

bool writeSramFile(int slotNumber) {
  if (!SD.exists(SD_ROOT "/ROM/SAVE")) { SD.mkdir(SD_ROOT); SD.mkdir(SD_ROOT "/ROM"); SD.mkdir(SD_ROOT "/ROM/SAVE"); }
  File file = SD.open(getSaveFilePath(slotNumber), FILE_WRITE);
  if (!file) return false;
  size_t n = file.write(cart_ram, sizeof(cart_ram));
  file.close();
  return n == sizeof(cart_ram);
}

bool readSramFile(int slotNumber) {
  String savePath = getSaveFilePath(slotNumber);
  if (!SD.exists(savePath)) return false;
  File file = SD.open(savePath, FILE_READ);
  if (!file) return false;
  file.read(cart_ram, sizeof(cart_ram));
  file.close();
  return true;
}

void saveSRAMtoFile(int slotNumber) {
  flashStatus(writeSramFile(slotNumber) ? "SRAM Saved!" : "SRAM Save Failed!", 1000);
}

void loadSRAMfromFile(int slotNumber) {
  String savePath = getSaveFilePath(slotNumber);
  if (!SD.exists(savePath)) {
    flashStatus("No SRAM File Found", 1500);
    return;
  }
  flashStatus(readSramFile(slotNumber) ? "SRAM Loaded!" : "SRAM Load Failed!", 1000);
}

void autoSaveSram() {
  static uint32_t seen = 0, changedAt = 0;
  static bool pending = false;
  uint32_t n = sramChanges;
  if (n != seen) { seen = n; changedAt = millis(); pending = true; return; }
  if (pending && (uint32_t)(millis() - changedAt) >= 2000) {
    pending = false;
    if (!writeSramFile(0)) flashStatus("SRAM Save Failed!", 1000);
  }
}

String getStateFilePath() {
  if (current_rom_path.length() == 0) return SD_ROOT "/ROM/SAVE/default_st.sav";
  int slash = current_rom_path.lastIndexOf('/');
  String name = (slash == -1) ? current_rom_path : current_rom_path.substring(slash + 1);
  int dot = name.lastIndexOf('.');
  if (dot != -1) name = name.substring(0, dot);
  return SD_ROOT "/ROM/SAVE/" + name + "_st.sav";
}

void saveStateToPSRAM() {
  if (!g_psram_state) return;
  holdCpu();
  memcpy(g_psram_state->magic, "SMS2", 4);
  vdp.saveState(g_psram_state->vdp);
  memcpy(g_psram_state->cpu_state, &cpu, z80_state_size);
  memcpy(g_psram_state->ram,       main_ram, 0x2000);
  memcpy(g_psram_state->sram_data, cart_ram, sizeof(cart_ram));
  for (int i = 0; i < 3; i++)
    g_psram_state->bank_regs[i] = (uint8_t)((bank_ptrs[i] - game_rom_ptr) / 0x4000);
  g_psram_state->sram_enabled  = sram_enabled;
  g_psram_state->sram_bank     = sram_bank;
  g_psram_state->mapper_type   = (uint8_t)smsMapper;
  g_psram_state->mapper_locked = sega_mapper_locked;
  if (fmGen) fmGen->getFullState(&g_psram_state->fm_opll, g_psram_state->fm_patch_idx);
  g_psram_state->ym2413_en  = ym2413_enabled;
  g_psram_state->psg2scc_en = psg2scc;
  g_psram_state->valid = true;
  releaseCpu();
  flashStatus("STATE SAVED", 800);
}

void loadStateFromPSRAM() {
  if (!g_psram_state || !g_psram_state->valid) {
    flashStatus("NO STATE", 1000);
    return;
  }
  holdCpu();
  vdp.loadState(g_psram_state->vdp);
  memcpy(&cpu,      g_psram_state->cpu_state,  z80_state_size);
  memcpy(main_ram,  g_psram_state->ram,        0x2000);
  memcpy(cart_ram,  g_psram_state->sram_data,  sizeof(cart_ram));
  for (int i = 0; i < 3; i++)
    bank_ptrs[i] = &game_rom_ptr[g_psram_state->bank_regs[i] * 0x4000];
  sram_enabled     = g_psram_state->sram_enabled;
  sram_bank        = g_psram_state->sram_bank;
  smsMapper        = (SmsMapperType)g_psram_state->mapper_type;
  sega_mapper_locked = g_psram_state->mapper_locked;
  ym2413_enabled   = g_psram_state->ym2413_en;
  psg2scc          = g_psram_state->psg2scc_en;
  if (fmGen) fmGen->setFullState(&g_psram_state->fm_opll, g_psram_state->fm_patch_idx);
  update_memory_map();
  releaseCpu();
  flashStatus("STATE LOADED", 800);
}

void saveStateToSD() {
  if (!g_psram_state || !g_psram_state->valid) {
    flashStatus("NO STATE IN PSRAM", 1500);
    return;
  }
  if (!SD.exists(SD_ROOT "/ROM/SAVE")) { SD.mkdir(SD_ROOT); SD.mkdir(SD_ROOT "/ROM"); SD.mkdir(SD_ROOT "/ROM/SAVE"); }
  String path = getStateFilePath();
  File f = SD.open(path, FILE_WRITE);
  if (!f) { flashStatus("STATE SD WRITE FAIL", 2000); return; }
  f.write((const uint8_t*)g_psram_state, sizeof(SaveState));
  f.close();
  flashStatus("STATE -> SD OK", 1000);
}

void loadStateFromSD() {
  if (!g_psram_state) return;
  String path = getStateFilePath();
  if (!SD.exists(path)) { flashStatus("NO STATE FILE", 1500); return; }
  File f = SD.open(path, FILE_READ);
  if (!f) { flashStatus("STATE SD READ FAIL", 2000); return; }
  f.read((uint8_t*)g_psram_state, sizeof(SaveState));
  f.close();
  if (memcmp(g_psram_state->magic, "SMS2", 4) != 0) {
    g_psram_state->valid = false;
    flashStatus("STATE FILE CORRUPT", 2000);
    return;
  }
  flashStatus("SD -> PSRAM OK", 1000);
}

uint8_t kbdJoyState = 0x3F;

#define PAD_FILE SD_ROOT "/PAD.CFG"
static bool padSwap = false;
static inline uint8_t padSwapBits(uint8_t v) {
  return padSwap ? (uint8_t)((v & 0xCF) | ((v & 0x10) << 1) | ((v & 0x20) >> 1)) : v;
}
static void loadPadLayout() {
  File f = SD.open(PAD_FILE, FILE_READ);
  if (!f) return;
  padSwap = f.read() == '2';
  f.close();
}
static void savePadLayout() {
  SD.remove(PAD_FILE);
  File f = SD.open(PAD_FILE, FILE_WRITE);
  if (!f) return;
  f.write((uint8_t)(padSwap ? '2' : '1'));
  f.close();
}
static const char *padLayoutLabel() { return padSwap ? "1 2 = 2 1" : "1 2 = 1 2"; }
char msgBuf[32];
void updateKeyboard() {
  static bool isBreak = false;
  static bool isE0 = false;
  static bool isShift = false;
  static bool f5_held = false;
  static bool f6_held = false;
  static bool f7_held = false;
  static bool f8_held = false;
  static bool f9_held = false;
  static bool f10_held = false;
  static bool f11_held = false;
  static bool f12_held = false;

  auto kb = PS2Controller.keyboard();
  if (!kb) return;
  int count = kb->scancodeAvailable();
  if (count <= 0) return;

  while (count--) {
    int sc = kb->getNextScancode(0);
    if (sc == -1) break;

    if (sc == 0xF0) {
      isBreak = true;
      continue;
    }
    if (sc == 0xE0) {
      isE0 = true;
      continue;
    }
    if (sc == 0x12 || sc == 0x59) {
      isShift = !isBreak;
    }

    if (sc == 0x03) {
      if (!isBreak && !f5_held) {
        f5_held = true;
        if (isShift) {
          saveStateToSD();
        } else {
          loadStateFromSD();
        }
      } else if (isBreak) f5_held = false;
    } else if (sc == 0x0B) {
      if (!isBreak && !f6_held) {
        f6_held = true;
        if (isShift) {
          saveStateToPSRAM();
        } else {
          loadStateFromPSRAM();
        }
      } else if (isBreak) f6_held = false;
    } else if (sc == 0x83) {
      if (!isBreak && !f7_held) {
        f7_held = true;
        if (!isShift) {
          if (renderCounter == 0) {
            renderCounter = 1;
          } else {
            renderCounter <<= 1;
            if (renderCounter > 16) renderCounter = 0;
          }
          sprintf(msgBuf, "DISPLAY TIMING %d", renderCounter);
          flashStatus(msgBuf, 1000);
        } else {
          sprintf(msgBuf, "R0=%02X R1=%02X R8=%02X R9=%02X",
                  vdp.reg_[0], vdp.reg_[1], vdp.reg_[8], vdp.reg_[9]);
          flashStatus(msgBuf, 3000);
        }
      } else if (isBreak) f7_held = false;
    } else if (sc == 0x0A) {
      if (!isBreak && !f8_held) {
        f8_held = true;
        if (!isShift) {
          if (!psg2scc) {
            psg2scc = true;
            scc_enable = 0x07;
            flashStatus("SCC ENABLED", 1000);
          } else {
            psg2scc = false;
            scc_enable = 0;
            flashStatus("SCC DISABLED", 1000);
          }
        } else {
          vdp.noSpriteLimit = !vdp.noSpriteLimit;
          flashStatus(vdp.noSpriteLimit ? "NO LIMIT SPRITES" : "LIMIT SPRITES", 1000);
        }
      } else if (isBreak) f8_held = false;
    } else if (sc == 0x01) {
      if (!isBreak && !f9_held) {
        f9_held = true;
        if (!isShift) {
          loadSRAMfromFile(2);
        } else {
          saveSRAMtoFile(2);
        }
      } else if (isBreak) f9_held = false;
    } else if (sc == 0x09) {
      if (!isBreak && !f10_held) {
        f10_held = true;
        if (!isShift) {
          loadSRAMfromFile(1);
        } else {
          saveSRAMtoFile(1);
        }
      } else if (isBreak) f10_held = false;
    } else if (sc == 0x78) {
      if (!isBreak && !f11_held) {
        f11_held = true;
        if (!isShift) {
          loadSRAMfromFile(0);
        } else {
          saveSRAMtoFile(0);
        }
      } else if (isBreak) f11_held = false;
    } else if (sc == 0x07) {
      if (!isBreak && !f12_held) {
        f12_held = true;
        if (isShift) {
          ESP.restart();
        } else {
          nmiRequest = true;
        }
      } else if (isBreak) f12_held = false;
    }

    if (isE0) {
      switch (sc) {
        case 0x75:
          if (isBreak) kbdJoyState |= (1 << 0);
          else kbdJoyState &= ~(1 << 0);
          break;
        case 0x72:
          if (isBreak) kbdJoyState |= (1 << 1);
          else kbdJoyState &= ~(1 << 1);
          break;
        case 0x6B:
          if (isBreak) kbdJoyState |= (1 << 2);
          else kbdJoyState &= ~(1 << 2);
          break;
        case 0x74:
          if (isBreak) kbdJoyState |= (1 << 3);
          else kbdJoyState &= ~(1 << 3);
          break;
        default: break;
      }
    } else {
      switch (sc) {
        case 0x1A:
          if (isBreak) kbdJoyState |= (padSwap ? (1 << 5) : (1 << 4));
          else kbdJoyState &= ~(padSwap ? (1 << 5) : (1 << 4));
          break;
        case 0x22:
          if (isBreak) kbdJoyState |= (padSwap ? (1 << 4) : (1 << 5));
          else kbdJoyState &= ~(padSwap ? (1 << 4) : (1 << 5));
          break;
        default: break;
      }
    }

    isBreak = false;
    isE0 = false;
  }
}

void IRAM_ATTR updateController(bool hold) {
  static uint8_t last_a = 0x3F, last_b = 0x3F;
  sms_joy_state_a = hold ? last_a : 0x3F;
  sms_joy_state_b = hold ? last_b : 0x3F;

  static bool btn3_held_a = false;
  static bool btn3_held_b = false;

  while (Serial1.available() > 0) {
    uint8_t joy_bits = Serial1.read();
    if (!(joy_bits & 0x70)) ESP.restart();

    if (joy_bits & 0x80) {
      sms_joy_state_b = padSwapBits(joy_bits & 0x3F);
      if (!(joy_bits & 0x40)) {
        if (!btn3_held_b) {
          btn3_held_b = true;
          nmiRequest = true;
        }
      } else {
        btn3_held_b = false;
      }

    } else {
      sms_joy_state_a = padSwapBits(joy_bits & 0x3F);

      if (!(joy_bits & 0x40)) {
        if (!btn3_held_a) {
          btn3_held_a = true;
          nmiRequest = true;
        }
      } else {
        btn3_held_a = false;
      }
    }
  }
  last_a = sms_joy_state_a;
  last_b = sms_joy_state_b;

  if ((sms_joy_state_a & 0x3F) == 0x3F) {
    sms_joy_state_a = kbdJoyState & 0x3F;
  }
}

void listROMs() {
  if (cachedDir == current_dir && !cachedRomFiles.empty()) {
    romFiles = cachedRomFiles;
    return;
  }

  romFiles.clear();

  const String EXT_SMS = "SMS";
  const String EXT_SG = "SG";

  if (!SD.exists(current_dir.c_str())) {
    if (current_dir == SD_ROOT "/ROM") { SD.mkdir(SD_ROOT); SD.mkdir(SD_ROOT "/ROM"); return; }
    else { current_dir = SD_ROOT "/ROM"; }
  }

  if (current_dir != SD_ROOT "/ROM" && current_dir != SD_ROOT "/ROM/") {
    romFiles.push_back("..");
  }

  File dir = SD.open(current_dir.c_str());
  if (!dir || !dir.isDirectory()) return;

  while (File file = dir.openNextFile()) {
    String name = file.name();

    if (file.isDirectory()) {
      romFiles.push_back(name + "/");
    } else {
      int dotIdx = name.lastIndexOf('.');
      if (dotIdx != -1) {
        String ext = name.substring(dotIdx + 1);
        ext.toUpperCase();
        if (ext == EXT_SMS || ext == EXT_SG) {
          romFiles.push_back(name);
        }
      }
    }
    file.close();
  }
  dir.close();

  cachedRomFiles = romFiles;
  cachedDir = current_dir;
}

#if EMU_SWITCH
static int emuNext = -1;
#endif

bool selectRomMenu() {
  listROMs();

  if (romFiles.empty()) {
    Serial.println("No ROM files found in /ROM/");
    return false;
  }

  auto kbd = PS2Controller.keyboard();
  auto penFor = [&](int idx, bool sel) {
    const String &s = romFiles[idx];
    if (sel) canvas->setPenColor(RGB888(255, 255, 85));
    else if (s == ".." || s.endsWith("/")) canvas->setPenColor(RGB888(85, 255, 255));
    else canvas->setPenColor(RGB888(255, 255, 255));
  };
  auto rowText = [&](int idx) { return romFiles[idx].c_str(); };
  int cursor = 0;
  int prevCursor = 0;
  int topIndex = 0;
  int prevTopIndex = -1;
  const int maxRows = 18;
  bool selected = false, cancelled = false;
  bool selHeld = true;
  bool joyC = false, joyCHeld = true;
  bool needRedrawAll = true;
  bool needClear = true;

  while (!selected && !cancelled) {
    if (cursor < topIndex) topIndex = cursor;
    if (cursor >= topIndex + maxRows) topIndex = cursor - maxRows + 1;

    if (topIndex != prevTopIndex) {
      needRedrawAll = true;
      prevTopIndex = topIndex;
    }

    if (needRedrawAll) {
      if (needClear) {
        canvas->setBrushColor(RGB888(0, 0, 85));
        canvas->clear();
        canvas->setPenColor(RGB888(255, 255, 255));
        canvas->drawText(40, 5, "--- SEGA MARK3 ROM SELECTOR ---");
        canvas->setPenColor(RGB888(85, 255, 255));
        canvas->drawText(20, 191, "ENTER:OK  ESC:BACK  (JOY: 1/2=OK C=BACK)");
        needClear = false;
      }

      for (int i = 0; i < maxRows; ++i) {
        int idx = topIndex + i;
        int y = 25 + (i * 9);
        canvas->setBrushColor(RGB888(0, 0, 85));
        canvas->fillRectangle(10, y, 310, y + 8);
        if (idx >= (int)romFiles.size()) continue;
        penFor(idx, idx == cursor);
        canvas->drawText(20, y, rowText(idx));
      }
      needRedrawAll = false;
    } else {
      int oldLocalIdx = prevCursor - topIndex;
      if (oldLocalIdx >= 0 && oldLocalIdx < maxRows) {
        int oldY = 25 + (oldLocalIdx * 9);
        canvas->setBrushColor(RGB888(0, 0, 85));
        canvas->fillRectangle(10, oldY, 310, oldY + 8);
        penFor(prevCursor, false);
        canvas->drawText(20, oldY, rowText(prevCursor));
      }

      int newLocalIdx = cursor - topIndex;
      if (newLocalIdx >= 0 && newLocalIdx < maxRows) {
        int newY = 25 + (newLocalIdx * 9);
        canvas->setBrushColor(RGB888(0, 0, 85));
        canvas->fillRectangle(10, newY, 310, newY + 8);
        penFor(cursor, true);
        canvas->drawText(20, newY, rowText(cursor));
      }
    }

    if (needRedrawAll || prevCursor != cursor) {
      canvas->swapBuffers();
    }
    prevCursor = cursor;
    bool keyPressed = false;
    bool doSelect = false;

    int sc;
    static bool isBreak = false;
    while (kbd && (sc = kbd->getNextScancode(0)) != -1) {
      if (sc == 0xF0) {
        isBreak = true;
        continue;
      }
      if (sc == 0xE0) { continue; }

      if (!isBreak) {
        if (sc == 0x75) {
          if (cursor > 0) cursor--;
          keyPressed = true;
        } else if (sc == 0x72) {
          if (cursor < (int)romFiles.size() - 1) cursor++;
          keyPressed = true;
        } else if (sc == 0x1A || sc == 0x22 || sc == 0x5A) {
          doSelect = true;
          keyPressed = true;
        } else if (sc == 0x76) {
          cancelled = true;
          keyPressed = true;
        }
      }
      isBreak = false;
      if (keyPressed) break;
    }

    if (!keyPressed && !selected) {
      sms_joy_state_a = 0x3F;
      while (Serial1.available() > 0) {
        uint8_t joy_bits = Serial1.read();
        if (joy_bits & 0x80) sms_joy_state_b = joy_bits & 0x3F;
        else { sms_joy_state_a = joy_bits & 0x3F; joyC = !(joy_bits & 0x40); }
      }
      if (joyC && !joyCHeld) cancelled = true;
      joyCHeld = joyC;

      uint8_t ctrlPressed = ~sms_joy_state_a & 0x3F;
      const bool selBtn = (ctrlPressed & ((1 << 4) | (1 << 5))) != 0;
      if (ctrlPressed & (1 << 0)) {
        if (cursor > 0) cursor--;
      } else if (ctrlPressed & (1 << 1)) {
        if (cursor < (int)romFiles.size() - 1) cursor++;
      } else if (selBtn && !selHeld) {
        doSelect = true;
      }
      selHeld = selBtn;
    }

    if (doSelect) {
      String chosen = romFiles[cursor];

      if (chosen == "..") {
        int lastSlash = current_dir.lastIndexOf('/');
        if (lastSlash > 0) {
          current_dir = current_dir.substring(0, lastSlash);
        } else {
          current_dir = SD_ROOT "/ROM";
        }
        listROMs();
        cursor = 0; prevCursor = 0; topIndex = 0; prevTopIndex = -1; needRedrawAll = true; needClear = true;
      } else if (chosen.endsWith("/")) {
        String folderName = chosen.substring(0, chosen.length() - 1);
        if (current_dir.endsWith("/")) current_dir += folderName;
        else current_dir += "/" + folderName;
        listROMs();
        cursor = 0; prevCursor = 0; topIndex = 0; prevTopIndex = -1; needRedrawAll = true; needClear = true;
      } else {
        if (current_dir.endsWith("/")) selectedRom = current_dir + chosen;
        else selectedRom = current_dir + "/" + chosen;
        selected = true;
      }
    }

    if (selected) {
      File f = SD.open(selectedRom.c_str());
      if (f) {
        Serial.println("========================================");
        Serial.printf("Loading ROM: %s\n", romFiles[cursor].c_str());
        Serial.printf("File Size:   %d bytes\n", f.size());
        Serial.println("========================================");
        f.close();
      }
      current_rom_path = selectedRom;
    }
    delay(80);
  }

  if (kbd) {
    while (kbd->getNextScancode(0) != -1) delay(100);
  }
  kbdJoyState = 0x3F;

  canvas->setBrushColor(RGB888(0, 0, 0));
  canvas->clear();
  canvas->swapBuffers();
  canvas->clear();
  return selected;
}

static const int MENU_SD = 2;
#if EMU_SWITCH
static const int MENU_NEXT = 3, MENU_RUN = 4;
#else
static const int MENU_RUN = 3;
#endif

void bootMenu() {
  auto kbd = PS2Controller.keyboard();
  const int NITEMS = MENU_RUN + 1, X0 = 16, Y0 = 40, DY = 14;
  loadPadLayout();
#if EMU_SWITCH
  emuNext = emuNextInit("MARKIII");
#endif
  int pos = 0;
  const char *msg = nullptr;
  bool isBreak = false, full = true;
  uint8_t padPrev = 0x7F;
  uint32_t padRx = millis();
  uint8_t pad = 0x7F;
  char shown[MENU_RUN + 3][52];
  for (;;) {
    if (full) {
      canvas->setBrushColor(RGB888(0, 0, 85));
      canvas->clear();
      canvas->setPenColor(RGB888(255, 255, 255));
      canvas->drawText(X0, 12, "SEGA MARK III  BOOT MENU");
      memset(shown, 0, sizeof(shown));
      full = false;
    }
    for (int i = 0; i < NITEMS; i++) {
      char line[48];
      if (i == 0) {
        String name = selectedRom.substring(selectedRom.lastIndexOf('/') + 1);
        if (name.length() > 25) name = name.substring(0, 24) + "~";
        snprintf(line, sizeof(line), "ROM     : %s", name.c_str());
      } else if (i == 1) {
        snprintf(line, sizeof(line), "Buttons : %s", padLayoutLabel());
      } else if (i == MENU_SD) {
        char m[26];
        emuSdLabel(m, sizeof(m));
        snprintf(line, sizeof(line), "SD      : %s", m);
#if EMU_SWITCH
      } else if (i == MENU_NEXT) {
        char m[27];
        emuNextLabel(emuNext, "MARKIII", m, sizeof(m));
        snprintf(line, sizeof(line), "Next    : %s", m);
#endif
      } else {
        snprintf(line, sizeof(line), "Run");
      }
      char s[52];
      snprintf(s, sizeof(s), "%c%s", i == pos ? 'S' : 'N', line);
      if (strcmp(s, shown[i]) == 0) continue;
      strcpy(shown[i], s);
      const int y = Y0 + i * DY;
      canvas->setBrushColor(i == pos ? RGB888(255, 255, 255) : RGB888(0, 0, 85));
      canvas->fillRectangle(X0 - 4, y - 3, 307, y + 9);
      canvas->setPenColor(i == pos ? RGB888(0, 0, 85) : RGB888(255, 255, 255));
      canvas->drawText(X0, y, line);
    }
    const char *help =
      pos == MENU_SD ? "LEFT/RIGHT:CHANGE (AFTER RESET)" :
#if EMU_SWITCH
      pos == MENU_NEXT ? "LEFT/RIGHT:SELECT ENTER:DECIDE" :
#endif
      "UP/DOWN:SELECT ENTER:CHANGE/RUN";
    const char *texts[2] = { help, msg ? msg : "" };
    for (int k = 0; k < 2; k++) {
      if (strcmp(texts[k], shown[NITEMS + k]) == 0) continue;
      snprintf(shown[NITEMS + k], sizeof(shown[0]), "%s", texts[k]);
      const int y = k ? 200 - 20 : 200 - 34;
      canvas->setBrushColor(RGB888(0, 0, 85));
      canvas->fillRectangle(0, y - 1, 319, y + 8);
      canvas->setPenColor(k ? RGB888(255, 85, 85) : RGB888(85, 255, 255));
      canvas->drawText(X0, y, texts[k]);
    }
    canvas->swapBuffers();

    bool redraw = false;
    while (!redraw) {
      int sc = 0;
      if (kbd && kbd->scancodeAvailable()) {
        sc = kbd->getNextScancode(0);
        if (sc == 0xF0) { isBreak = true; continue; }
        if (sc == 0xE0) continue;
        if (isBreak) { isBreak = false; continue; }
      } else {
        while (Serial1.available() > 0) {
          const uint8_t b = Serial1.read();
          if (!(b & 0x80)) { pad = b & 0x7F; padRx = millis(); }
        }
        if (millis() - padRx > 200) pad = 0x7F;
        const uint8_t pressed = (uint8_t)~pad & 0x7F, edge = pressed & ~padPrev;
        padPrev = pressed;
        if (edge & 0x01) sc = 0x75;
        else if (edge & 0x02) sc = 0x72;
        else if (edge & 0x04) sc = 0x6B;
        else if (edge & 0x08) sc = 0x74;
        else if (edge & 0x30) sc = 0x5A;
      }
      if (!sc) { delay(10); continue; }
      if (sc == 0x75) { pos = (pos + NITEMS - 1) % NITEMS; redraw = true; }
      else if (sc == 0x72) { pos = (pos + 1) % NITEMS; redraw = true; }
      else if (pos == MENU_SD && sc == 0x6B) { emuSdStep(-1); redraw = true; }
      else if (pos == MENU_SD && (sc == 0x74 || sc == 0x5A || sc == 0x1A || sc == 0x22)) { emuSdStep(1); redraw = true; }
#if EMU_SWITCH
      else if (pos == MENU_NEXT && sc == 0x6B) { emuNext = emuNextStep(emuNext, -1, "MARKIII"); redraw = true; }
      else if (pos == MENU_NEXT && sc == 0x74) { emuNext = emuNextStep(emuNext, 1, "MARKIII"); redraw = true; }
      else if (sc == 0x5A && pos == MENU_NEXT) { msg = emuNextCommit(emuNext) ? nullptr : "NEXT.TXT WRITE ERROR"; redraw = true; }
#endif
      else if ((sc == 0x5A || sc == 0x1A || sc == 0x22) && pos == 0) {
        msg = selectRomMenu() ? nullptr : romFiles.empty() ? "NO .SMS OR .SG FILES IN " SD_ROOT "/ROM" : nullptr;
        if (selectedRom != "") pos = MENU_RUN;
        padPrev = 0x7F;
        redraw = full = true;
      } else if ((sc == 0x5A || sc == 0x1A || sc == 0x22) && pos == 1) {
        padSwap = !padSwap;
        savePadLayout();
        redraw = true;
      } else if ((sc == 0x5A || sc == 0x1A || sc == 0x22) && pos == MENU_RUN) {
        if (selectedRom != "") break;
        msg = "SELECT A ROM FIRST";
        redraw = true;
      }
    }
    if (!redraw) break;
  }
  if (kbd) {
    while (kbd->getNextScancode(0) != -1) delay(100);
  }
  kbdJoyState = 0x3F;
  canvas->setBrushColor(RGB888(0, 0, 0));
  canvas->clear();
  canvas->swapBuffers();
  canvas->clear();
}

#ifdef USE_SERIAL_DEBUG2
int64_t cpuStatMinUs = INT64_MAX, cpuStatMaxUs = 0, cpuStatSumUs = 0, cpuStatLastPrintUs = 0;
uint32_t cpuStatCount = 0;
int64_t loopStatMinUs = INT64_MAX, loopStatMaxUs = 0, loopStatSumUs = 0, loopStatLastPrintUs = 0;
uint32_t loopStatCount = 0;

void updateLoadStats(int64_t* minUs, int64_t* maxUs, int64_t* sumUs, uint32_t* count, int64_t* lastPrintUs, const char* label, int64_t elapsedUs) {
  if (elapsedUs < *minUs) *minUs = elapsedUs;
  if (elapsedUs > *maxUs) *maxUs = elapsedUs;
  *sumUs += elapsedUs;
  (*count)++;

  int64_t now = esp_timer_get_time();
  if (now - *lastPrintUs >= 1000000) {
    int64_t avgUs = (*count > 0) ? (*sumUs / *count) : 0;
    Serial.printf("%s L%lld M%lld A%lld\n", label, (long long)*minUs, (long long)*maxUs, (long long)avgUs);

    *minUs = INT64_MAX;
    *maxUs = 0;
    *sumUs = 0;
    *count = 0;
    *lastPrintUs = now;
  }
}
#endif

void IRAM_ATTR cpuTask(void* pvParameters) {
  const int64_t frameTimeUs = 16684;
  int64_t nextFrameTime = esp_timer_get_time();
  bool noWait = false, prevNoWait = false;

#ifdef USE_SERIAL_DEBUG2
  Serial.printf("cpuTask started. (core=%d)\n", xPortGetCoreID());
#endif

  while (1) {
#if defined(USE_SIGNAL_DEBUG) || defined(USE_SERIAL_DEBUG2)
    int64_t cpuProfStart = esp_timer_get_time();
#endif
#ifdef USE_SIGNAL_DEBUG
    digitalWrite(14, HIGH);
#endif
    updateController(prevNoWait);
    prevNoWait = noWait;
    nextFrameTime += frameTimeUs;

    mk3RunFrame(&frameReady);
#ifdef USE_SIGNAL_DEBUG
    digitalWrite(14, LOW);
#endif
#ifdef USE_SERIAL_DEBUG2
    updateLoadStats(&cpuStatMinUs, &cpuStatMaxUs, &cpuStatSumUs, &cpuStatCount, &cpuStatLastPrintUs, "CPU", esp_timer_get_time() - cpuProfStart);
#endif
    if (cpuHold) {
      cpuHeld = true;
      while (cpuHold) vTaskDelay(1);
      nextFrameTime = esp_timer_get_time();
      cpuHeld = false;
    }
    int64_t now = esp_timer_get_time();
    int64_t waitTime = nextFrameTime - now;
    noWait = waitTime <= 0;

    if (waitTime > 0) {
      if (waitTime >= 1000) {
        vTaskDelay(pdMS_TO_TICKS(waitTime / 1000));
      }
      while (esp_timer_get_time() < nextFrameTime) {
        asm volatile("nop");
      }
    }
  }
}

void printMemoryStats() {
  size_t free_dram = heap_caps_get_free_size(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
  size_t max_dram_block = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
  size_t free_iram = heap_caps_get_free_size(MALLOC_CAP_EXEC | MALLOC_CAP_INTERNAL);
  size_t max_iram_block = heap_caps_get_largest_free_block(MALLOC_CAP_EXEC | MALLOC_CAP_INTERNAL);
  size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

  Serial.println("\n=== [ESP32 Memory Status at the end of setup()] ===");
  Serial.printf(" 内部高速RAM (DRAM) 空き容量 : %6d バイト (約 %5.1f KB)\n", free_dram, free_dram / 1024.0);
  Serial.printf(" 内部高速RAM (DRAM) 最大連続 : %6d バイト (連続して確保可能な最大サイズ)\n", max_dram_block);
  Serial.printf(" IRAM (Instruction) 空き容量 : %6d バイト (約 %5.1f KB)\n", free_iram, free_iram / 1024.0);
  Serial.printf(" IRAM (Instruction) 最大連続 : %6d バイト\n", max_iram_block);

  if (free_psram > 0) {
    Serial.printf(" 外部 PSRAM         空き容量 : %6d バイト (約 %5.1f KB)\n", free_psram, free_psram / 1024.0);
  } else {
    Serial.println(" 外部 PSRAM         空き容量 : 0 バイト (未搭載、または無効設定)");
  }
  Serial.println("===================================================\n");
}

#ifndef BOARD_HAS_PSRAM
bool psramEnable() {
  if (esp_spiram_init() != ESP_OK) return false;
  esp_spiram_init_cache();
  if (!esp_spiram_test()) return false;
  if (esp_spiram_add_to_heapalloc() != ESP_OK) return false;
  heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL);
  return true;
}
#endif

void setup() {
  Serial.begin(115200);
#ifndef BOARD_HAS_PSRAM
  Serial.printf("PSRAM: %s\n", psramEnable() ? "enabled by the sketch" : "init FAILED");
#endif
  Serial1.begin(115200, SERIAL_8N1, 39, -1);
  setCpuFrequencyMhz(240);

  disableCore0WDT();
  disableCore1WDT();
  rtc_wdt_protect_off();
  rtc_wdt_disable();
  esp_task_wdt_delete(NULL);
  delay(100);

  PS2Controller.begin(PS2Preset::KeyboardPort0_MousePort1, fabgl::KbdMode::NoVirtualKeys);
  PS2Controller.keyboard()->begin(GPIO_NUM_33, GPIO_NUM_32, false, false);
  sms_joy_state_a = 0xFF;
  sms_joy_state_b = 0xFF;

  main_ram = (uint8_t*)heap_caps_malloc(0x2000, MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
  memset(main_ram, 0, 0x2000);

  g_psram_state = (SaveState*)ps_malloc(sizeof(SaveState));
  if (g_psram_state) {
    memset(g_psram_state, 0, sizeof(SaveState));
    Serial.printf("SaveState allocated: %d bytes\n", sizeof(SaveState));
  } else {
    Serial.println("SaveState PSRAM alloc FAILED!");
  }

  DisplayController.begin();
  DisplayController.setResolution(VGA_320x200_70Hz, -1, -1, false);
  canvas = new fabgl::Canvas(&DisplayController);

  canvas->setBrushColor(fabgl::Color::Black);
  canvas->clear();
  canvas->swapBuffers();
  canvas->clear();
  if (psramFixMissing()) {
    Serial.printf("ESP32 revision %d needs the PSRAM errata fix: set Tools > PSRAM to \"Enabled\" and build again\n", ESP.getChipRevision());
    char msg[48];
    snprintf(msg, sizeof(msg), "ESP32 REV.%d NEEDS THE PSRAM BUG FIX", ESP.getChipRevision());
    canvas->setPenColor(RGB888(255, 85, 85));
    canvas->drawText(8, 80, msg);
    canvas->drawText(8, 96, "TOOLS > PSRAM > \"Enabled\",");
    canvas->drawText(8, 112, "THEN BUILD AGAIN");
    canvas->swapBuffers();
    while (1) delay(1000);
  }

  soundGenerator.attach(&psgGen);
  for (int i = 0; i < 3; i++) {
    scc_ch[i] = new SCCGenerator();
    soundGenerator.attach(scc_ch[i]);
    scc_ch[i]->enable(true);
  }

  Serial.println("Allocating FM Generator on PSRAM...");
  fmGen = new YM2413Generator();
  Serial.println("FM Generator allocated successfully!");

  soundGenerator.attach(fmGen);
  fmGen->enable(true);
  fmGen->resetOPLL();
  ym2413_enabled = false;

  soundGenerator.setVolume(64);
  soundGenerator.play(true);
  psgGen.enable(true);
  initSCCPresets();

  emuSdLoad(SD_SCLK, SD_MISO, SD_MOSI, SD_CS);
  SPI.begin(emuSd.sclk, emuSd.miso, emuSd.mosi, emuSd.cs);

  const bool sdOK = SD.begin(emuSd.cs, SPI, 40000000);
  if (!sdOK) emuSdFailCanvas(canvas, PS2Controller.keyboard(), 320);
  if (sdOK) {
#if EMU_SWITCH
    emuSwitchCheck("MARKIII");
#endif
    bootMenu();

    if (selectedRom != "") {
      File romFile = SD.open(selectedRom.c_str());
      if (romFile) {
        uint32_t original_size = romFile.size();

        uint32_t header_offset = 0;
        if ((original_size % 0x4000) == 512) {
          header_offset = 512;
          original_size -= 512;
        }

        rom_size = 1;
        while (rom_size < original_size) rom_size <<= 1;
        if (rom_size < 0x8000) rom_size = 0x8000;

        bank_mask = (rom_size / 0x4000) - 1;

        if (game_rom_ptr) free(game_rom_ptr);
        game_rom_ptr = (uint8_t*)ps_malloc(rom_size);

        if (game_rom_ptr) {
          memset(game_rom_ptr, 0xFF, rom_size);
          romFile.seek(header_offset);
          {
            size_t totalRead = 0;
            while (totalRead < original_size) {
              size_t chunk = min((size_t)4096, (size_t)(original_size - totalRead));
              size_t n = romFile.read(game_rom_ptr + totalRead, chunk);
              if (n == 0) break;
              totalRead += n;
            }
            Serial.printf("ROM bytes read: %u / %u\n", (unsigned)totalRead, (unsigned)original_size);
          }

          sega_mapper_locked = false;
          sram_enabled = false;
          smsMapper = SMS_MAPPER_SEGA;

          currentVideoMode = determineVideoMode(selectedRom, game_rom_ptr, rom_size);
          Serial.printf("Selected ROM: %s -> video mode %s\n",
                        selectedRom.c_str(),
                        currentVideoMode == VideoMode::MODE4 ? "MODE4" : "TMS9918A");

          Serial.printf("ROM Loaded to PSRAM: %d bytes\n", original_size);

          uint32_t num_banks = rom_size / 0x4000;
          bank_ptrs[0] = &game_rom_ptr[0 * 0x4000];
          bank_ptrs[1] = &game_rom_ptr[(1 % num_banks) * 0x4000];
          bank_ptrs[2] = &game_rom_ptr[(2 % num_banks) * 0x4000];

          Serial.println("Memory mapping initialized.");
        }
      } else {
        Serial.println("Failed to allocate PSRAM for ROM!");
      }
      romFile.close();
    }
  }

  {
    DisplayController.processPrimitives();
    static uint8_t *rows[SCREEN_H];
    uint8_t *spare = nullptr;
    for (int y = 0; y < SCREEN_H; y++) {
      uint8_t *row = DisplayController.getScanline(y);
      if (!row) {
        if (!spare) {
          spare = (uint8_t*)heap_caps_malloc(320, MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
          Serial.printf("VIEWPORT: only %d rows\n", y);
        }
        row = spare;
      }
      rows[y] = row + 32;
    }
    vdp.init(rows, DisplayController.createRawPixel(fabgl::RGB222(0, 0, 0)));
  }

  memset(cart_ram, 0, sizeof(cart_ram));
  if (readSramFile(0)) Serial.println("SRAM (slot 0) loaded");

  z80core_init(&cpu);
  cpu.sp.w = 0xDFFF;

  printMemoryStats();

#if !defined(USE_SERIAL_DEBUG) && !defined(USE_SERIAL_DEBUG2)
  Serial.println("Sega Mark III / SMS Booting...");
  Serial.end();
#else
  Serial.println("Sega Mark III / SMS Booting with Debug Serial...");
#endif

#ifdef USE_SIGNAL_DEBUG
  SPI.end();
  SD.end();
  pinMode(14, OUTPUT);
  pinMode(2, OUTPUT);
#endif
  update_memory_map();
  xTaskCreatePinnedToCore(cpuTask, "cpuTask", 8192, NULL, 24, NULL, 0);
}

void updateAllSound() {
  psgGen.fillBuffer();

  if (psg2scc) {
    updateSCCSound();
    for (int i = 0; i < 3; i++) {
      if (scc_ch[i]) {
        scc_ch[i]->fillBuffer();
      }
    }
  } else {
    for (int i = 0; i < 5; i++) {
      if (scc_ch[i]) {
        scc_ch[i]->updateParams((int8_t*)scc_waveform[0], 0, 0);
        scc_ch[i]->fillBuffer();
      }
    }
    if (ym2413_enabled || fmGen->touched()) {
      fmGen->fillBuffer();
    }
  }
}

#ifdef USE_SERIAL_DEBUG
static int64_t c1_snd = 0, c1_blit = 0, c1_inp = 0;
static int64_t c1_winStart = 0;
static int c1_iter = 0, c1_frames = 0;
#endif

void loop() {
#ifdef USE_SERIAL_DEBUG
  int64_t t0 = esp_timer_get_time();
  if (c1_winStart == 0) c1_winStart = t0;
#endif

  updateAllSound();

#ifdef USE_SERIAL_DEBUG
  int64_t t1 = esp_timer_get_time();
  c1_snd += t1 - t0;
  c1_iter++;
#endif

  if (frameReady) {
    frameReady = false;
#if defined(USE_SIGNAL_DEBUG) || defined(USE_SERIAL_DEBUG2)
    int64_t loopProfStart = esp_timer_get_time();
#endif
#ifdef USE_SIGNAL_DEBUG
    digitalWrite(2, HIGH);
#endif
    DisplayController.processPrimitives();
#ifdef USE_SERIAL_DEBUG
    int64_t t2 = esp_timer_get_time();
    c1_blit += t2 - t1;
    c1_frames++;
#endif
    updateKeyboard();
    autoSaveSram();
#ifdef USE_SERIAL_DEBUG
    c1_inp += esp_timer_get_time() - t2;
#endif
#ifdef USE_SIGNAL_DEBUG
    digitalWrite(2, LOW);
#endif
#ifdef USE_SERIAL_DEBUG2
    updateLoadStats(&loopStatMinUs, &loopStatMaxUs, &loopStatSumUs, &loopStatCount, &loopStatLastPrintUs, "LOOP", esp_timer_get_time() - loopProfStart);
#endif
  } else {
    vTaskDelay(1);
  }

#ifdef USE_SERIAL_DEBUG
  {
    int64_t now = esp_timer_get_time();
    if (now - c1_winStart >= 1000000) {
      int64_t busy = c1_snd + c1_blit + c1_inp;
      Serial.printf("C1/s: snd=%6lld blit=%6lld inp=%5lld busy=%6lld (%2lld%%) frames=%2d iter=%4d | blit/frame=%5lld\n",
                    (long long)c1_snd, (long long)c1_blit, (long long)c1_inp,
                    (long long)busy, (long long)(busy / 10000),
                    c1_frames, c1_iter,
                    (long long)(c1_frames ? c1_blit / c1_frames : 0));
      c1_snd = c1_blit = c1_inp = 0;
      c1_iter = c1_frames = 0;
      c1_winStart = now;
    }
  }
#endif
}
