/* Vinyl compressor with wow and flutter for the Elektron Analog Heat MKI, OS 1.22.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The controls are three extra pages after the LFO pages. While the compressor is
 * on it chooses the analog routing itself: PRE plays through the codec into the
 * Heat circuit (as ANALOG IN/OUT = OUT does), POST takes the Heat's output through
 * the codec (as IN does). While it is off the firmware behaves as stock.
 *
 * Every preset keeps its own settings, in 14 bytes behind the preset's record.
 *
 * Levels are octaves with 16 fraction bits (6.02 dB = 65536). */
#include <stdint.h>
#include "tables.h"
#define MEM(a) (*(volatile uint32_t *)(a))
#define TIMER  MEM(0xFC07000C)           /* DTIM0, counts the system clock */
#define OUT    ((int32_t *)0x414DA9C0)   /* 0,1 main out; 2,3 into the Heat */
#define CHANNEL MEM(0x404C8B8C)          /* MIDI channel, 0 to 15 */
#define DB(x)  ((int32_t)((x) * 10885.5))
enum { FRAMES = 32, STEP = 8, ROUTE_IN = 2, ROUTE_OUT = 3, FIRST_CC = 102 };
enum { SQUASH, SWELL, TONE_, MIX, ATTACK, LEVEL, POWER, PLACE, WOW, FLUTTER, KNOBS };

/* The code is spread over the rooms that vinyl.ld lists. */
#define UI1 __attribute__((section(".ui1")))
#define UI2 __attribute__((section(".ui2")))
#define UI3 __attribute__((section(".ui3")))
#define UI5 __attribute__((section(".ui5")))
#define UI6 __attribute__((section(".ui6")))
#define UI4 __attribute__((section(".ui4")))
static void changed(void);
#define SWITCH(k) ((k) >> 1 == POWER >> 1)           /* on/off and pre/post */

struct settings {
    int32_t drive, push, slope, slow, afast, aslow, rslow, wet, dry;
    int32_t hp, peak[5], low[5];
    int32_t wow, flutter;                            /* swing in samples, 16 fraction bits */
};
struct channel { int32_t h1, h2, p[4], l[4]; };      /* a filter keeps two inputs, two outputs */

static struct settings now;
static struct channel chan[2];
static int32_t fast, slow, gain, wet, dry;
static int32_t route, ready;
__attribute__((used)) volatile int32_t mode;         /* 0 off, or the routing to use */
static uint8_t knob[KNOBS] = { 83, 70, 70, 127, 34, 64, 0, 0, 0, 0 };   /* Dusty drums, off, PRE */
static uint8_t part[KNOBS];                          /* 1/256ths, for smooth turning */
#ifdef METER
static struct { uint32_t start, first, sum, max, n; } v = { 0, 0, 0, 0, 1025 };
#endif

/* a * b, both fractions with 31 bits. The interrupt has set the multiplier up. */
static inline int32_t mul(int32_t a, int32_t b)
{
    int32_t r;
    asm("mac.l %1,%2,%%acc0\n\tmovclr.l %%acc0,%0" : "=r"(r) : "r"(a), "r"(b));
    return r;
}
static inline int32_t mul2(int32_t a, int32_t b, int32_t c, int32_t d)
{
    int32_t r;
    asm("mac.l %1,%2,%%acc0\n\tmac.l %3,%4,%%acc0\n\tmovclr.l %%acc0,%0"
        : "=r"(r) : "r"(a), "r"(b), "r"(c), "r"(d));
    return r;
}
/* A longer sum, in the second accumulator so that mul() cannot come between. */
static inline void plus(int32_t a, int32_t b)
{
    asm volatile("mac.l %0,%1,%%acc1" : : "r"(a), "r"(b));
}
static inline void minus(int32_t a, int32_t b)
{
    asm volatile("msac.l %0,%1,%%acc1" : : "r"(a), "r"(b));
}
static inline int32_t total(void)
{
    int32_t r;
    asm volatile("movclr.l %%acc1,%0" : "=r"(r));
    return r;
}
static inline int32_t shift(int32_t x, int n)        /* left, saturating */
{
    int32_t top = INT32_MAX >> n;
    return x > top ? INT32_MAX : x < -top ? -INT32_MAX : x << n;
}

