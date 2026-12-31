/* Epson SPC7110. Derived from ares' spc7110 (ISC; decompressor by neviksti
 * and talarubi); see THIRD_PARTY_ATTRIBUTION.md for the notice and changes. */
#include "spc7110.h"

#include <stdlib.h>
#include <string.h>

#include "spc7110_header.h"

enum { DCU_CLOCKS = 20, MUL_CLOCKS = 30, DIV_CLOCKS = 40 };

typedef struct Decompressor {
  uint64_t pixels;
  uint64_t colormap;     /* most recently used list */
  uint32_t offset;       /* data ROM read position */
  uint32_t result;
  uint16_t range, input;
  uint8_t bpp, bits, output, reserved;
  struct { uint8_t prediction, swap; } context[5][15];
  uint8_t pad[2];
} Decompressor;

/* Guest-visible state only: fixed width, streamed as one block. */
typedef struct State {
  uint64_t last_master;
  Rtc4513 rtc;
  Decompressor dcu;
  uint32_t dcu_address;
  uint16_t dcu_wait, mul_wait, div_wait; /* master clocks left; 0 = idle */
  uint8_t dcu_mode, dcu_offset;
  uint8_t clock_valid;
  uint8_t tile[32];
  uint8_t r[0x40];       /* registers by low address bits */
  uint8_t reserved[3];
} State;

struct Spc7110 {
  const uint8_t *rom;
  uint32_t rom_size, data_size;
  uint32_t expansion_size; /* 0 unless the board carries the third ROM chip */
  uint8_t *ram;
  uint32_t ram_size;
  bool has_rtc;
  State st;
};

/* ---- data ROM ------------------------------------------------------------- */

/* Address-line mirroring for a chip that is not a power of two in size. */
static uint32_t mirror(uint32_t adr, uint32_t size) {
  uint32_t base = 0, mask = 1u << 23;
  if (!size) return 0;
  if (!(size & (size - 1))) return adr & (size - 1);
  while (adr >= size) {
    while (!(adr & mask)) mask >>= 1;
    adr -= mask;
    if (size > mask) { size -= mask; base += mask; }
    mask >>= 1;
  }
  return base + adr;
}

/* Image offset of a data-ROM address, or UINT32_MAX when $4834 hides it. */
static uint32_t data_offset(const Spc7110 *s, uint32_t adr) {
  const unsigned size = s->st.r[0x34] & 3; /* 1, 2, 4 or 8 MiB */
  if (size != 3 && (adr & 0x400000)) return UINT32_MAX;
  adr &= (0x100000u << size) - 1u;
  return SPC7110_PROGRAM_ROM_SIZE + mirror(adr, s->data_size);
}

static uint8_t data_read(const Spc7110 *s, uint32_t adr) {
  const uint32_t off = data_offset(s, adr & 0xffffff);
  return off == UINT32_MAX ? 0 : s->rom[off];
}

uint32_t spc7110_rom_offset(const Spc7110 *s, uint8_t bank, uint16_t adr) {
  if (!s) return UINT32_MAX;
  if (s->expansion_size && bank >= 0x40 && bank < 0x50)
    return SPC7110_EXPANSION_OFFSET +
           (((uint32_t)(bank & 0x0f) << 16 | adr) & (s->expansion_size - 1));
  if (bank < 0xc0 && ((bank & 0x40) || adr < 0x8000)) return UINT32_MAX;
  const uint32_t low = (uint32_t)(bank & 0x0f) << 16 | adr;
  const unsigned window = bank >> 4 & 3;
  if (window == 0) return low; /* program ROM never moves */
  /* 16 Mbit program ROM mode: the second window leaves the data ROM. The 1 MiB
   * chip on every known board repeats there. */
  if (window == 1 && (s->st.r[0x34] & 4)) return low;
  return data_offset(s, (uint32_t)(s->st.r[0x30 + window] & 7) << 20 | low);
}

/* ---- decompressor --------------------------------------------------------- */

