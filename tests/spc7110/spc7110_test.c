/* SPC7110 board and RTC-4513 against synthetic images. The decompression
 * digests were produced by ares' own decompressor on the same input. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cart_coprocessor_stubs.h"
#include "snes/snes.h"
#include "snes/spc7110.h"

uint32_t g_interp816_cur_pc;
void cpu_trace_offrails(const char *what, uint32_t adr) { (void)what; (void)adr; }
uint32_t snes_saveload_get_version(void) { return 20; }
void superfx_saveload(SuperFx *p, struct SaveLoadInfo *s) { (void)p; (void)s; }
void cx4_saveload(Cx4 *p, struct SaveLoadInfo *s) { (void)p; (void)s; }
void dsp1_saveload(Dsp1 *p, struct SaveLoadInfo *s) { (void)p; (void)s; }
void sdd1_saveload(Sdd1 *p, struct SaveLoadInfo *s) { (void)p; (void)s; }
void sa1_saveload(Sa1 *p, struct SaveLoadInfo *s) { (void)p; (void)s; }
void sa1_reset(Sa1 *p) { (void)p; }
void cx4_reset(Cx4 *p) { (void)p; }
void dsp1_reset(Dsp1 *p) { (void)p; }
void sdd1_reset(Sdd1 *p) { (void)p; }
void superfx_reset(SuperFx *p) { (void)p; }

static int failures;
static void check(const char *what, uint32_t got, uint32_t want) {
  if (got == want) return;
  fprintf(stderr, "FAIL %s: got %08x want %08x\n", what, got, want);
  failures++;
}

enum { IMAGE = 0x500000, DATA = 0x100000 };
static uint8_t image[IMAGE + 512];
static uint8_t open_bus = 0xa5;
static uint64_t master;
static Snes snes;
static Cart *cart;

static uint8_t rd(uint32_t a) { return cart_read(cart, (uint8_t)(a >> 16), (uint16_t)a); }
static void wr(uint32_t a, uint8_t v) { cart_write(cart, (uint8_t)(a >> 16), (uint16_t)a, v); }
static uint32_t rd32(uint32_t a) {
  return rd(a) | (uint32_t)rd(a + 1) << 8 | (uint32_t)rd(a + 2) << 16 | (uint32_t)rd(a + 3) << 24;
}

static void header(uint8_t *img, uint8_t map, uint8_t type) {
  uint8_t *h = img + 0xffc0;
  memcpy(h, "SYNTHETIC TEST IMAGE ", 21);
  h[0x15] = map; h[0x16] = type; h[0x17] = 13; h[0x18] = 3; h[0x19] = 0; h[0x1a] = 0x33;
  h[-1] = 0;
  h[0x1c] = 0; h[0x1d] = 0; h[0x1e] = 0xff; h[0x1f] = 0xff;
  h[0x3c] = 0; h[0x3d] = 0x80;
}

static void fill(uint8_t *img) {
  uint32_t x = 0x7110;
  for (size_t i = 0; i < IMAGE; ++i) {
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    img[i] = x & 0x700 ? (uint8_t)(x >> 16) : 0;
  }
  for (unsigned m = 0; m < 3; ++m) { /* decompression table at data $000200 */
    uint8_t *e = img + DATA + 0x200 + m * 4;
    e[0] = (uint8_t)m; e[1] = 0x12; e[2] = 0x34; e[3] = (uint8_t)(0x56 + m);
  }
  header(img, 0x3a, 0xf9);
}

static void test_loader(void) {
  uint8_t *img = image + 512;
  fill(img);
  for (int copier = 0; copier <= 512; copier += 512) {
    check("load", snes_loadRom(&snes, img - copier, IMAGE + copier), 1);
    check("type", cart->type, CART_SPC7110);
    check("not padded", cart->romSize, IMAGE);
    check("image size", cart->romImageSize, IMAGE);
    check("ram", cart->ramSize, 0x2000);
  }
  /* ST018 has the same cartridge type on a LoROM map. */
  header(img, 0x20, 0xf5);
  memcpy(img + 0x7fc0, img + 0xffc0, 0x40);
  snes_loadRom(&snes, img, IMAGE);
  check("ST018 is not SPC7110", cart->type != CART_SPC7110, 1);
  fill(img);
  img[0xffd6] = 0xf5;
  snes_loadRom(&snes, img, IMAGE);
  check("no clock on $F5", spc7110_rtc(cart->spc7110) == NULL, 1);
  check("no clock: open bus", rd(0x004840), open_bus);
  fill(img);
  snes_loadRom(&snes, img, IMAGE);
  check("clock on $F9", spc7110_rtc(cart->spc7110) != NULL, 1);
}