static int32_t log2of(uint32_t x)                    /* of x / 2^31 */
{
    if (x < 256)
        return -23 * 65536;
    int z = __builtin_clz(x);
    x <<= z;
    int i = (x >> 25) & 63;
    return -z * 65536 + LOG2[i]
        + (((LOG2[i + 1] - LOG2[i]) * (int32_t)((x >> 9) & 0xFFFF)) >> 16);
}
static int32_t exp2of(int32_t x, int bits)           /* with that many fraction bits */
{
    int i = (x >> 10) & 63, s = 30 - bits - (x >> 16);
    int32_t m = EXP2[i] + (((EXP2[i + 1] - EXP2[i]) >> 10) * (x & 1023));
    return s < 0 ? shift(m, -s) : s > 30 ? 0 : m >> s;
}

/* Everything slow: runs when a knob moves. Plain integer maths only. */
static __attribute__((noinline)) void work_out(void)
{
    mode = !knob[POWER] ? 0 : knob[PLACE] ? ROUTE_IN : ROUTE_OUT;
    struct settings s;
    int32_t q = knob[SQUASH], w = knob[SWELL], t = knob[TONE_] * 8, m = knob[MIX];
    int32_t level = (knob[LEVEL] - 64) * (DB(12) / 64), k;
    s.drive = DB(30) * q / 127;
    s.push = DB(16) + DB(18) * q / 127;
    s.slope = 65536 - 65536 * 127 / (381 + 12 * q);
    s.slow = 39322 + 19660 * w / 127;
    k = exp2of(DB(-21.5836) - DB(29.5424) * knob[ATTACK] / 127, 31);
    s.afast = k - (k >> 16) * (k >> 16);
    s.aslow = k / 3 * 2;
    s.rslow = exp2of(DB(-63.5218) - DB(16.1236) * w / 127, 31);
    k = exp2of(DB(-4) - DB(14.3) * q / 127 + DB(2.8) * q / 127 * q / 127 + level, 29);
    s.wet = k / 127 * m;
    s.dry = exp2of(level, 27) / 127 * (127 - m);
    const int32_t *a = TONE[t / 127], *b = TONE[t / 127 + (t < 1016)];
    int32_t *d = &s.hp;
    for (int i = 0; i < 11; i++)
        d[i] = a[i] + (b[i] - a[i]) / 127 * (t % 127);
    s.wow = knob[WOW] * knob[WOW] * 1398;            /* up to 344 samples: 2.5% of pitch */
    s.flutter = knob[FLUTTER] * knob[FLUTTER] * 57;  /* up to 14 */
    uint16_t sr;
    asm volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr));
    for (unsigned i = 0; i < sizeof s / 4; i++)
        ((volatile int32_t *)&now)[i] = ((int32_t *)&s)[i];
    asm volatile("move.w %0,%%sr" : : "d"(sr));
}

static inline int32_t biquad(const int32_t *c, int32_t x, int32_t *z)
{
    int32_t x1 = z[0], y1 = z[2], y;
    plus(c[0], x);
    plus(c[1], x1);
    plus(c[2], z[1]);
    minus(c[3], y1);
    minus(c[4], z[3]);
    z[0] = x;
    z[1] = x1;
    y = total() << 1;
    z[3] = y1;
    z[2] = y;
    return y;
}

static inline int32_t clip(int32_t x)                /* 20 fraction bits in, 29 out */
{
    int32_t a = x < 0 ? -x : x, y;
    if (a >= 3 << 20) {
        y = 1 << 29;
    } else {
        int i = a >> 15;
        y = CLIP[i] + ((((CLIP[i + 1] - CLIP[i]) >> 10) * (a & 32767)) >> 5);
    }
    return x < 0 ? -y : y;
}