static const struct { uint8_t probability, next[2]; } kEvolution[53] = {
  {0x5a, { 1, 1}}, {0x25, { 2, 6}}, {0x11, { 3, 8}},
  {0x08, { 4,10}}, {0x03, { 5,12}}, {0x01, { 5,15}},

  {0x5a, { 7, 7}}, {0x3f, { 8,19}}, {0x2c, { 9,21}},
  {0x20, {10,22}}, {0x17, {11,23}}, {0x11, {12,25}},
  {0x0c, {13,26}}, {0x09, {14,28}}, {0x07, {15,29}},
  {0x05, {16,31}}, {0x04, {17,32}}, {0x03, {18,34}},
  {0x02, { 5,35}},

  {0x5a, {20,20}}, {0x48, {21,39}}, {0x3a, {22,40}},
  {0x2e, {23,42}}, {0x26, {24,44}}, {0x1f, {25,45}},
  {0x19, {26,46}}, {0x15, {27,25}}, {0x11, {28,26}},
  {0x0e, {29,26}}, {0x0b, {30,27}}, {0x09, {31,28}},
  {0x08, {32,29}}, {0x07, {33,30}}, {0x05, {34,31}},
  {0x04, {35,33}}, {0x04, {36,33}}, {0x03, {37,34}},
  {0x02, {38,35}}, {0x02, { 5,36}},

  {0x58, {40,39}}, {0x4d, {41,47}}, {0x43, {42,48}},
  {0x3b, {43,49}}, {0x34, {44,50}}, {0x2e, {45,51}},
  {0x29, {46,44}}, {0x25, {24,45}},

  {0x56, {48,47}}, {0x4f, {49,47}}, {0x47, {50,48}},
  {0x41, {51,49}}, {0x3c, {52,50}}, {0x37, {43,51}},
};

static uint8_t dcu_next(Spc7110 *s) { return data_read(s, s->st.dcu.offset++); }

/* Inverse Morton transform of big-endian packed pixels: odd bits end up in the
 * lower half of the result and even bits in the upper half. */
static uint32_t deinterleave(uint64_t data, unsigned bits) {
  data &= (1ull << bits) - 1;
  data = 0x5555555555555555ull & (data << bits | data >> 1);
  data = 0x3333333333333333ull & (data | data >> 1);
  data = 0x0f0f0f0f0f0f0f0full & (data | data >> 2);
  data = 0x00ff00ff00ff00ffull & (data | data >> 4);
  data = 0x0000ffff0000ffffull & (data | data >> 8);
  return (uint32_t)(data | data >> 16);
}

static uint64_t move_to_front(uint64_t list, unsigned nibble) {
  for (unsigned n = 0; n < 64; n += 4) {
    if ((list >> n & 15) != nibble) continue;
    const uint64_t keep = ~15ull << n;
    return (list & keep) + (list << 4 & ~keep) + nibble;
  }
  return list;
}

static void dcu_initialize(Spc7110 *s, unsigned mode, uint32_t origin) {
  Decompressor *d = &s->st.dcu;
  memset(d, 0, sizeof *d);
  d->bpp = (uint8_t)(1u << mode);
  d->offset = origin;
  d->bits = 8;
  d->range = 0x100;
  d->input = dcu_next(s);
  d->input = (uint16_t)(d->input << 8 | dcu_next(s));
  d->colormap = 0xfedcba9876543210ull;
}