static void test_mapping(void) {
  const uint8_t *img = image + 512;
  cart_reset(cart);
  check("program low half absent", cart_getRomPtr(cart, 0x00, 0x7fff) == NULL, 1);
  check("$00 program", rd(0x00f31b), img[0xf31b]);
  check("$8F program", rd(0x8f8001), img[0xf8001]);
  check("$C1 program", rd(0xc11234), img[0x11234]);
  check("reset $D0 page 0", rd(0xd01234), img[DATA + 0x1234]);
  check("reset $E0 repeats in 1 MiB mode", rd(0xe01234), img[DATA + 0x1234]);
  wr(0x004834, 2); /* 4 MiB data ROM */
  check("reset $E0 page 1", rd(0xe01234), img[DATA + 0x101234]);
  check("reset $F0 page 2", rd(0xf01234), img[DATA + 0x201234]);
  wr(0x004831, 3);
  check("$D5 page 3", rd(0xd51234), img[DATA + 0x351234]);
  check("$15 page 3 upper half", rd(0x159234), img[DATA + 0x359234]);
  check("$95 page 3 upper half", rd(0x959234), img[DATA + 0x359234]);
  check("pointer follows the page",
        cart_getRomPtr(cart, 0xd5, 0x1234) == cart->rom + DATA + 0x351234, 1);
  wr(0x004831, 4); /* beyond 4 MiB */
  check("hidden page reads 0", rd(0xd51234), 0);
  check("hidden page has no pointer", cart_getRomPtr(cart, 0xd5, 0x1234) == NULL, 1);
  wr(0x004834, 6);
  check("16 Mbit program mode", rd(0xd51234), img[0x51234]);
  check("unmapped bank is open bus", rd(0x601234), open_bus);

  check("ram off", rd(0x006000), 0);
  wr(0x006000, 0x11);
  wr(0x004830, 0x80);
  check("write while off was dropped", rd(0x006000), 0);
  wr(0x006000, 0x22);
  check("ram on", rd(0x006000), 0x22);
  check("8 KiB mirror in $81", rd(0x816000), 0x22);
  wr(0x004830, 0);
  check("ram off again", rd(0x006000), 0);
  check("contents kept", cart->ram[0], 0x22);
}

/* A third ROM chip at $40-$4F exists only on the full 7 MiB board. */
static void test_expansion(void) {
  const size_t big = 0x700000;
  uint8_t *img = malloc(big);
  check("$40 without the chip", rd(0x401234), open_bus);
  check("no pointer without the chip", cart_getRomPtr(cart, 0x40, 0x1234) == NULL, 1);
  if (!img) { check("memory", 0, 1); return; }
  for (size_t i = 0; i < big; ++i) img[i] = (uint8_t)(i * 7 + (i >> 8) * 13 + (i >> 16) * 31);
  header(img, 0x3a, 0xf9);
  check("load 7 MiB", snes_loadRom(&snes, img, (int)big), 1);
  check("7 MiB type", cart->type, CART_SPC7110);
  check("7 MiB not padded", cart->romSize, (uint32_t)big);
  cart_reset(cart);
  check("$40:0000", rd(0x400000), img[0x600000]);
  check("$4F:FFFF", rd(0x4fffff), img[0x6fffff]);
  check("$C0 is still the program", rd(0xc11234), img[0x11234]);
  check("expansion pointer", cart_getRomPtr(cart, 0x45, 0x6789) == cart->rom + 0x656789, 1);
  check("$51 is not the chip", rd(0x511234), open_bus);
  wr(0x004834, 7); /* 8 MiB data ROM window over a 5 MiB chip */
  wr(0x004832, 4);
  check("fifth data megabyte", rd(0xe01234), img[0x501234]);
  wr(0x004832, 5);
  check("data ROM repeats before the chip", rd(0xe01234), img[0x501234]);
  free(img);
  snes_loadRom(&snes, image + 512, IMAGE);
  cart_reset(cart);
}