/* One block of 32 frames. The input gets `up` more bits; the result is added. */
static __attribute__((noinline, optimize("O2"))) void run(const int32_t *l, const int32_t *r, int every,
                                          int up, int32_t *out)
{
    const int32_t *in[2] = { l, r };
    int32_t x[2][STEP];
    for (int f = 0; f < FRAMES; f += STEP) {
        int32_t top = 0;
        for (int c = 0; c < 2; c++) {
            const int32_t *p = in[c];
            for (int i = 0; i < STEP; i++, p += every) {
                int32_t a = shift(*p, up);
                x[c][i] = a;
                if (a < 0) a = -a;
                if (a > top) top = a;
            }
            in[c] = p;
        }
        int32_t over = log2of(top) + now.drive + DB(26), want = 0;
        if (over >= DB(4)) {
            want = ((uint32_t)(over >> 4) * (uint32_t)now.slope) >> 12;
        } else if (over > -DB(4)) {
            uint32_t d = (over + DB(4)) >> 2;
            want = (d * d / (DB(16) / 16) * (uint32_t)now.slope) >> 16;
        }
        want <<= 6;                                  /* finer steps for slow release */
        fast += mul(want > fast ? now.afast : 4469338, want - fast);
        slow += mul(want > slow ? now.aslow : now.rslow, want - slow);
        int32_t red = (fast >> 6) + (((slow - fast) >> 10) * (now.slow >> 4) >> 8);
        int32_t g = exp2of(now.drive + now.push - red, 20);
        int32_t d = (g - gain) >> 3, from = gain;
        gain = g;
        wet += (now.wet - wet) >> 3;
        dry += (now.dry - dry) >> 3;
        for (int c = 0; c < 2; c++) {
            struct channel *z = &chan[c];
            int32_t *o = out + f * 4 + c, k = from;
            for (int i = 0; i < STEP; i++, o += 4) {
                int32_t a = x[c][i], y;
                k += d;
                y = mul(a, k);                       /* 20 fraction bits */
                if (y > 1 << 28) y = 1 << 28;
                if (y < -(1 << 28)) y = -(1 << 28);
                z->h1 += mul(now.hp, y - z->h1);
                y -= z->h1;
                z->h2 += mul(now.hp, y - z->h2);
                y -= z->h2;
                y = biquad(now.peak, y, z->p);
                y = biquad(now.low, clip(y), z->l);
                y = shift(mul2(a, dry, y, wet), 4);
                int32_t s;
                if (__builtin_add_overflow(*o, y, &s))
                    s = y < 0 ? INT32_MIN : INT32_MAX;
                *o = s;
            }
        }
    }
}

/* ---- wow and flutter ----
 * A short delay in front of the compressor whose length swings: WOW at the speed of
 * a 33 1/3 record with some slow drift, FLUTTER around 6 and 10 Hz. Both the
 * compressed and the dry part of MIX come after it, so they stay in step. */
enum { RING = 1024, SHORTEST = 2 << 16 };
/* RING frames, the first three once more so that four in a row never wrap, then a
 * block of output. In the chip's own fast memory, in the 24 KB from 0x80002090 that
 * only the boot loader uses; the OS clears them when it starts. */
#define RINGS ((int32_t *)0x80004000)
#define BLOCK (RINGS + 2 * (RING + 4))
static struct { uint32_t at, turn[4]; int32_t wow, flutter, late, on; } tape;

static inline int32_t swing(int32_t x)               /* about sin(pi x) / 2 */
{
    return mul(x, INT32_MAX - (x < 0 ? ~x : x)) << 1;
}

