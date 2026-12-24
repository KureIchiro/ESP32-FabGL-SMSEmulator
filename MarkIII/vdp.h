// ============================================================================
//  vdp.h - Mark III / Master System の VDP(MODE4 と、SG-1000 の TMS9918A のモード)
// ============================================================================
#pragma once
#include <stdint.h>

#define SCREEN_W 256
#define SCREEN_H 192

struct VDPState {
    uint8_t  vram[16384];
    uint8_t  reg[16];
    uint8_t  cram[32];
    uint16_t vaddr;
    uint8_t  vcode;
    uint8_t  vlatch;
    bool     vcmd;
    uint8_t  rbuf;
    uint8_t  linecnt;
    uint8_t  status;
    bool     vint_pending;
    bool     hint_pending;
    uint8_t  read_mode;
};

class VDP {
public:
    void init(uint8_t **rows, uint8_t syncBits);
    void reset();

    void     writeData(uint32_t v);
    uint32_t readData();
    void     writeControl(uint32_t v);
    uint32_t readControl();
    void     renderLine(int y);
    inline __attribute__((always_inline)) void lineEnd(int y) {
        if (y >= 192) vscroll_ = reg_[9];
        if (y <= 192) {
            if (linecnt_ == 0) { linecnt_ = reg_[10]; hint_pending_ = true; }
            else linecnt_--;
        } else {
            linecnt_ = reg_[10];
        }
        if (y == 192) { status_ |= 0x80; vint_pending_ = true; }
    }
    bool irqPending() const {
        return (vint_pending_ && (reg_[1] & 0x20))
            || (hint_pending_ && (reg_[0] & 0x10));
    }

    void     tmsWrite(uint32_t addr, uint32_t v);
    uint32_t tmsRead(uint32_t addr);
    void     tmsRenderFrame();
    bool     tmsIrqPending() const { return (reg_[1] & 0x20) && (status_ & 0x80); }

    void saveState(VDPState &s) const;
    void loadState(const VDPState &s);

    uint8_t  reg_[16];
    uint8_t  cram[32];
    uint16_t vaddr_;
    uint8_t  vcode_;
    uint8_t  vlatch_;
    bool     vcmd_;
    uint8_t  rbuf_;
    uint8_t  linecnt_;
    uint8_t  status_;
    uint8_t  vscroll_;
    uint8_t  read_mode;
    bool     vint_pending_;
    bool     hint_pending_;
    bool     noSpriteLimit;

private:
    bool     sprDirty_;
    uint8_t  sprBuilds_;
    uint16_t sat_;
    uint32_t sync_;
    uint8_t **rows_;
    uint16_t pair_[2][256];
    uint32_t sprMask_[192][2];
public:
    uint8_t  vram[16384] __attribute__((aligned(4)));
private:
    uint32_t chunky_[4096];

    void setCram(unsigned i, uint32_t v);
    void rebuildAll();
    void buildSprites();
    void scanSprites(int y, uint32_t *m) const;
    void drawSprites(int y, uint32_t m0, uint32_t m1, uint8_t *px, const uint32_t *pri, const uint32_t *priEnd, unsigned fine);
};