static void test_data_port(void) {
  const uint8_t *data = image + 512 + DATA;
  cart_reset(cart);
  wr(0x004834, 2);
  wr(0x004811, 0x00); wr(0x004812, 0x10); wr(0x004813, 0x02);
  check("port", rd(0x004810), data[0x021000]);
  check("port +1", rd(0x004810), data[0x021001]);
  check("offset advanced", rd(0x004811), 2);
  wr(0x004816, 0xfe); wr(0x004817, 0xff); wr(0x004818, 0x05); /* signed stride */
  rd(0x004810);
  check("stride -2", rd(0x004811), 0);
  wr(0x004818, 0x02); wr(0x004814, 0x34); wr(0x004815, 0x12); /* adjusted read */
  check("adjusted", rd(0x004810), data[0x022234]);
  wr(0x004811, 0x00); wr(0x004812, 0x10); wr(0x004818, 0x60); wr(0x004813, 0x02);
  check("$481A returns 0", rd(0x00481a), 0);
  check("$481A adds the adjustment", rd(0x004810), data[0x022234]);
}

static void test_alu(void) {
  cart_reset(cart);
  wr(0x004820, 0x34); wr(0x004821, 0x92); wr(0x004824, 0xff); wr(0x004825, 0xff);
  check("busy", rd(0x00482f), 0x81);
  master += 29;
  check("still busy", rd(0x00482f), 0x81);
  master += 1;
  check("done", rd(0x00482f), 0x01);
  check("unsigned product", rd32(0x004828), 0x9234u * 0xffffu);
  wr(0x00482e, 1); wr(0x004825, 0xff);
  /* Not waiting: compiled code charges clocks per block. */
  check("signed product", rd32(0x004828), 0u - (uint32_t)(int32_t)(int16_t)0x9234);
  wr(0x004820, 0); wr(0x004821, 0); wr(0x004822, 0); wr(0x004823, 0x80);
  wr(0x004826, 0xff); wr(0x004827, 0xff);
  check("INT_MIN / -1 wraps", rd32(0x004828), 0x80000000u);
  check("remainder", rd(0x00482c), 0);
  wr(0x00482e, 0); wr(0x004820, 0x39); wr(0x004821, 0x30);
  wr(0x004822, 0); wr(0x004823, 0); wr(0x004826, 100); wr(0x004827, 0);
  check("quotient", rd32(0x004828), 123);
  check("remainder", rd(0x00482c), 45);
  wr(0x004826, 0); wr(0x004827, 0);
  check("divide by zero", rd32(0x004828), 0);
  check("divide by zero remainder", rd(0x00482c), 0x39);
}

static void dcu_start(unsigned mode, int seek) {
  wr(0x004834, 2);
  wr(0x004801, 0); wr(0x004802, 2); wr(0x004803, 0);
  wr(0x00480b, seek ? 3 : 0); wr(0x004807, 2); wr(0x004805, seek ? 37 : 0);
  wr(0x004804, (uint8_t)mode);
  wr(0x004806, 0);
}

static uint32_t dcu_digest(unsigned n) {
  uint32_t h = 2166136261u;
  for (unsigned i = 0; i < n; ++i) { h ^= rd(i & 1 ? 0x501234 : 0x004800); h *= 16777619u; }
  return h;
}

static void test_dcu(void) {
  static const uint32_t want[3][2] = {{0x44126704, 0x7fb40add},
                                      {0xdea9cef3, 0xdc51f6fe},
                                      {0xa48177fb, 0x978db31a}};
  cart_reset(cart);
  for (unsigned mode = 0; mode < 3; ++mode)
    for (int seek = 0; seek < 2; ++seek) {
      dcu_start(mode, seek);
      check("not ready", rd(0x00480c), 0);
      master += 20;
      check("ready", rd(0x00480c), 0x80);
      wr(0x004809, 0); wr(0x00480a, 0x20);
      check("decompressed", dcu_digest(8192), want[mode][seek]);
      check("counter", rd(0x004809) | (unsigned)rd(0x00480a) << 8, 0);
    }
  dcu_start(1, 0); /* read at once: the transfer completes on demand */
  check("on demand", dcu_digest(8192), want[1][0]);
}

/* ---- clock ---- */

static uint8_t rtc_get(void) {
  for (int i = 0; i < 100 && !(rd(0x004842) & 0x80); ++i) master += 24;
  return rd(0x004841);
}
static void rtc_put(uint8_t v) {
  for (int i = 0; i < 100 && !(rd(0x004842) & 0x80); ++i) master += 24;
  wr(0x004841, v);
}
static void rtc_begin(uint8_t mode, uint8_t reg) {
  wr(0x004840, 0); wr(0x004840, 1); rtc_put(mode); rtc_put(reg);
}
/* 1999-12-31 23:59:58, Friday, 24-hour, calendar on. */
static void rtc_set(void) {
  static const uint8_t v[16] = {8, 5, 9, 5, 3, 2, 1, 3, 2, 1, 9, 9, 5, 2, 0, 4};
  rtc_begin(3, 15); rtc_put(4); /* 24-hour mode before the hour */
  rtc_begin(3, 0);
  for (int i = 0; i < 16; ++i) rtc_put(v[i]);
}
static void rtc_expect(const char *what, const char *digits) {
  char got[14] = {0};
  static const uint8_t mask[13] = {15, 7, 15, 7, 15, 3, 15, 3, 15, 1, 15, 15, 7};
  rtc_begin(12, 0);
  for (int i = 0; i < 13; ++i) got[i] = (char)('0' + (rtc_get() & mask[i]));
  if (strcmp(got, digits)) {
    fprintf(stderr, "FAIL %s: got %s want %s\n", what, got, digits);
    failures++;
  }
}