static UI4 __attribute__((noinline, optimize("O2"))) void play(const int32_t *l, const int32_t *r, int every,
                                               int up, int32_t *out)
{
    static const uint32_t SPEED[4] = { 1590829, 887624, 18038862, 27774121 };   /* 0.56 0.31 6.3 9.7 Hz */
    int32_t *w = RINGS + 2 * (tape.at % RING), *y = BLOCK, busy = now.wow | now.flutter | tape.wow | tape.flutter;
    const int32_t *a = l, *b = r;
    int f = FRAMES;
    if (!busy && !tape.on) {                         /* both at 0: only keep the last few */
        f = 4;
        a += (FRAMES - 4) * every;
        b += (FRAMES - 4) * every;
        w += 2 * (FRAMES - 4);
    }
    for (; f; f--, a += every, b += every) {
        *w++ = shift(*a, up) >> 3;
        *w++ = shift(*b, up) >> 3;
    }
    if (!busy && !tape.on) {
        tape.at += FRAMES;
        run(l, r, every, up, out);
        return;
    }
    if (tape.at % RING == 0)
        for (int i = 0; i < 6; i++)
            RINGS[2 * RING + i] = RINGS[i];
    int32_t s[4];
    for (int i = 0; i < 4; i++)
        s[i] = swing(tape.turn[i] += SPEED[i]);
    tape.wow += (now.wow - tape.wow) >> 9;           /* a third of a second */
    tape.flutter += (now.flutter - tape.flutter) >> 9;
    int32_t late = tape.late, step = (SHORTEST + tape.wow + tape.flutter
        + (mul2(tape.wow, s[0] - (s[0] >> 2) + (s[1] >> 2), tape.flutter, (s[2] >> 1) + (s[3] >> 1)) << 1)
        - late) >> 5;
    uint32_t place = (tape.at << 16) - late;
    for (f = FRAMES; f; f--) {                       /* a cubic through four samples */
        place += -step;
        const int32_t *p = RINGS + 2 * (((place >> 16) - 1) % RING);
        int32_t t = (place & 0xFFFF) << 14, t2 = mul(t, t) << 1, t3 = mul(t, t2) << 1;   /* 30 bits */
        int32_t c3 = (t3 - t2) >> 1, c0 = t2 - ((t + t3) >> 1), c2 = ((t + t2) >> 1) - 3 * c3,
                c1 = (1 << 30) - c0 - c2 - c3;
        plus(c0, p[0]);
        plus(c1, p[2]);
        plus(c2, p[4]);
        plus(c3, p[6]);
        *y++ = shift(total(), 4);
        plus(c0, p[1]);
        plus(c1, p[3]);
        plus(c2, p[5]);
        plus(c3, p[7]);
        *y++ = shift(total(), 4);
        place += 1 << 16;
    }
    if (!busy || !tape.on) {                         /* starting or stopping: slide over */
        int32_t k = busy ? 0 : 32 << 20, d = busy ? 1 << 20 : -(1 << 20);
        y = BLOCK;
        for (f = FRAMES; f; f--, l += every, r += every, y += 2) {
            k += d;
            y[0] += mul((y[0] >> 1) - (shift(*l, up) >> 1), k - (32 << 20)) << 7;
            y[1] += mul((y[1] >> 1) - (shift(*r, up) >> 1), k - (32 << 20)) << 7;
        }
    }
    tape.on = busy;
    tape.at += FRAMES;
    tape.late = late + 32 * step;
    run(BLOCK, BLOCK + 1, 2, 0, out);
}

static inline int here(int position) { return mode == position; }

static UI4 void fresh(int position)
{
    if (route != position) {
        route = position;
        fast = slow = now.slope << 8;
        gain = wet = dry = 0;
        tape.wow = tape.flutter = tape.on = 0;
        tape.late = SHORTEST;
        for (int32_t *p = &chan[0].h1; p != &chan[2].h1; p++) *p = 0;
    }
}