/* Decode eight pixels into d->result. */
static void dcu_decode(Spc7110 *s) {
  Decompressor *d = &s->st.dcu;
  const unsigned bpp = d->bpp;
  for (unsigned pixel = 0; pixel < 8; ++pixel) {
    uint64_t map = d->colormap;
    unsigned diff = 0;
    if (bpp > 1) {
      const uint64_t p = d->pixels;
      const unsigned pa = (unsigned)(bpp == 2 ? p >> 2 & 3 : p & 15);
      const unsigned pb = (unsigned)(bpp == 2 ? p >> 14 & 3 : p >> 28 & 15);
      const unsigned pc = (unsigned)(bpp == 2 ? p >> 16 & 3 : p >> 32 & 15);
      if (pa != pb || pb != pc) {
        const unsigned match = pa ^ pb ^ pc;
        diff = 4;                  /* all three differ */
        if (match == pc) diff = 3; /* a == b */
        if (match == pb) diff = 2; /* c == a */
        if (match == pa) diff = 1; /* b == c */
      }
      d->colormap = move_to_front(d->colormap, pa);
      map = move_to_front(map, pc);
      map = move_to_front(map, pb);
      map = move_to_front(map, pa);
    }
    for (unsigned plane = 0; plane < bpp; ++plane) {
      const unsigned bit = bpp > 1 ? 1u << plane : 1u << (pixel & 3);
      const unsigned history = (bit - 1) & d->output;
      unsigned set = 0;
      if (bpp == 1) set = pixel >= 4;
      if (bpp == 2) set = diff;
      if (plane >= 2 && history <= 1) set = diff;

      uint8_t *const prediction = &d->context[set][bit + history - 1].prediction;
      uint8_t *const swap = &d->context[set][bit + history - 1].swap;
      const unsigned model = *prediction;
      const unsigned probability = kEvolution[model].probability;
      const uint8_t lps_offset = (uint8_t)(d->range - probability);
      const unsigned symbol = d->input >= (unsigned)lps_offset << 8; /* 1 = LPS */
      d->output = (uint8_t)(d->output << 1 | (symbol ^ *swap));
      if (!symbol) {
        d->range = lps_offset;
      } else {
        d->range = (uint16_t)(d->range - lps_offset);
        d->input = (uint16_t)(d->input - (lps_offset << 8));
      }
      while (d->range <= 0x7f) {
        *prediction = kEvolution[model].next[symbol];
        d->range = (uint16_t)(d->range << 1);
        d->input = (uint16_t)(d->input << 1);
        if (--d->bits == 0) {
          d->bits = 8;
          d->input = (uint16_t)(d->input + dcu_next(s));
        }
      }
      if (symbol && probability > 0x55) *swap ^= 1;
    }
    unsigned index = d->output & ((1u << bpp) - 1);
    if (bpp == 1) index ^= (unsigned)(d->pixels >> 15 & 1);
    d->pixels = d->pixels << bpp | (map >> (4 * index) & 15);
  }
  if (bpp == 1) d->result = (uint32_t)d->pixels;
  if (bpp == 2) d->result = deinterleave(d->pixels, 16);
  if (bpp == 4) d->result = deinterleave(deinterleave(d->pixels, 32), 32);
}

static void dcu_load_entry(Spc7110 *s) {
  const uint8_t *r = s->st.r;
  const uint32_t entry = (r[1] | (uint32_t)r[2] << 8 | (uint32_t)r[3] << 16) +
                         ((uint32_t)r[4] << 2);
  s->st.dcu_mode = data_read(s, entry) & 3;
  s->st.dcu_address = ((uint32_t)data_read(s, entry + 1) << 16 |
                       (uint32_t)data_read(s, entry + 2) << 8 |
                       data_read(s, entry + 3)) & 0x7fffff;
}

static void dcu_finish(Spc7110 *s) {
  State *st = &s->st;
  if (!st->dcu_wait) return;
  st->dcu_wait = 0;
  if (st->dcu_mode == 3) return; /* invalid: the ready bit never comes */
  dcu_initialize(s, st->dcu_mode, st->dcu_address);
  dcu_decode(s);
  unsigned seek = st->r[0x0b] & 2 ? st->r[5] | (unsigned)st->r[6] << 8 : 0;
  while (seek--) dcu_decode(s);
  st->r[0x0c] |= 0x80;
  st->dcu_offset = 0;
}

static uint8_t dcu_read(Spc7110 *s) {
  State *st = &s->st;
  /* A data read implies the program allowed for the start-up time. Compiled
   * code charges clocks per block, so finish here instead of returning 0. */
  dcu_finish(s);
  if (!(st->r[0x0c] & 0x80)) return 0;
  if (st->dcu_offset == 0) {
    for (unsigned row = 0; row < 8; ++row) {
      const uint32_t v = st->dcu.result;
      if (st->dcu.bpp == 1) {
        st->tile[row] = (uint8_t)v;
      } else {
        st->tile[row * 2] = (uint8_t)v;
        st->tile[row * 2 + 1] = (uint8_t)(v >> 8);
        if (st->dcu.bpp == 4) {
          st->tile[row * 2 + 16] = (uint8_t)(v >> 16);
          st->tile[row * 2 + 17] = (uint8_t)(v >> 24);
        }
      }
      unsigned seek = st->r[0x0b] & 1 ? st->r[7] : 1;
      while (seek--) dcu_decode(s);
    }
  }
  const uint8_t v = st->tile[st->dcu_offset];
  st->dcu_offset = (uint8_t)((st->dcu_offset + 1) & (8 * st->dcu.bpp - 1));
  return v;
}

/* ---- data port ------------------------------------------------------------ */