/* A clock kept at real time by the host. */
static void test_follow(Rtc4513 *rtc) {
  Rtc4513Follow f = {0};
  const int64_t host = 1000000;
  rtc_set();                              /* 1999-12-31 23:59:58 */
  wr(0x004840, 0);
  int64_t set = rtc4513_calendar(rtc);    /* part of a second may have been counted */
  check("calendar as seconds", set == 946684798 || set == 946684799, 1);
  rtc4513_follow(rtc, &f, host);
  rtc4513_follow(rtc, &f, host + 1);
  check("a second is no lag", rtc4513_calendar(rtc) == set, 1);
  rtc4513_follow(rtc, &f, host + 7200);   /* paused for two hours */
  check("caught up", rtc4513_calendar(rtc) == set + 7200, 1);
  Rtc4513 state = *rtc;                   /* a save state */
  rtc4513_follow(rtc, &f, host + 90000);
  *rtc = state;
  rtc4513_follow(rtc, &f, host + 90000);
  check("an old state catches up", rtc4513_calendar(rtc) == set + 90000, 1);

  /* Forward 60 days: the next state and pause keep that distance. */
  check("skip", rtc4513_skip(rtc, 60 * 86400), 1);
  rtc4513_follow(rtc, &f, host + 90000);
  check("ahead is kept", rtc4513_calendar(rtc) == set + 90000 + 60 * 86400, 1);
  rtc4513_follow(rtc, &f, host + 90100);
  check("and goes on", rtc4513_calendar(rtc) == set + 90100 + 60 * 86400, 1);
  rtc4513_follow(rtc, &f, host);          /* the host's clock was put back */
  check("never backwards", rtc4513_calendar(rtc) == set + 90100 + 60 * 86400, 1);

  /* Fast forward gets ahead by seconds and waits. */
  for (int i = 0; i < 600; ++i) {
    master += 21477272u / 10u;
    rd(0x004840);
    rtc4513_follow(rtc, &f, host);
  }
  const int64_t ahead = rtc4513_calendar(rtc) - (set + 90100 + 60 * 86400);
  check("fast forward waits", ahead >= 1 && ahead <= 3, 1);

  /* The program sets the clock, back or forward: that is the new time. */
  rtc_set();
  wr(0x004840, 0);
  set = rtc4513_calendar(rtc);
  rtc4513_follow(rtc, &f, host + 5);
  check("the program's own setting", rtc4513_calendar(rtc) == set && set <= 946684799, 1);
  /* Not in the middle of a read, nor when stopped. */
  rtc_begin(12, 0);
  check("in use", rtc4513_skip(rtc, 60), 0);
  rtc4513_follow(rtc, &f, host + 500);
  check("waits for the read", rtc4513_calendar(rtc) == set, 1);
  wr(0x004840, 0);
  rtc4513_follow(rtc, &f, host + 500);
  check("then catches up", rtc4513_calendar(rtc) == set + 495, 1);
  rtc->stop = 1;
  rtc4513_follow(rtc, &f, host + 900);
  check("stopped stays", rtc4513_calendar(rtc) == set + 495, 1);
  rtc->stop = 0;
  /* Every day to 2087 against the calendar's own arithmetic. */
  int64_t day = rtc4513_calendar(rtc);
  int wrong = 0;
  for (int i = 0; i < 32000; ++i) {
    rtc4513_skip(rtc, 86400);
    day += 86400;
    wrong += rtc4513_calendar(rtc) != day || rtc->weekday != (day / 86400 + 4) % 7;
  }
  check("dates", wrong, 0);
}