/* ---- the places in the interrupt that call this ---- */
uint32_t begin(void)
{
#ifdef METER
    v.start = TIMER;
#endif
    if (!ready) {
        work_out();
        ready = 1;
    }
    return ((uint32_t (*)(void))0x40046AA8)();
}
UI4 void before(const int32_t *rx)                       /* four words a frame, 24 bits */
{
    if (here(ROUTE_OUT)) {
        fresh(ROUTE_OUT);
        play(rx + 2, rx, 4, 8, OUT + 2);
    } else if (!here(ROUTE_IN)) {
        route = 0;
    }
    ((void (*)(const int32_t *))0x4007118A)(rx);
}
UI4 void after(const int32_t *fx)                        /* two words a frame, at 1/32 */
{
    if (here(ROUTE_IN)) {
        fresh(ROUTE_IN);
        play(fx + 1, fx, 2, 5, OUT);
    }
    ((void (*)(const int32_t *))0x400711C6)(fx);
}

/* Control changes from DIN and USB, before the OS sees them. */
UI1 void control(const uint8_t *m, int32_t len, int32_t flag)
{
    uint32_t n = m[1] - FIRST_CC;
    if (n < KNOBS && (m[0] & 15u) == CHANNEL) {
        knob[n] = (m[2] & 127) >> (SWITCH(n) ? 6 : 0);
        part[n] = 0;
        changed();
    }
    ((void (*)(const uint8_t *, int32_t, int32_t))0x4004897E)(m, len, flag);
}

#ifdef METER
/* ---- audio load, average/peak: takes the place of the USB TO MAIN label ---- */
#define SETTINGS MEM(0x404D9B1C)
#define ITEM     3116
#define PARAM    0x403B926C
static int heap(uint32_t a) { return a >= 0x40400000 && a < 0x44000000 && !(a & 3); }

__attribute__((used)) void meter(void)
{
    uint32_t took = TIMER - v.start;
    if (v.n >= 1024) {
        uint32_t pct = (v.start - v.first) / 100 | 1, item = SETTINGS;
        uint32_t num[2] = { v.sum / pct, v.max * 1024 / pct };
        if (v.n == 1024 && heap(item) && MEM(item + ITEM + 12) == PARAM)
            for (int w = 0; w < 8; w += 4) {
                char *s = (char *)MEM(item + ITEM + w);
                if (!heap((uint32_t)s) || *(uint32_t *)(s - 12) != 11)
                    continue;
                *(uint32_t *)s = 0x4C4F4144;         /* LOAD */
                s[4] = ' '; s[7] = '/'; s[10] = '%';
                for (int i = 0; i < 2; i++) {
                    uint32_t x = num[i] > 99 ? 99 : num[i];
                    s[5 + 3 * i] = '0' + x / 10;
                    s[6 + 3 * i] = '0' + x % 10;
                }
            }
        v.first = v.start;
        v.sum = v.max = v.n = 0;
    }
    v.sum += took;
    if (took > v.max) v.max = took;
    v.n++;
}
#endif
/* Where the interrupt reads ANALOG IN/OUT: the compressor's choice goes first. */
asm(".text\n .globl pick\npick:\n move.l mode,%d0\n jne 1f\n move.l 24(%a3),%d0\n jne 1f\n"
    " jmp 0x400701D0\n1: jmp 0x400701DE\n");
#ifdef METER
asm(".text\n .globl tail\ntail:\n move.w %sr,%d0\n move.w #0x2700,%sr\n"
    " move.l %d0,-(%sp)\n jsr meter\n move.l (%sp)+,%d0\n rts\n");
#endif

/* ---- three pages after LFO PAGE 2/2 ----
 * They are the OS's own parameter pages with an empty parameter list and a copy of
 * the class's function table in which drawing, turning and pushing are replaced. */
#define SPARE __attribute__((section(".spare")))
/* The OS returns pointers in d0, so take every result as a number. */
#define CALL(type, address) ((type (*)())(address))
enum { TABLE = 0x400BF34C, WORDS = 34, PAGE_BYTES = 0x19C };
struct event { uint32_t type, a, b, which, flags; uint8_t pushed; };
enum { PAGES = 3, NONE = 255 };
static uint32_t table[WORDS] SPARE, page[PAGES] SPARE;
static uint8_t SLOT[4 * PAGES] SPARE = { POWER, SQUASH, SWELL, MIX, TONE_, ATTACK, LEVEL, PLACE,
                                     WOW, FLUTTER, NONE, NONE };