static uint32_t port_offset(const State *st) {
  return st->r[0x11] | (uint32_t)st->r[0x12] << 8 | (uint32_t)st->r[0x13] << 16;
}

static void port_set_offset(State *st, uint32_t v) {
  st->r[0x11] = (uint8_t)v;
  st->r[0x12] = (uint8_t)(v >> 8);
  st->r[0x13] = (uint8_t)(v >> 16 & 0x7f);
}

/* A 16-bit register pair, sign-extended when `mode_bit` is set in $4818. */
static uint32_t port_word(const State *st, unsigned reg, unsigned mode_bit) {
  const uint16_t v = (uint16_t)(st->r[reg] | st->r[reg + 1] << 8);
  return st->r[0x18] & mode_bit ? (uint32_t)(int32_t)(int16_t)v : v;
}

static void port_fetch(Spc7110 *s) {
  State *st = &s->st;
  const uint32_t adjust = st->r[0x18] & 2 ? port_word(st, 0x14, 8) : 0;
  st->r[0x10] = data_read(s, port_offset(st) + adjust);
}

static void port_advance(Spc7110 *s) {
  State *st = &s->st;
  const uint32_t stride = st->r[0x18] & 1 ? port_word(st, 0x16, 4) : 1;
  if (st->r[0x18] & 16) {
    const uint32_t adjust = port_word(st, 0x14, 8) + stride;
    st->r[0x14] = (uint8_t)adjust;
    st->r[0x15] = (uint8_t)(adjust >> 8);
  } else {
    port_set_offset(st, port_offset(st) + stride);
  }
  port_fetch(s);
}

/* Add the adjustment to the offset when $4818 bits 5-6 select this trigger. */
static void port_seek(Spc7110 *s, unsigned trigger) {
  State *st = &s->st;
  if (st->r[0x18] >> 5 != trigger) return;
  port_set_offset(st, port_offset(st) + port_word(st, 0x14, 8));
  port_fetch(s);
}

/* ---- arithmetic ----------------------------------------------------------- */

static uint32_t get(const State *st, unsigned reg, unsigned bytes) {
  uint32_t v = 0;
  for (unsigned i = 0; i < bytes; ++i) v |= (uint32_t)st->r[reg + i] << (8 * i);
  return v;
}

static void put(State *st, unsigned reg, uint32_t v, unsigned bytes) {
  for (unsigned i = 0; i < bytes; ++i) st->r[reg + i] = (uint8_t)(v >> (8 * i));
}

static void mul_finish(Spc7110 *s) {
  State *st = &s->st;
  if (!st->mul_wait) return;
  st->mul_wait = 0;
  const uint32_t a = get(st, 0x24, 2), b = get(st, 0x20, 2);
  put(st, 0x28, st->r[0x2e] & 1
      ? (uint32_t)((int32_t)(int16_t)a * (int16_t)b) : a * b, 4);
  st->r[0x2f] &= 0x7f;
}

static void div_finish(Spc7110 *s) {
  State *st = &s->st;
  if (!st->div_wait) return;
  st->div_wait = 0;
  const uint32_t dividend = get(st, 0x20, 4), divisor = get(st, 0x26, 2);
  uint32_t quotient = 0, remainder = dividend; /* division by zero */
  if (divisor && (st->r[0x2e] & 1)) {
    /* 64-bit so $80000000 / -1 wraps instead of trapping the host. */
    const int64_t n = (int32_t)dividend, d = (int16_t)divisor;
    quotient = (uint32_t)(n / d);
    remainder = (uint32_t)(n % d);
  } else if (divisor) {
    quotient = dividend / divisor;
    remainder = dividend % divisor;
  }
  put(st, 0x28, quotient, 4);
  put(st, 0x2c, remainder, 2);
  st->r[0x2f] &= 0x7f;
}

/* ---- registers ------------------------------------------------------------ */