static void test_rtc(void) {
  cart_reset(cart);
  check("time base", rd(0x004842), 0);
  wr(0x004840, 1);
  check("ready after select", rd(0x004842), 0x80);
  wr(0x004841, 3);
  check("busy after a write", rd(0x004842), 0);
  rtc_set();
  rtc_expect("set", "8595321321995");
  master += 21477272u * 3u;
  rtc_expect("new year", "1000001010006");

  /* Power off for a day and an hour. */
  Rtc4513 *rtc = spc7110_rtc(cart->spc7110);
  uint8_t blob[RTC4513_BLOB_SIZE];
  rtc4513_store(rtc, blob, 1000000);
  rtc4513_restore(rtc, blob, 1000000 + 90000);
  rtc_expect("elapsed while off", "1000102010000");
  rtc4513_restore(rtc, blob, 1000000 - 500); /* host clock went back */
  rtc_expect("no step back", "1000001010006");
  for (int bit = 0; bit < 3; ++bit) { /* pause, stop, hold: no time passes */
    uint8_t still[RTC4513_BLOB_SIZE];
    memcpy(still, blob, sizeof still);
    if (bit < 2) still[7] |= (uint8_t)(0x10 << bit);
    else still[6] |= 0x10;
    rtc4513_restore(rtc, still, 1000000 + 90000);
    check("stopped clock: day", rtc->daylo, 1);
    check("stopped clock: hour", rtc->hourlo, 0);
    check("stopped clock: second", rtc->secondlo, 1);
  }
  test_follow(rtc);

  memset(blob, 0xff, sizeof blob);
  rtc4513_restore(rtc, blob, 1000000); /* damaged file */
  rtc_begin(12, 8);
  check("damaged file is replaced", rtc_get(), 1);

  /* The clock survives a reset; the interface does not. */
  rtc_begin(3, 13); rtc_put(2); /* cancel the rounding the 0xff file requested */
  rtc_set();
  cart_reset(cart);
  check("deselected", rd(0x004840), 0);
  rtc_expect("kept over reset", "8595321321995");
}

/* ---- snapshots ---- */

typedef struct Stream { SaveLoadInfo base; uint8_t *data; size_t at; int save; } Stream;
static void stream_io(SaveLoadInfo *info, void *p, size_t n) {
  Stream *s = (Stream *)info;
  if (s->data && s->save) memcpy(s->data + s->at, p, n);
  if (s->data && !s->save) memcpy(p, s->data + s->at, n);
  s->at += n;
}

static void test_snapshot(void) {
  cart_reset(cart);
  rd(0x004842);
  wr(0x004830, 0x80); wr(0x006010, 0x5a); wr(0x004831, 1);
  dcu_start(2, 1);
  master += 20;
  for (int i = 0; i < 1003; ++i) rd(0x500000);
  wr(0x004820, 7); wr(0x004821, 0); wr(0x004824, 6); wr(0x004825, 0); /* pending */
  Stream s = {{stream_io, NULL}, NULL, 0, 1};
  cart_saveload(cart, &s.base);
  s.data = calloc(1, s.at);
  const size_t size = s.at;
  s.at = 0;
  cart_saveload(cart, &s.base);
  const uint64_t then = master;
  const uint32_t first = dcu_digest(3000);
  for (int fresh = 0; fresh < 2; ++fresh) {
    if (fresh) snes_loadRom(&snes, image + 512, IMAGE);
    else { wr(0x004831, 3); wr(0x006010, 0); dcu_start(0, 0); rd(0x500000); }
    master = then;
    s.at = 0; s.save = 0;
    cart_saveload(cart, &s.base);
    check("size", (uint32_t)s.at, (uint32_t)size);
    check("stream continues", dcu_digest(3000), first);
    check("page", rd(0x004831), 1);
    check("ram", rd(0x006010), 0x5a);
    check("pending product", rd(0x00482f), 0x81);
    master += 30;
    check("product", rd32(0x004828), 42);
  }
  /* A damaged state must neither hang nor read outside the tables. */
  memset(s.data + cart->ramSize, 0xff, size - cart->ramSize);
  s.at = 0;
  cart_saveload(cart, &s.base);
  dcu_digest(3000);
  memset(s.data + cart->ramSize, 0, size - cart->ramSize);
  s.at = 0;
  cart_saveload(cart, &s.base);
  wr(0x004834, 2);
  dcu_digest(3000);
  free(s.data);
}

int main(void) {
  snes.cpuMdr = &open_bus;
  snes.cart = cart = cart_init(&snes);
  cart_set_master_clock_source(cart, &master);
  test_loader();
  test_mapping();
  test_expansion();
  test_data_port();
  test_alu();
  test_dcu();
  test_rtc();
  test_snapshot();
  cart_free(cart);
  if (failures) return 1;
  puts("spc7110_test: PASS");
  return 0;
}