static char NAME[KNOBS][8] SPARE = { "SQUASH", "SWELL", "TONE", "MIX", "ATTACK", "LEVEL", "VINYL", "PLACE",
                                   "WOW", "FLUTTER" };
static char STATE[4][5] SPARE = { "OFF", "ON", "PRE", "POST" };

/* `self` may point a few bytes into the object, so look for the page it is in. */
static __attribute__((noinline)) int which(uint32_t self)
{
    int n = PAGES - 1;
    while (n && self - page[n] >= PAGE_BYTES)
        n--;
    return n;
}
static UI5 __attribute__((noinline)) const char *state(int k) { return STATE[(k - POWER) * 2 + knob[k]]; }

static UI3 __attribute__((noinline)) void say(int k)  /* NAME=VALUE in the title bar */
{
    char line[24];
    uint32_t text;
    int x = knob[k];
    if (SWITCH(k))
        CALL(void, 0x40000D6A)(line, "%s=%s", NAME[k], state(k));
    else
        CALL(void, 0x40000D6A)(line, "VINYL %s=%d", NAME[k], k == LEVEL ? x - 64 : x);
    CALL(void, 0x400AF686)(&text, line, line);
    CALL(void, 0x4003712E)(CALL(uint32_t, 0x4009DE90)(), &text);
    CALL(void, 0x400ADBD6)(&text);
}

static UI6 __attribute__((noinline)) void text(uint32_t canvas, uint32_t font, int x, int y, const char *s)
{
    CALL(void, 0x4003FFB0)(canvas, MEM(font), x, y, 1, 0, s, s);      /* centred */
}
static UI1 void draw(uint32_t self, uint32_t canvas)
{
    const uint8_t *s = SLOT + 4 * which(self);
    for (int i = 0, x = 14; i < 4 && s[i] != NONE; i++, x += 31) {
        int k = s[i], v = knob[k] << 8 | part[k], two = k == LEVEL || k == TONE_;
        text(canvas, 0x403BF248, x, 0, NAME[k]);
        if (SWITCH(k))
            text(canvas, 0x403BF238, x, 11, state(k));
        else if (two)
            CALL(void, 0x4006A79E)(0x404C975C, 0x403B6E54, v, canvas, x, 15, 0);
        else
            CALL(void, 0x4006A710)(0x404C957C, 0x403B6B0C, v, canvas, x, 15, 0);
    }
}

static UI2 int turned(uint32_t self, const struct event *e)
{
    uint32_t i = e->which - 3;
    if (i > 3)
        return 0;
    int n = which(self), k = SLOT[4 * n + i], v;
    if (k == NONE)
        return 1;
    v = knob[k] << 8 | part[k];
    int32_t d = (int16_t)CALL(int32_t, 0x4003DF1A)(page[n] + 132, i,
                                                 (int32_t)e->flags * (e->pushed ? 0x800 : 0x100), 0x7F01, 0);
    if (d) {
        v = SWITCH(k) ? (d > 0) << 8 : v + d;
        if (v < 0) v = 0;
        if (v > 0x7F00) v = 0x7F00;
        knob[k] = v >> 8;
        part[k] = v;
        changed();
    }
    say(k);
    return 1;
}

static UI2 int pushed(uint32_t self, const struct event *e)
{
    uint32_t i = e->which - 12;
    if (i > 3)
        return CALL(int, 0x400387C0)(self, e);
    if (e->flags == 1) {
        int k = SLOT[4 * which(self) + i];
        if (k == NONE)
            return 1;
        if (SWITCH(k)) {
            knob[k] ^= 1;
            changed();
        }
        say(k);
    }
    return 1;
}