uint8_t spc7110_read(Spc7110 *s, uint16_t adr, uint8_t open_bus) {
  State *st = &s->st;
  if (adr >= 0x4840 && adr <= 0x4842)
    return s->has_rtc ? rtc4513_read(&st->rtc, adr) : open_bus;
  if (adr < 0x4800 || adr > 0x4834) return open_bus;
  const unsigned reg = adr & 0x3f;
  switch (reg) {
    case 0x00: {
      const uint16_t count = (uint16_t)(get(st, 0x09, 2) - 1);
      put(st, 0x09, count, 2);
      return dcu_read(s);
    }
    case 0x08: return 0;
    case 0x10: {
      const uint8_t v = st->r[0x10];
      port_advance(s);
      return v;
    }
    case 0x1a:
      port_seek(s, 3);
      return 0;
    case 0x0d: case 0x0e: case 0x0f: case 0x19:
    case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f:
      return open_bus;
    /* Results: finish a pending operation for the same reason as dcu_read. */
    case 0x28: case 0x29: case 0x2a: case 0x2b: case 0x2c: case 0x2d:
      mul_finish(s);
      div_finish(s);
      return st->r[reg];
    default: return st->r[reg];
  }
}

void spc7110_write(Spc7110 *s, uint16_t adr, uint8_t val) {
  State *st = &s->st;
  if (adr >= 0x4840 && adr <= 0x4842) {
    if (s->has_rtc) rtc4513_write(&st->rtc, adr, val);
    return;
  }
  if (adr < 0x4800 || adr > 0x4834) return;
  const unsigned reg = adr & 0x3f;
  switch (reg) {
    case 0x01: case 0x02: case 0x05: case 0x07: case 0x09: case 0x0a:
    case 0x11: case 0x12: case 0x16: case 0x17:
      st->r[reg] = val; break;
    case 0x03: st->r[reg] = val & 0x7f; break;
    case 0x04: st->r[reg] = val; dcu_load_entry(s); break;
    case 0x06:
      st->r[reg] = val;
      st->r[0x0c] &= 0x7f;
      st->dcu_wait = DCU_CLOCKS;
      break;
    case 0x0b: st->r[reg] = val & 3; break;

    case 0x13: st->r[reg] = val & 0x7f; port_fetch(s); break;
    case 0x14: st->r[reg] = val; port_seek(s, 1); break;
    case 0x15:
      st->r[reg] = val;
      if (st->r[0x18] & 2) port_fetch(s);
      port_seek(s, 2);
      break;
    case 0x18: st->r[reg] = val & 0x7f; port_fetch(s); break;

    /* New operands must not leak into an operation already started. */
    case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x26:
      mul_finish(s); div_finish(s);
      st->r[reg] = val;
      break;
    case 0x25:
      mul_finish(s); div_finish(s);
      st->r[reg] = val;
      st->r[0x2f] |= 0x81;
      st->mul_wait = MUL_CLOCKS;
      break;
    case 0x27:
      mul_finish(s); div_finish(s);
      st->r[reg] = val;
      st->r[0x2f] |= 0x80;
      st->div_wait = DIV_CLOCKS;
      break;
    case 0x2e:
      mul_finish(s); div_finish(s);
      st->r[reg] = val & 1;
      break;

    case 0x30: st->r[reg] = val & 0x87; break;
    case 0x31: case 0x32: case 0x33: case 0x34: st->r[reg] = val & 7; break;
    default: break;
  }
}

/* ---- cartridge bus -------------------------------------------------------- */

static bool is_system_bank(uint8_t bank) { return !(bank & 0x40); }

uint8_t spc7110_cpu_read(Spc7110 *s, uint8_t bank, uint16_t adr, uint8_t open_bus) {
  if (bank == 0x50) return spc7110_read(s, 0x4800, open_bus);
  if (bank == 0x58) return spc7110_read(s, 0x4808, open_bus);
  if (is_system_bank(bank) && adr < 0x8000) {
    if (adr >= 0x6000) {
      if (!s->ram_size || !(s->st.r[0x30] & 0x80)) return 0;
      return s->ram[((uint32_t)(bank & 0x3f) << 13 | (adr & 0x1fff)) & (s->ram_size - 1)];
    }
    return spc7110_read(s, adr, open_bus);
  }
  /* $40-$4F holds the expansion ROM, on the boards that have one. */
  if (bank >= 0x40 && bank < 0x80 && !(bank < 0x50 && s->expansion_size)) return open_bus;
  const uint32_t off = spc7110_rom_offset(s, bank, adr);
  return off == UINT32_MAX ? 0 : s->rom[off]; /* page hidden by $4834 */
}

void spc7110_cpu_write(Spc7110 *s, uint8_t bank, uint16_t adr, uint8_t val) {
  if (bank == 0x50 || bank == 0x58) return; /* $4800/$4808 ignore writes */
  if (!is_system_bank(bank) || adr >= 0x8000) return;
  if (adr < 0x6000) { spc7110_write(s, adr, val); return; }
  if (s->ram_size && (s->st.r[0x30] & 0x80))
    s->ram[((uint32_t)(bank & 0x3f) << 13 | (adr & 0x1fff)) & (s->ram_size - 1)] = val;
}