/* Called where the OS adds LFO PAGE 2/2 to its list. */
UI5 void add(uint32_t list, uint32_t *entry)
{
    uint32_t extra = ((uint32_t *)entry[0])[102];
    CALL(void, 0x400A82BA)(list, entry);
    for (int i = 0; i < WORDS; i++)
        table[i] = ((const uint32_t *)TABLE)[i];
    table[2 + 2] = (uint32_t)pushed;
    table[2 + 4] = (uint32_t)draw;
    table[2 + 18] = (uint32_t)turned;
    table[31 + 2] = (uint32_t)turned;                /* the same through its second base */
    static char title[] SPARE = "VINYL PAGE 1/3";
    for (int i = 0; i < PAGES; i++) {
        uint32_t none[3] = { 0, 0, 0 }, text, p[2];
        title[11] = '1' + i;
        CALL(void, 0x400AF686)(&text, title, none);
        uint32_t *o = (uint32_t *)CALL(uint32_t, 0x4004818C)(PAGE_BYTES);
        CALL(void, 0x4005B496)(o, none, &text, 1, extra);
        CALL(void, 0x400ADBD6)(&text);
        o[0] = (uint32_t)&table[2];
        o[1] = (uint32_t)&table[31];
        page[i] = p[0] = (uint32_t)o;
        CALL(void, 0x400A8362)(&p[1], o);
        CALL(void, 0x400A82BA)(list, p);
    }
}

/* ---- saved with the preset ----
 * A preset's record is 142 bytes in a 256-byte slot. The settings go behind it,
 * tied to the record's checksum: when stock firmware or a SysEx dump replaces the
 * record they no longer match, and the preset loads with the compressor off. */
enum { RECORD = 0x8E, BEHIND = 0x90, TAG = 0x564E4C31 };
static const uint8_t PLAIN[KNOBS] __attribute__((section(".ui4c"))) = { 83, 70, 70, 127, 34, 64, 0, 0, 0, 0 };

static UI6 __attribute__((noinline)) void changed(void)   /* an edit: the preset is no longer as saved */
{
    work_out();
    *(uint8_t *)(CALL(uint32_t, 0x4009D970)() + 48 + 816) = 1;
}

static UI4 __attribute__((noinline)) void take(const uint8_t *from)
{
    for (int i = 0; i < WOW; i++)
        if (from[i] > (i >= POWER ? 1 : 127))
            from = PLAIN;
    for (int i = 0; i < KNOBS; i++) {                /* saved before there was WOW: those are 255 */
        knob[i] = from[i] > 127 ? 0 : from[i];
        part[i] = 0;
    }
    work_out();
}

/* Where the OS reads a preset's record. */
UI4 void fetch(uint32_t storage, uint32_t area, const uint32_t *record, uint32_t size, uint32_t at)
{
    uint32_t more[4];
    CALL(void, 0x40069CFE)(storage, area, record, size, at);
    more[0] = 0;
    CALL(void, 0x40069CFE)(storage, area, more, sizeof more, at + BEHIND);
    take(more[0] == (TAG ^ record[3]) ? (const uint8_t *)&more[1] : PLAIN);
}

/* Where it writes one. */
UI6 void store(uint32_t storage, uint32_t area, const uint32_t *record, uint32_t size, uint32_t at, int only)
{
    uint32_t all[BEHIND / 4 + 4];
    all[BEHIND / 4 + 3] = 0xFFFFFFFF;
    for (int i = 0; i < BEHIND / 4; i++)
        all[i] = record[i];
    all[BEHIND / 4 - 1] |= 0xFFFF;                  /* the record ends halfway this word */
    all[BEHIND / 4] = TAG ^ record[3];
    for (int i = 0; i < KNOBS; i++)
        ((uint8_t *)&all[BEHIND / 4 + 1])[i] = knob[i];
    CALL(void, 0x4006995C)(storage, area, all, sizeof all, at, only);
}

/* Where the preset browser makes an INIT PRESET. */
UI1 void plain(uint32_t preset)
{
    CALL(void, 0x4005757C)(preset);
    take(PLAIN);
}