/* ---- lifetime and time ---------------------------------------------------- */

static void elapse(uint16_t *wait, uint64_t delta, Spc7110 *s, void (*finish)(Spc7110 *)) {
  if (!*wait) return;
  if (delta >= *wait) finish(s);
  else *wait = (uint16_t)(*wait - delta);
}

void spc7110_sync(Spc7110 *s, uint64_t master_clock) {
  if (!s) return;
  State *st = &s->st;
  if (!st->clock_valid) {
    st->clock_valid = 1;
    st->last_master = master_clock;
    return;
  }
  if (master_clock <= st->last_master) {
    /* Compiled code can present the start-of-block clock after an access that
     * used the end-of-block one. Keep the later value, or that span would
     * count twice. A step back of over a second is a new time base. */
    if (st->last_master - master_clock > 21477272u) st->last_master = master_clock;
    return;
  }
  const uint64_t delta = master_clock - st->last_master;
  st->last_master = master_clock;
  elapse(&st->dcu_wait, delta, s, dcu_finish);
  elapse(&st->mul_wait, delta, s, mul_finish);
  elapse(&st->div_wait, delta, s, div_finish);
  if (s->has_rtc) rtc4513_advance(&st->rtc, delta);
}

void spc7110_reset(Spc7110 *s) {
  if (!s) return;
  const Rtc4513 rtc = s->st.rtc; /* battery backed */
  memset(&s->st, 0, sizeof s->st);
  s->st.rtc = rtc;
  rtc4513_reset(&s->st.rtc);
  s->st.dcu.bpp = 1;
  s->st.r[0x32] = 1;
  s->st.r[0x33] = 2;
}

Spc7110 *spc7110_create(const uint8_t *rom, uint32_t rom_size, uint8_t *ram,
                        uint32_t ram_size, bool has_rtc) {
  if (!rom || rom_size <= SPC7110_PROGRAM_ROM_SIZE) return NULL;
  Spc7110 *s = calloc(1, sizeof *s);
  if (!s) return NULL;
  s->rom = rom;
  s->rom_size = rom_size;
  s->data_size = rom_size - SPC7110_PROGRAM_ROM_SIZE;
  if (rom_size == SPC7110_EXPANSION_OFFSET + SPC7110_EXPANSION_SIZE) {
    s->data_size = SPC7110_EXPANSION_OFFSET - SPC7110_PROGRAM_ROM_SIZE;
    s->expansion_size = SPC7110_EXPANSION_SIZE;
  }
  s->ram = ram;
  s->ram_size = ram ? ram_size : 0;
  s->has_rtc = has_rtc;
  spc7110_reset(s);
  /* A board that has never been powered: the calendar runs, set from the host
   * clock. A battery file replaces this. */
  s->st.rtc.calendar = 1;
  if (has_rtc) rtc4513_set_time(&s->st.rtc, rtc4513_host_time());
  return s;
}

void spc7110_destroy(Spc7110 *s) { free(s); }

Rtc4513 *spc7110_rtc(Spc7110 *s) { return s && s->has_rtc ? &s->st.rtc : NULL; }

void spc7110_saveload(Spc7110 *s, struct SaveLoadInfo *sli) {
  if (!s || !sli) return;
  State *st = &s->st;
  sli->func(sli, st, sizeof *st);
  /* A snapshot is a file: keep every value that indexes an array in range. */
  Decompressor *d = &st->dcu;
  if (d->bpp != 2 && d->bpp != 4) d->bpp = 1;
  if (!d->bits || d->bits > 8) d->bits = 8;
  if (d->range < 0x80 || d->range > 0x100) d->range = 0x100; /* 0 never rescales */
  for (unsigned i = 0; i < 5; ++i)
    for (unsigned j = 0; j < 15; ++j) {
      if (d->context[i][j].prediction >= 53) d->context[i][j].prediction = 0;
      d->context[i][j].swap &= 1;
    }
  st->dcu_mode &= 3;
  st->dcu_offset &= (uint8_t)(8 * d->bpp - 1);
  rtc4513_sanitize(&st->rtc);
}
