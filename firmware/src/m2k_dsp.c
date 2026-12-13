/* SPDX-License-Identifier: GPL-3.0-only */
/* MONO2K's tracks: a machine, then the Monomachine's chain: HP and LP filters (base / width), amp envelope with
 * distortion, a parametric EQ band, sample rate reduction, the destroy stage (bits, fold, xor), pan, and sends to
 * the track's delay and the bus reverb. Machines are clean-room designs after what is published about the
 * Monomachine's machine families, not ports of its code. Control rate: every M2K_SUB samples. */

typedef struct { int32_t s1, s2, g, k, d; } svf_t;

static void svf_set(svf_t *f, int32_t q3, int32_t r12)
{
    q3 = CLAMP(q3, 0, 1016);
    int32_t g = T_CUT_G[q3], k = 2 * r12;
    int32_t den = 4096 + ((k * g) >> 12) + ((g * g) >> 12);
    f->g = g;
    f->k = k;
    f->d = (int32_t)((1u << 28) / (uint32_t)den);
}

/* one ZDF state-variable step; returns lp, writes hp and bp */
static inline int32_t svf_tick(svf_t *f, int32_t x, int32_t *hp_out, int32_t *bp_out)
{
    int32_t hp = (int32_t)(((int64_t)(x - (int32_t)(((int64_t)(f->k + f->g) * f->s1) >> 12) - f->s2) * f->d) >> 16);
    int32_t v1 = (int32_t)(((int64_t)f->g * hp) >> 12);
    int32_t bp = v1 + f->s1;
    f->s1 = CLAMP(v1 + bp, -(1 << 21), 1 << 21);
    int32_t v2 = (int32_t)(((int64_t)f->g * bp) >> 12);
    int32_t lp = v2 + f->s2;
    f->s2 = CLAMP(v2 + lp, -(1 << 21), 1 << 21);
    if (hp_out) *hp_out = hp;
    if (bp_out) *bp_out = bp;
    return lp;
}

/* the track filter's parts, after the Monomachine's (measured, README: Calibration): a ZDF two-pole and a ZDF one-pole
 * on Q24 coefficients and 64-bit products, their states held in range. Each update carries its remainder to the next
 * sample, so a low cutoff settles exactly instead of sticking a few hundred steps off zero */
#define ZS_MAX (1 << 28)
/* the remainders are under 2^30 (2^24): a word each, the FM-1's adds and stores 32-bit */
typedef struct { int32_t s1, s2, a1, a2, a3, k; uint32_t r1, r2; } zsvf_t;  /* a1 a2 a3 Q30, k Q24; r: remainders */
typedef struct { int32_t s, G; uint32_t r; } zop_t;                         /* G Q24 */
typedef struct { int32_t vm, vn, lv, ein, eout, mk; uint32_t nz; } vel_t;   /* VELNS: its modulator (TONE), its noise
                                                    * (TONE), the modulator's level, the in and out levels, the make-up */

/* g, k Q24 (g = tan(pi fc / fs), k = 1 / Q); the one division a block is 32-bit. 1 / den from it alone holds 14
 * bits, and a low cutoff's damping is g k ~1e-5 of den: at 131 Hz HPQ 127 rounded to no damping at all. One Newton
 * step (multiplies only) takes it to Q30. Every value a word: g under 2^26 and k under 2^29 (T_FG, T_EQG; the EQ's
 * deepest cut), den under 2^31, a1 at most 2^30, the step's error e under 2^20 */
static void zsvf_set(zsvf_t *f, uint32_t g, uint32_t k)
{
    int32_t den = (1 << 24) + (int32_t)mul_sh((int32_t)g, (int32_t)(g + k), 24);   /* Q24, 1 .. ~110 */
    int32_t a1 = (int32_t)((0x80000000u / (uint32_t)(den >> 10)) << 13);          /* Q30, ~14 bits */
    int32_t e = (1 << 30) + (int32_t)mul_sh(-den, a1, 24);                          /* Q30: 1 - den a1 */
    a1 += (int32_t)mul_sh(a1, e, 30);
    f->a1 = a1;
    f->a2 = (int32_t)mul_sh((int32_t)g, a1, 24);
    f->a3 = (int32_t)mul_sh((int32_t)g, f->a2, 24);
    f->k = (int32_t)k;
}

static inline void zsvf_tick(zsvf_t *f, int32_t v0, int32_t *lp, int32_t *bp, int32_t *hp)
{
    int32_t v3 = v0 - f->s2;
    int64_t p1 = dot(f->a1, f->s1, f->a2, v3) + f->r1;
    int64_t p2 = dot(f->a2, f->s1, f->a3, v3) + f->r2;
    int32_t v1 = (int32_t)(p1 >> 30), d2 = (int32_t)(p2 >> 30);
    f->r1 = (uint32_t)p1 & ((1u << 30) - 1);                   /* what the shift dropped: p - (p >> 30) * 2^30, the same */
    f->r2 = (uint32_t)p2 & ((1u << 30) - 1);                   /* bits for less work (two's complement) */
    int32_t v2 = f->s2 + d2;
    f->s1 = CLAMP(2 * v1 - f->s1, -ZS_MAX, ZS_MAX);
    f->s2 = CLAMP(2 * v2 - f->s2, -ZS_MAX, ZS_MAX);
    if (lp) *lp = v2;
    if (bp) *bp = v1;
    if (hp) *hp = v0 - (int32_t)mul_sh(f->k, v1, 24) - v2;
}

/* zsvf_tick's low-pass for the hot code in RAM (HOT_FN, m2k_core.c): its products the RAM's own, the same bits */
HOT_INL int32_t zsvf_lp_h(zsvf_t *f, int32_t v0)
{
    int32_t v3 = v0 - f->s2;
    int64_t p1 = dot_h(f->a1, f->s1, f->a2, v3) + f->r1;
    int64_t p2 = dot_h(f->a2, f->s1, f->a3, v3) + f->r2;
    int32_t v1 = (int32_t)(p1 >> 30), d2 = (int32_t)(p2 >> 30);
    f->r1 = (uint32_t)p1 & ((1u << 30) - 1);
    f->r2 = (uint32_t)p2 & ((1u << 30) - 1);
    int32_t v2 = f->s2 + d2;
    f->s1 = CLAMP(2 * v1 - f->s1, -ZS_MAX, ZS_MAX);
    f->s2 = CLAMP(2 * v2 - f->s2, -ZS_MAX, ZS_MAX);
    return v2;
}

static inline int32_t zop_lp(zop_t *f, int32_t x)
{
    int64_t p = mul_sh(x - f->s, f->G, 0) + f->r;
    int32_t v = (int32_t)(p >> 24);
    f->r = (uint32_t)p & ((1u << 24) - 1);
    int32_t y = v + f->s;
    f->s = CLAMP(y + v, -ZS_MAX, ZS_MAX);
    return y;
}

/* a plain one-pole, y += G (x - y), G Q24 = 1 - e^(-2 pi fc / fs): GND-NOIS's colour, as fitted (tools/ref/gnoi_fit.py) */
static inline int32_t op_lp(zop_t *f, int32_t x)
{
    int64_t p = mul_sh(x - f->s, f->G, 0) + f->r;
    int32_t v = (int32_t)(p >> 24);
    f->r = (uint32_t)p & ((1u << 24) - 1);
    f->s += v;
    return f->s;
}

/* a Q24 coefficient at a filter position (1/96 octave over MIDI note 0, Q8), between table entries (T_FG or T_FG1:
 * rising, steps under 2^21, so the step's share is a word) */
static uint32_t fg_at(const uint32_t *T, int32_t pos)
{
    if (pos <= 0) return T[0];
    int32_t i = pos >> 8;
    if (i >= F_TOP) return T[F_TOP];
    return T[i] + (((T[i + 1] - T[i]) * (uint32_t)(pos & 255)) >> 8);
}

#define DL_LEN 16384u                  /* bytes per track: 0.74 s at half rate, mu-law; two lines of half that for ping-pong */

typedef struct {
    uint8_t note, gate, vel, sounding, slide, let_go;   /* let_go: a key or a MIDI note-off, not the sequencer */
    uint8_t dip;                       /* blocks left of the last note's fall to silence before an attack (voice_trig) */
    uint8_t hush;                      /* the sequencer stopped: the note goes, whatever DEC holds */
    int32_t pitch, ptarget;            /* 1/64 semitones */
    uint8_t astage;                    /* the AHD's 1 attack 2 hold 3 decay (DEC 127: held) 4 the stop's fall */
    uint32_t aenv;                     /* Q30 */
    uint32_t aph;                      /* the attack's way through, Q30, straight in time: aenv its square */
    int32_t hold;                      /* control blocks left in hold */
    int32_t amp0, amp1;                /* Q15, this block's ramp */
    int32_t gate_left;                 /* control blocks until the sequencer's note-off; <0: none */
    /* the machine's state */
    uint32_t ph[8];
    int32_t ms[6];
    uint32_t lfsr, lfsr2;              /* its noise */
    uint8_t xf;                        /* a trig over a sounding note: blocks left of its crossfade, 0 none */
    int32_t loop;                      /* its delay's echoes, the last sample out (before LEVL): the machine's to hear */
    int32_t loopv, lpgv;               /* those and the LPG's opening as the voice reads them: taken before the block's
                                        * parts (the chain, writing them, may run beside the voice: 0.9.1) */
    int32_t subv;                      /* SPIGA's lowest sub, the block's last: TMOD moves the time by it */
    int32_t dself, dsqe;               /* TIME's SELF: its echoes low-passed; SQZ: their level followed */
    zsvf_t flt, flt2;                  /* the timbre's low-pass (FILT, ENV 3/4), left and right: after TIME (0.3) */
    uint32_t fenv;                     /* the filter's own AD (FILT 2/2), Q30 */
    uint8_t fstage;                    /* its 1 attack 2 decay, 0 at rest */
    uint8_t ldrv;                      /* (the filter's drive in the last block: its make-up glides) */
    int32_t lpg, lpl[2];               /* the low-pass gate (ENV 2/4): its opening (Q15) and its one-poles */
    uint16_t pfade;                    /* PANIC's fade (0.3, the owner's: 1.5 s to perform with), blocks left; 0 none */
    uint8_t pcut;                      /* and its end reached in the chain: the note cut by the first core (the voice may
                                        * be running on the other) */
    int32_t rsg;                       /* the reverb send's gain this block (Q15), taken after the chain */
    uint32_t cw, cph;                  /* CHOR (MONO2K's FX-CHORUS): its line's write place, its sweep */
    int32_t cm2, cm3;                  /* and its wet's low-passed mid and side */
    uint16_t ptail;                    /* blocks the chain after TIME keeps running with nothing in (its tails) */
    uint32_t agph, aginc;              /* AGIT: its phase at the block's start, its step a sample */
    uint32_t aga, agb;                 /* its rise's and fall's slopes (ANGL), Q16 of the phase's top 16 bits */
    uint16_t agr;                      /* where its rise ends (ANGL), of 65536 */
    uint8_t agrun;                     /* LOOP off: its one rise and fall under way (0: at rest, as from power-on) */
    int32_t xlast, xin;                /* MIX's XMOD: its machine's last sample; the other's, taken at the block's start */
    int32_t my[12][2];                 /* MODAL: its modes' last two outputs */
    int32_t mexc, mlp;                 /* and its exciter: samples left of a strike, its low-pass */
    uint32_t gph[8], ginc[8];          /* SWARM: each voice's grain window, its phase and step (0: idle) */
    int16_t gdet[8];                   /* and its grain's pitch off the note, 1/64 semitones */
    vel_t vl;                          /* VELNS before the filter: this timbre's own (0.7) */
    int32_t sg;                        /* SWARM: its level's gain at the last block (Q16), the windows' sum made even */
    /* delay: a sum line, and a difference line in PING */
    uint8_t *dl;
    uint32_t dw, dph;                  /* write index; the line's clock, Q16 of a line sample */
    int32_t dt_q8;                     /* smoothed delay time in half-rate samples, Q8 */
    int32_t dacc[2], dn, dprev[2], dcur[2], dhp[2], dlp[2];
    int32_t dhr[2], dlr[2];            /* its one-poles' remainders */
    uint32_t dquiet;                   /* the delay's line writes in a row that were silence (all of it: it is skipped) */
    uint32_t dfaint;                   /* and that were under DL_FAINT (a whole pass: no one hears it, it sleeps) */
    uint16_t dhid;                     /* blocks it ran hidden: the LPG shut, the voice silent, nothing sent (DL_HID) */
    uint8_t dmode;                     /* 0: one line, the echoes keep the source's side; 1: ping-pong */
    uint8_t dsleep, dsent;             /* the delay was quiet last block; the track sent to it this one */
    /* the LFO and the S+H */
    uint32_t lph, sph;                 /* their phases */
    int32_t lrnd, shv, sho;            /* the LFO's S&H wave's value; the S+H's drawn value, and its slewed output */
    /* params: the kit with this trig's locks, and the modulation in 1/256 steps */
    uint8_t eff[P_COUNT];
    int32_t mod[P_COUNT];              /* the LFO's and the S+H's, set a block at a time (modq: only what they touch) */
    int32_t peak;
    int32_t lvl;                       /* its blocks' peaks followed, falling ~93 ms: how loud it is heard (the CPU
                                        * guard's: a hat between its hits still counts) */
    uint8_t park;                      /* the CPU guard's fade (m2k_guard): blocks left of it and one, its note ended then */
    uint8_t held;                      /* and the guard keeps it resting: its trigs silent until there is room for it */
    uint8_t dcut;                      /* the guard's cut of its delay's echoes (a tail): blocks left of the fade and one */
    uint32_t park_lv;                  /* the amp when the fade began (Q30) */
    int32_t park_cost;                 /* what it cost sounding (trk_cost), to know when there is room */
    uint8_t mach;                      /* the machine its state is for */
    uint16_t ccost;                    /* its machine and chain's cost, the last block it sounded */
} trk_t;

static trk_t trk[M2K_TRACKS];
static uint8_t dl_mem[M2K_TRACKS][DL_LEN] POOL;
#define CHO_LEN 1024u                  /* CHOR's line: 23 ms (MONO2K's ENS_LEN, its FX-CHORUS's) */
static int16_t cho_mem[M2K_TRACKS][CHO_LEN] POOL;
static const uint8_t TRK_PAN[M2K_TRACKS] = TRK_PAN_INIT;   /* (m2k.h) */
/* the machine each track renders this block (the sequencer's, every block) */
static uint8_t rmach[M2K_TRACKS];
static uint8_t rxma[M2K_TRACKS];               /* and its XMOD knobs (G_XMA1: a send and a return each) */
static int16_t blk[M2K_TRACKS][M2K_SUB];      /* machine output of this block */

/* a parameter with its modulation, 0..127*256 */
static inline int32_t P8(const trk_t *t, int id)
{
    int32_t v = (int32_t)t->eff[id] * 256 + t->mod[id];
    return CLAMP(v, 0, 127 * 256);
}
static inline int32_t P7(const trk_t *t, int id) { return P8(t, id) >> 8; }
/* bipolar, -64..63 (Q8) */
static inline int32_t PB8(const trk_t *t, int id) { return P8(t, id) - 64 * 256; }
/* a choice of n */
static inline int32_t PN(const trk_t *t, int id, int n) { return (P7(t, id) * n) >> 7; }
/* a table between its entries at a parameter's Q8 (its LFO's share in it): an LFO glides through a law, never steps;
 * a whole value reads the entry itself, as the knob always has */
static uint32_t tq_u32_mid(const uint32_t *T, int32_t q8)       /* (out of line: a modulated value's, rare) */
{
    uint32_t a = T[q8 >> 8], b = T[(q8 >> 8) + 1], f = (uint32_t)q8 & 255u;
    return b >= a ? a + mulu_hi(b - a, f, 8) : a - mulu_hi(a - b, f, 8);
}
static inline uint32_t tq_u32(const uint32_t *T, int32_t q8) { return q8 & 255 ? tq_u32_mid(T, q8) : T[q8 >> 8]; }
static inline int32_t tq_u16(const uint16_t *T, int32_t q8)    /* (16-bit steps by a byte's share: a word) */
{
    int32_t a = T[q8 >> 8], f = q8 & 255;
    return f ? a + ((((int32_t)T[(q8 >> 8) + 1] - a) * f) >> 8) : a;
}
static inline int32_t tq_i16(const int16_t *T, int32_t q8)
{
    int32_t a = T[q8 >> 8], f = q8 & 255;
    return f ? a + ((((int32_t)T[(q8 >> 8) + 1] - a) * f) >> 8) : a;
}
/* a parameter times k, its share of a step too (P7 x k on a whole value; P8 x k under 2^31: k under 66000) */
static inline int32_t PK(const trk_t *t, int id, int32_t k) { return (P8(t, id) * k) >> 8; }

/* ------------------------------------------------------------------------------------------------ machines */
/* RAGANA, phase 4 of the cut: MONO2K's machines are gone (history: commit 2f15547's m2k_dsp.c). Until SPIGA and the
 * Mutable ports come, every track plays one placeholder, a sine at its note, whatever its machine byte says. The
 * helpers below stay: GLUE's log and exp, the envelopes' HOLD, what the coming machines will want */
#define HOLD_K (M2K_SR * 60u * 8u / M2K_SUB)   /* HOLD's control blocks a step at 1 BPM, Q8 (a step is 1 / 32 beat) */

/* PolyBLEP saw, -32768..32767; inv = 0xFFFFFFFF / inc */
static inline int32_t blep_saw(uint32_t ph, uint32_t inc, uint32_t inv)
{
    int32_t s = (int32_t)(ph >> 16) - 32768;
    if (ph < inc) {
        uint32_t t = (ph * inv) >> 16;
        int32_t p = 2 * (int32_t)t - (int32_t)((t * t) >> 16) - 65536;
        s -= p >> 1;
    } else if (~ph < inc) {
        uint32_t u = (~ph * inv) >> 16, w = 65536 - u;
        s -= (int32_t)((w * w) >> 16) >> 1;
    }
    return s;
}

static inline int32_t fold16(int32_t y)
{
    int32_t p = (y + 32768) & 0x1FFFF;
    if (p > 65535) p = 131071 - p;
    return p - 32768;
}

HOT_INL uint32_t noise_step(uint32_t *s) { uint32_t x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; *s = x; return x; }

/* log2 in Q8 of x (x >= 1), and 2^(y / 256) in Q16 (y may be negative) */
static int32_t ilog2_q8(uint32_t x)
{
    if (!x) return 0;
    int p = 31;
    while (!(x >> p)) p--;
    uint32_t m = p >= 8 ? (x >> (p - 8)) & 255 : (x << (8 - p)) & 255;
    return p * 256 + T_LOG2M[m];
}
static uint32_t iexp2_q16(int32_t y)
{
    int32_t i = y >> 8;
    uint32_t f = T_EXP2F[y & 255];
    if (i >= 15) return 0x7FFFFFFFu;
    if (i < -16) return 0;
    return i >= 0 ? f << i : f >> -i;
}

/* a note over one still heard: the last falls to silence in XF_N blocks before a slower attack (voice_trig's dip) */
#define XF_N 8
#define XF_MIN 32                      /* the amp, Q15: under -60 dB a step is not heard */
#define XF_HIT 328                     /* an ATK 0 hit's: the track heard under -40 dBFS before it (its last block's peak) */

static void mach_trig(trk_t *t, int m, int legato)
{
    t->xf = 0;
    if (!legato) t->ph[0] = t->ph[1] = t->ph[2] = t->ph[3] = 0;
    if (m == M_SWARM) for (int v = 0; v < 8; v++) t->ph[v] = noise_step(&t->lfsr2);   /* (its saws apart from the start: no
                                                        * swell of eight in step, 0.7) */
    if (m == M_MODAL) t->mexc = 96;                  /* a strike: 2 ms of noise into the modes */
}

/* another machine on a sounding track: from rest, as a trig starts it */
static void machine_reset(int ti, int m)
{
    trk_t *t = &trk[ti];
    m_set(t->ph, 0, sizeof t->ph);
    m_set(t->ms, 0, sizeof t->ms);
    mach_trig(t, m, 0);
    t->mach = (uint8_t)m;
}

static inline int32_t tri_of(uint32_t ph)
{
    int32_t x = (int32_t)(ph >> 16);
    return x < 32768 ? x * 2 - 32768 : (65535 - x) * 2 - 32768;
}

/* SPIGA (RAGANA's own, after Strega's way): a triangle core and its subharmonics (1/2, 1/3, 1/4: TONS brings them in
 * one after another, SUB how loud they are against the core), ACTV driving the tone into a fold (activated: brighter,
 * hotter into TIME), and the timbre's own echoes back on it: TINT moves the core's pitch by them (FM, a block late),
 * AINT its loudness (AM). TMOD: the octave-down sub (1/2, SUB or not) moves TIME's time (dl_par). TUNE +-24 semitones */
static void spiga_block(int ti, int32_t pitch)
{
    trk_t *t = &trk[ti];
    int16_t *o = blk[ti];
    const int32_t loop = CLAMP(t->loopv, -32767, 32767);
    pitch += (PB8(t, P_SYN) * 3) >> 5;                               /* +-24 semitones, 1/64ths */
    pitch += (loop * P7(t, P_SYN + 2)) >> 13;                        /* TINT: up to ~8 semitones each way */
    const uint32_t inc = inc_of(pitch);
    const uint32_t i2 = inc >> 1, i3 = inc / 3u, i4 = inc >> 2;
    const int32_t tons = P7(t, P_SYN + 1) * 3;
    const int32_t w2 = CLAMP(tons, 0, 127), w3 = CLAMP(tons - 127, 0, 127), w4 = CLAMP(tons - 254, 0, 127);
    const int32_t sub = P7(t, P_SYN + 5), g = 256 + P7(t, P_SYN + 3) * 6;   /* ACTV: x1 .. x4 into the fold */
    const int32_t aint = P7(t, P_SYN + 4);
    for (int i = 0; i < M2K_SUB; i++) {
        const int32_t s2 = tri_of(t->ph[1]), s3 = tri_of(t->ph[2]), s4 = tri_of(t->ph[3]);
        const int32_t subs = (s2 * w2 + s3 * w3 + s4 * w4) / 381;  /* (all three full: one full scale) */
        int32_t y = (tri_of(t->ph[0]) + (subs * sub) / 127) >> 1;
        y = fold16((y * g) >> 8);
        y += (((y * loop) >> 15) * aint) / 127;                         /* AINT: the echoes' AM (2^15 x 127: a word) */
        o[i] = (int16_t)sat16((y * 3) >> 2);
        t->ph[0] += inc; t->ph[1] += i2; t->ph[2] += i3; t->ph[3] += i4;
        if (i == M2K_SUB - 1) t->subv = s2;
    }
}

/* MODAL (after Plaits' modal and string engines, MI's, MIT: not a port of their code; RAGANA's in fixed point): twelve
 * two-pole resonators struck by a burst of noise with each note (EXCT NOTE) or by sparse random strikes (DUST, with the
 * notes too). TYPE STR: the partials harmonic, MATR stretching them as a stiff string's; MOD: a free bar's, MATR from
 * a harmonic series to the bar's and past it. BRIT: the strike's brightness and how much shorter the high modes ring;
 * DCAY 0.05 .. 10 s; WET the modes against the bare strike; TUNE +-24 semitones */
static const uint16_t BAR_Q8[12] = {256, 705, 1383, 2287, 3415, 4772, 6352, 8159, 10190, 12446, 14929, 17636};
#define MODAL_N 12
/* the modes' floor: -(1 << 22) is 0xFFC00000, which tools/fm1/build.py's ROM check (0xFFC00000..0xFFD00000) takes
 * for a ROM address; a few steps below it (and below any +-1 the compiler may fold in) is the same clamp to the ear */
#define MODAL_LO (-(1 << 22) - 8)
typedef struct { int32_t a1[MODAL_N], a2[MODAL_N], gx[MODAL_N], klp, wet; int n, dust; } modal_k_t;
/* MODAL's block of samples, in RAM on the FM-1 (HOT_FN, m2k_core.c): the strike, the modes, the mix */
HOT_FN void modal_loop(trk_t *t, int16_t *o, const modal_k_t *mk)
{
    const int n = mk->n, dust = mk->dust;
    const int32_t klp = mk->klp, wet = mk->wet;
    for (int i = 0; i < M2K_SUB; i++) {
        int32_t x = 0;
        if (t->mexc > 0) { x = (int32_t)(noise_step(&t->lfsr) >> 16) - 32768; x = (x * t->mexc) / 96; t->mexc--; }
        if (dust && (noise_step(&t->lfsr2) >> 21) == 0) t->mexc = 8 + (int32_t)(t->lfsr2 & 31);   /* ~20 strikes a second */
        t->mlp += ((x - t->mlp) * klp) >> 15;
        const int32_t e = t->mlp;
        int32_t sum = 0;
        for (int k = 0; k < n; k++) {
            int32_t y = (int32_t)mul_sh_h(mk->a1[k], t->my[k][0], 29) - (int32_t)mul_sh_h(mk->a2[k], t->my[k][1], 29)
                        + ((e * mk->gx[k]) >> 15);
            y = CLAMP(y, MODAL_LO, 1 << 22);
            t->my[k][1] = t->my[k][0];
            t->my[k][0] = y;
            sum += y;
        }
        int32_t v = (sum >> 2) * wet / 127 + e * (127 - wet) / 127;
        o[i] = (int16_t)lim_soft(v);
    }
}
static void modal_block(int ti, int32_t pitch)
{
    trk_t *t = &trk[ti];
    int16_t *o = blk[ti];
    pitch += (PB8(t, P_SYN + 5) * 3) >> 5;
    const uint32_t inc = inc_of(pitch);
    const int str = PN(t, P_SYN, 2) == 0, dust = PN(t, P_SYN + 4, 2) == 1;
    const int32_t matr = P7(t, P_SYN + 1), brit = P7(t, P_SYN + 2), dcay = P7(t, P_SYN + 3), wet = P7(t, P_SYN + 6);
    /* 1 - r at DCAY's time (T60 = 0.05 s x 200^(d / 127)), Q30 */
    const uint32_t om = mulu_hi(3365170u, iexp2_q16(-(dcay * 1956 / 127)), 16);
    modal_k_t mk;
    int32_t *const a1 = mk.a1, *const a2 = mk.a2, *const gx = mk.gx;
    int n = 0;
    for (int k = 0; k < MODAL_N; k++) {
        int32_t rq8;                                                    /* the partial's ratio, Q8 */
        if (str) rq8 = (k + 1) * 256 + (((k + 1) * (k + 1) * (k + 1)) * matr) / 40;   /* (k (1 + B k^2 / 2)) */
        else rq8 = (k + 1) * 256 + (((int32_t)BAR_Q8[k] - (k + 1) * 256) * matr) / 64;
        if (((uint32_t)rq8 >> 8) >= 0x60000000u / (inc ? inc : 1u)) break;   /* past ~16 kHz: none */
        const uint32_t ph = mulu_hi(inc, (uint32_t)rq8, 8);
        uint32_t omk = om + mulu_hi(om, (uint32_t)(k * (127 - brit)), 5);
        if (omk > (1u << 28)) omk = 1u << 28;
        const int32_t r30 = (int32_t)((1u << 30) - omk);
        a1[n] = (int32_t)mul_sh(r30, sinp(ph + 0x40000000u), 15);       /* 2 r cos w, Q29 */
        a2[n] = (int32_t)mul_sh(r30, r30, 31);                          /* r^2, Q29 */
        gx[n] = (sinp(ph) * (32 - (k * (127 - brit)) / 64)) >> 5;      /* the strike's share: brighter, higher */
        if (gx[n] < 0) gx[n] = 0;
        n++;
    }
    mk.klp = 2048 + brit * 240;                                         /* the strike's low-pass, Q15 */
    mk.wet = wet; mk.n = n; mk.dust = dust;
    HOT(modal_loop)(t, o, &mk);
}

/* SWARM (after Plaits' swarm engine, not its code): eight saws in grains, each grain a Hann window, new grains as often
 * as DENS asks, GRAN long (6 .. 190 ms); AUX from the saws to sines; TUNE +-24 semitones. 0.7 (the owner's: quiet,
 * unsure, falling apart): each voice its own place in the spread, SPRD's cube (a fine detune low, +-7 semitones at the
 * top) and a grain's draw a fifth of it around that, as a supersaw; and its level held even -- the windows' sum
 * (their squares' root) divided out, block by block (x4 at most: a lone grain), so it is as loud as the others */
#define SW_LV 32                        /* SWARM's level, x/16 (as loud as SPIGA, WSHP) */
/* SWARM's block of samples, in RAM on the FM-1 (HOT_FN, m2k_core.c): the grains summed, the level held */
HOT_FN void swarm_loop(trk_t *t, int16_t *o, const uint32_t *inc, int32_t aux, int32_t g0, int32_t g1)
{
    for (int i = 0; i < M2K_SUB; i++) {
        int32_t sum = 0;
        for (int v = 0; v < 8; v++) {
            if (!t->ginc[v]) continue;
            const uint32_t w = t->gph[v];
            const int32_t env = (32767 - sinp(w + 0x40000000u)) >> 1;                 /* Hann, 0 .. 32767 */
            const int32_t saw = (int32_t)(t->ph[v] >> 16) - 32768, sn = sinp(t->ph[v]);
            const int32_t s = saw + (((sn - saw) * aux) >> 7);
            sum += (s * env) >> 15;
            t->ph[v] += inc[v];
            t->gph[v] = w + t->ginc[v];
            if (t->gph[v] < w) t->ginc[v] = 0;                                         /* the grain's end */
        }
        const int32_t gi = g0 + (((g1 - g0) * i) >> 4);
        o[i] = (int16_t)lim_soft((int32_t)mul_sh_h(sum, gi, 16) * SW_LV >> 4);
    }
}
static void swarm_block(int ti, int32_t pitch)
{
    trk_t *t = &trk[ti];
    int16_t *o = blk[ti];
    pitch += (PB8(t, P_SYN + 3) * 3) >> 5;
    const int32_t sprd = P7(t, P_SYN), dens = P7(t, P_SYN + 1), gran = P7(t, P_SYN + 2), aux = P7(t, P_SYN + 4);
    const int32_t span = (((sprd * sprd) / 127) * sprd * 448) / (127 * 127);      /* 1/64 semitones: SPRD's cube, to +-7 */
    uint32_t inc[8];
    for (int v = 0; v < 8; v++) {
        if (!t->ginc[v] && (int32_t)((noise_step(&t->lfsr) >> 20) & 4095) < (dens * dens) / 4 + 1) {   /* a new
                                                       * grain: from ~0.7 a second a voice to nearly always */
            const uint32_t len = 256u + (uint32_t)gran * 64u;
            t->ginc[v] = 0xFFFFFFFFu / len;
            t->gph[v] = 0;
            const int32_t at = (span * (2 * v - 7)) / 7, jit = (((int32_t)((noise_step(&t->lfsr2) >> 16) & 0xFFFF) - 32768) * span) >> 17;
            t->gdet[v] = (int16_t)(at + jit / 5 * 2);
        }
        inc[v] = t->ginc[v] ? inc_of(pitch + t->gdet[v]) : 0;
    }
    uint32_t s2 = 1;                                   /* the windows' squares (each a quarter of 2^30 at most) */
    for (int v = 0; v < 8; v++) if (t->ginc[v]) { const int32_t e = (32767 - sinp(t->gph[v] + 0x40000000u)) >> 2; s2 += (uint32_t)(e * e); }
    int32_t g1 = (int32_t)iexp2_q16((28 * 256 - ilog2_q8(s2)) / 2);                 /* one whole window: x1 */
    if (g1 > 4 << 16) g1 = 4 << 16;
    const int32_t g0 = t->sg ? t->sg : g1;
    t->sg = g1;
    HOT(swarm_loop)(t, o, inc, aux, g0, g1);
}

/* WSHP (after Plaits' waveshaping engine, not its code): a triangle through a shaper (SHAP: from the triangle toward a
 * square), lifted off its middle (ASYM) and folded (FOLD); AUX toward a rectified fold an octave up (Warps' way);
 * TUNE +-24 semitones */
static void wshp_block(int ti, int32_t pitch)
{
    trk_t *t = &trk[ti];
    int16_t *o = blk[ti];
    pitch += (PB8(t, P_SYN + 3) * 3) >> 5;
    const uint32_t inc = inc_of(pitch);
    const int32_t shap = 256 + P7(t, P_SYN) * 14, fold = 256 + P7(t, P_SYN + 1) * 10;   /* x1 .. x8, x1 .. x6 */
    const int32_t asym = P7(t, P_SYN + 2) * 128, aux = P7(t, P_SYN + 4);
    for (int i = 0; i < M2K_SUB; i++) {
        int32_t x = lim_soft((tri_of(t->ph[0]) * shap) >> 8);
        x = ((x + asym) * fold) >> 8;
        const int32_t a = fold16(x), r = fold16((((a < 0 ? -a : a) * 2) - 32767) * 2);
        o[i] = (int16_t)sat16(a + (((r - a) * aux) >> 7));   /* (3/4 burnt: 0.9.3, the owner's -- quiet; now as loud as SPIGA) */
        t->ph[0] += inc;
    }
}

/* the placeholder (the Mutable machines, until their ports): a sine at the pitch (1/64 semitones), into blk */
static void mach_block(int ti, int m, int32_t pitch)
{
    if (m == M_SPIGA) { spiga_block(ti, pitch); return; }
    if (m == M_MODAL) { modal_block(ti, pitch); return; }
    if (m == M_SWARM) { swarm_block(ti, pitch); return; }
    if (m == M_WSHP) { wshp_block(ti, pitch); return; }
    trk_t *t = &trk[ti];
    int16_t *o = blk[ti];
    const uint32_t inc = inc_of(pitch);
    for (int i = 0; i < M2K_SUB; i++) {
        o[i] = (int16_t)sat16(sinp(t->ph[0]));
        t->ph[0] += inc;
    }
}

/* -------------------------------------------------------------------------------------------- envelopes */

static uint32_t hold_bpm = 120;       /* the pattern's tempo, for HOLD (set by each track's block) */
static uint32_t ext_bpm;               /* the clock in's tempo (GLO > MIDI SYNC IN), 0 when the pattern's rules */
static void mx_gate_end(int ti);       /* the sequencer's: a track's note ends (NOTES out) */

/* the amp's attack from a level (a trig over a sounding note): its phase where its square is that level, so the rise
 * goes on from there, no step */
static uint32_t atk_from(uint32_t lv)
{
    uint32_t r = 0, b = 1u << 14;                   /* the square root, Q15, of a Q30 level (2^30 at most) */
    for (; b; b >>= 1) if ((r + b) * (r + b) <= lv) r += b;
    return lv >= (1u << 30) ? 1u << 30 : r << 15;
}

#define PARK_N 8                       /* the CPU guard's fade, blocks: 2.9 ms, one FM-1 render */

/* the CPU guard's fade (m2k_guard): the amp straight down to nothing over PARK_N blocks, then the note ends. A
 * tail's cut (not resting) gives way to a note that comes meanwhile: it plays as ever */
static inline void env_park(trk_t *t)
{
    if (t->park) {                     /* (a note that comes in it ends the fade: voice_trig) */
        if (t->park == 1) { t->aenv = 0; t->astage = 0; }
        else {
            uint32_t cap = (t->park_lv / PARK_N) * (uint32_t)(t->park - 2);   /* (2^30 at most) */
            if (t->aenv > cap) t->aenv = cap;
        }
        t->park--;
    }
    if (t->astage == 0) t->sounding = 0;
}

/* RAGANA's AHD (the owner's, 2026-12-01): the attack a square of its time to full (an even swell; ATK 0 a straight
 * 1 ms, the hit's edge), the hold v / 32 of a beat at the tempo (127: while the note lasts, a key held or the step's
 * gate), the decay straight in dB to -60 at its time. DEC 127 none: the note stays, an endless sustain, until the next
 * note, the sequencer's stop (the shortest fall) or DEC turned down. No release and no choke: a key let go ends HOLD
 * 127's hold, nothing else */
static void env_block(trk_t *t)
{
    if (t->hush && t->astage && t->astage < 4) t->astage = 4;
    switch (t->astage) {
    case 1:
        if (t->dip) { t->aenv -= t->aenv / t->dip--; break; }   /* the last note out first, straight to silence in XF_N
                                                                 * blocks (voice_trig) */
        t->aph += T_AATK_INC[t->eff[P_ATK]];        /* (2^30 at most, twice: a word) */
        t->aenv = t->eff[P_ATK] ? mulu_hi(t->aph, t->aph, 30) : t->aph;
        if (t->aph >= (1u << 30)) {
            t->aenv = t->aph = 1u << 30;
            t->astage = 2;
            int h = t->eff[P_HOLD];
            t->hold = h == 127 ? -1 : (int32_t)((((uint32_t)h * HOLD_K) / hold_bpm + 128) >> 8);
        }
        break;
    case 2:
        if (t->hold < 0) { if (!t->gate || t->let_go) t->astage = 3; }
        else if (t->hold-- <= 0) t->astage = 3;
        break;
    case 3: {
        int32_t d8 = P8(t, P_DEC);
        if (d8 < 127 * 256) t->aenv = mulu_hi(t->aenv, tq_u32(T_ADEC_COEF, d8), 31);
        if (t->aenv < (1u << 15)) { t->aenv = 0; t->astage = 0; }
        break;
    }
    case 4:
        t->aenv = mulu_hi(t->aenv, T_ADEC_COEF[0], 31);
        if (t->aenv < (1u << 15)) { t->aenv = 0; t->astage = 0; }
        break;
    default:
        t->aenv = 0;
        break;
    }
    env_park(t);
}

/* --------------------------------------------------------------------------------------- the LFO, the S+H */

static uint32_t bpm10;                 /* tempo in 1/10 bpm, set by the sequencer */

/* the divisions LFO's SPD and S+H's RATE step through (the UI's DIV_NAME), in 48ths of a beat */
#define DIV_N 12
static const uint16_t DIV48[DIV_N] = {1536, 768, 384, 192, 96, 64, 48, 32, 24, 16, 12, 6};
/* a cycle of a division at the tempo: a control block's share of 2^32 (2^32 x 16 / 44100 x 48 / 600 = 124656 a 0.1 BPM;
 * 300 BPM: under 2^32) */
static inline uint32_t div_inc(int dv) { return bpm10 * 124656u / DIV48[dv]; }

/* what the LFO and the S+H can move (their DEST, a choice of MOD_N: 0 none), the LINK knob's too: the machine's eight,
 * the AHD, TIME's, the level and the pitch */
#define MOD_N 26
static const uint8_t MOD_DEST[MOD_N] = {
    0xFF, P_SYN, P_SYN + 1, P_SYN + 2, P_SYN + 3, P_SYN + 4, P_SYN + 5, P_SYN + 6, P_SYN + 7,
    P_ATK, P_HOLD, P_DEC, P_VOL, P_TIME, P_TDCY, P_TFLT, P_ABSB, P_DSND, P_FINE, P_TBAS, P_SELF, P_SQZ, P_LEVL, P_PTCH,
    P_FCUT, P_FRES};

/* the waves: SIN TRI SQR SAW RMP S&H (the UI's WAVE_NAME; VELNS's the same) */
#define WAVE_N 6
static int32_t lfo_wave(int w, uint32_t ph, int32_t rnd)
{
    int32_t x = (int32_t)(ph >> 16);
    switch (w) {
    case 0: return sinp(ph);
    case 1: return x < 32768 ? x * 2 - 32768 : (65535 - x) * 2 - 32768;
    case 2: return ph < 0x80000000u ? 32767 : -32767;
    case 3: return 32767 - x;                                   /* saw, falling */
    case 4: return x - 32768;                                   /* ramp, rising */
    default: return rnd;                                        /* a new value a cycle */
    }
}

/* the modulation: two a timbre at most, so only what they touch is set, and cleared the block after */
typedef struct { uint8_t t, p; int32_t v; } modq_t;
static modq_t modq[M2K_TRACKS * 8], modp[M2K_TRACKS * 8];
static int modn, modpn;

static void mod_add(int t, int p, int32_t v)
{
    for (int i = 0; i < modn; i++) if (modq[i].t == t && modq[i].p == p) { modq[i].v += v; return; }
    modq[modn++] = (modq_t){(uint8_t)t, (uint8_t)p, v};
}

static void mod_apply(void)
{
    for (int i = 0; i < modpn; i++) trk[modp[i].t].mod[modp[i].p] = 0;
    for (int i = 0; i < modn; i++) { trk[modq[i].t].mod[modq[i].p] = modq[i].v; modp[i] = modq[i]; }
    modpn = modn;
    modn = 0;
}

/* a depth (bipolar, 64 none) on a value of -32767..32767: 1/256 steps of the destination, +-63 of them at the ends */
static inline int32_t mod_amt(const trk_t *t, int dp, int32_t v) { return (v * PB8(t, dp)) >> 15; }

static void agit_block(int ti);

/* a timbre's LFO (free, on the tempo: its division a cycle) and S+H (a value drawn each division, slewed toward:
 * SLEW 0 a step, 127 ~0.4 s) a block */
static void lfo_block(int ti)
{
    trk_t *t = &trk[ti];
    uint32_t p = t->lph;
    t->lph += div_inc(PN(t, P_LSPD, DIV_N));
    if (t->lph < p) t->lrnd = (int32_t)(rnd32() >> 16) - 32768;
    int32_t v = lfo_wave(PN(t, P_LWAV, WAVE_N), t->lph, t->lrnd);
    mon.lfo[ti][0] = v;
    int dst = MOD_DEST[PN(t, P_LDST, MOD_N)];
    if (dst != 0xFF && t->eff[P_LDPT] != 64) mod_add(ti, dst, mod_amt(t, P_LDPT, v));
    p = t->sph;
    t->sph += div_inc(PN(t, P_SRAT, DIV_N));
    if (t->sph < p) t->shv = (int32_t)(rnd32() >> 16) - 32768;
    int sl = (P7(t, P_SSLW) * 10) >> 7;
    t->sho += sl ? (t->shv - t->sho) >> sl : t->shv - t->sho;
    mon.lfo[ti][1] = t->sho;
    dst = MOD_DEST[PN(t, P_SDST, MOD_N)];
    if (dst != 0xFF && t->eff[P_SDPT] != 64) mod_add(ti, dst, mod_amt(t, P_SDPT, t->sho));
    agit_block(ti);
    t->xin = 0;                                        /* XMOD: the others' last samples, each by its own knob (its send,
                                                        * 64 x1: 0.9.3, the owner's), summed (both a block late: the same
                                                        * on one core or two) */
    const uint8_t *xg = rxma;
    if (xg[ti]) for (int k = 0; k < M2K_TRACKS; k++) if (k != ti && xg[k]) t->xin += (trk[k].xlast * xg[k]) >> 6;
}

/* AGIT (RAGANA's, after Strega's agitation): a ramp up then down (ANGL: all fall at -64, a triangle at 0, all rise
 * at +63), from once a minute to audio (SPD; KTRK: the note's pitch on it too), free (FREE), from each note (NOTE) or
 * each step (STEP); on the loop's filter, the time, the loop's decay, the machine's ACTV slot and the pitch, each by its
 * own bipolar depth, and heard as a voice (AUD, track_block) */
static inline int32_t agit_at(const trk_t *t, uint32_t ph)
{
    uint32_t x = ph >> 16;
    uint32_t u = x < t->agr ? (x * t->aga) >> 16 : ((65535u - x) * t->agb) >> 16;   /* 0 .. 65535 */
    return (int32_t)u - 32768;
}
/* LOOP off (NOTE and STEP only: FREE always cycles): an envelope, 0 at rest, up to full at the rise's end and back;
 * on, the cycle around its middle as ever */
static inline int agit_loops(const trk_t *t) { return t->eff[P_ALOOP] >= 64 || PN(t, P_AGAT, 3) == 0; }
static inline int32_t agit_val(const trk_t *t, uint32_t ph, int loop)
{
    if (loop) return agit_at(t, ph);
    return !t->agrun ? 0 : (agit_at(t, ph) + 32768) >> 1;
}

static void agit_block(int ti)
{
    trk_t *t = &trk[ti];
    /* the rate: 1/60 Hz at SPD 0 up ~17 octaves to ~2 kHz at 127 (KTRK burnt, 0.9.3, the owner's: 0 for every sound,
     * its byte kept, unheard) */
    int32_t e = P7(t, P_ASPD) * 4326 / 127;
    e = CLAMP(e, 0, 18 * 256);
    t->aginc = (1626u * iexp2_q16(e & 255)) >> 16 << (e >> 8);    /* (1626: 1/60 Hz of 2^32 a sample at 44.1 kHz) */
    int32_t r = 32768 + PB8(t, P_ANGL) * 2;                            /* the rise's share, of 65536 */
    r = CLAMP(r, 1311, 64225);
    t->agr = (uint16_t)r;
    t->aga = 4294901760u / (uint32_t)r;
    t->agb = 4294901760u / (uint32_t)(65536 - r);
    const int loop = agit_loops(t);
    const int32_t v = agit_val(t, t->agph, loop);
    const uint32_t ph0 = t->agph;
    t->agph += t->aginc * M2K_SUB;
    if (!loop && t->agph < ph0) { t->agrun = 0; t->agph = 0xFFFFFFFFu; }   /* (the fall's end: held there) */
    static const uint8_t SRC[4] = {P_AFLT, P_ATIM, P_AACT, P_APIT};   /* (DCY burnt: 0.9.1, the owner's -- four, one page) */
    /* the third, OSC: the machine's own (0.9.3, the owner's: TUNE there was PIT twice; MODAL's MATR, weightier than
     * its DCAY): SPIGA's ACTV, MODAL's MATR, SWARM's SPRD, WSHP's FOLD */
    static const uint8_t ACT[M_COUNT] = {[M_SPIGA] = P_SYN + 3, [M_MODAL] = P_SYN + 1, [M_SWARM] = P_SYN, [M_WSHP] = P_SYN + 1};
    const uint8_t DST[4] = {P_FCUT, P_TIME, ACT[rmach[ti] % M_COUNT], P_PTCH};   /* (FLT: the timbre's filter) */
    for (int i = 0; i < 4; i++) {
        const int dp = SRC[i];
        if (t->eff[dp] != 64 || t->mod[dp]) mod_add(ti, DST[i], mod_amt(t, dp, v));
    }
}

/* the transport's start: both on the bar */
static void lfo_restart(void)
{
    for (int i = 0; i < M2K_TRACKS; i++) trk[i].lph = trk[i].sph = 0;
}

/* ---------------------------------------------------------------------------------------------- voices */

/* the store: the working patterns, then the settings. PAT(i) is pattern i. Where RAM is short (the FM-1:
 * M2K_PAT_SLOTS 2) two patterns are unpacked at a time, the rest packed in the working image (m2k_proj.c, pat_load);
 * elsewhere every pattern is (and pat[i] is pattern i too) */
#ifndef M2K_PAT_SLOTS
#define M2K_PAT_SLOTS M2K_PATTERNS
#endif
static struct {
    m2k_pattern_t p[M2K_PAT_SLOTS];
    uint8_t set[S_COUNT];
} store_ POOL;
static int cur_pat;
#if M2K_PAT_SLOTS < M2K_PATTERNS
#if M2K_PAT_SLOTS != 2
#error "the pattern cache keeps two patterns unpacked"
#endif
#define PAT_CACHE 1
static int16_t pat_idx[2] = {-1, -1};           /* the pattern each slot holds, -1 none */
static m2k_pattern_t *pat_load(int i);
static inline m2k_pattern_t *PAT(int i)
{
    return pat_idx[0] == i ? &store_.p[0] : pat_idx[1] == i ? &store_.p[1] : pat_load(i);
}
#else
#define PAT_CACHE 0
#define PAT(i) (&store_.p[(i)])
#define pat (store_.p)
#endif
static int pat_can_open(int j);                  /* (m2k_proj.c) may pattern j become the playing one */
static uint8_t master_vol = 100;

/* the CPU guard (m2k_guard): a sounding track faded out, its note ended (env_block); resting (hold), its trigs silent
 * until there is room, else (a tail's cut) its next note as ever */
static void trk_park(int ti, int32_t cost, int hold)
{
    trk_t *t = &trk[ti];
    t->park = PARK_N + 1;
    t->park_lv = t->aenv;
    t->park_cost = cost;
    t->held = (uint8_t)(hold != 0);
}

/* a trig: the note always (a trigless trig moves the pitch too), then the AHD (and the machine with it) unless SKIP
 * masks it (ST_NOAMP) */
static void voice_trig(int ti, int note, int vel, int slide, unsigned skip)
{
    trk_t *t = &trk[ti];
    t->note = (uint8_t)note;
    t->ptarget = note * 64;
    t->vel = (uint8_t)vel;
    if (slide && t->sounding) {
        t->slide = 1;
        t->gate = 1;
        t->hush = 0;
        return;
    }
    t->slide = 0;
    if (!t->sounding || t->eff[P_PORT] == 0) t->pitch = t->ptarget;
    if (t->held) return;               /* (resting for the CPU guard: the note moves, nothing sounds) */
    if (!(skip & ST_NOAMP)) {
        /* over a note still heard: the machine crossfades its restart (mach_trig); ATK 0's hit masks one under XF_HIT
         * (a hit over a quiet tail restarts as it always has, as the drums do) */
        int legato = t->sounding && (t->aenv >> 15) >= XF_MIN && (t->eff[P_ATK] || t->peak >= XF_HIT);
        t->gate = 1;
        t->let_go = 0;
        t->hush = 0;
        t->sounding = 1;
        t->astage = 1;
        /* every attack from silence, its whole time heard on every note (the owner's, 2026-11-18: one carried on from
         * where the last note was came in short, a note played soon after another). ATK 0: percussive, its 1 ms rise
         * the hit's edge, as bank A's drums have it; a slower attack over a note still heard first lets that note fall
         * to silence, straight, in XF_N blocks (2.9 ms, while the machine crossfades): no step */
        t->aph = 0;
        t->dip = (uint8_t)(t->eff[P_ATK] && legato ? XF_N : 0);
        t->park = 0;                   /* a tail's fade (the guard's) gives way to the note: it plays as ever */
        t->pfade = 0;                  /* (and PANIC's: a note played in it is heard) */
        if (PN(t, P_AGAT, 3) == 1) { t->agph = 0; t->agrun = 1; }   /* AGIT's NOTE: from the note */
        mach_trig(t, PAT(cur_pat)->machine[ti], legato);
    }
    if (!(skip & ST_NOFLT)) t->fstage = 1;   /* the filter's AD from where it is (FILT 2/2) */
    mon.trig[ti]++;
}

static void voice_on(int ti, int note, int vel, int slide) { voice_trig(ti, note, vel, slide, 0); }

static void mx_note_off(int t);        /* (the sequencer's: NOTES out) */

static void voice_off(int ti)
{
    trk_t *t = &trk[ti];
    t->gate = 0;
    t->gate_left = -1;
    t->let_go = 1;
    mx_note_off(ti);                   /* its note out ends with it (no gate end comes to send it) */
}

/* the fork: the sequencer stopped -- every note ends, a REL OFF drone too (voice_off alone would leave it holding) */
static void voice_hush(int ti)
{
    voice_off(ti);
    trk[ti].hush = 1;
}

#define T_CLIP 32244                   /* a track's ceiling, per channel after the pan: just under full at LEV 127 */
#define C_TRACK 120                    /* a sounding track's cost for the split (the placeholder's, its chain's) */

/* a track's block: its gate, its envelope, its pitch (the glide, PTCH), its machine, then the amp, VOL (an accent
 * coming or going on a sounding note across the block), the pan, LEV and the sends to its delay and the reverb */
/* a voice's amp, its level and its sends over a block, in RAM on the FM-1 (HOT_FN, m2k_core.c): its peak back */
typedef struct { int32_t a0, da, vol, gm, dry, ds; } amp_k_t;
HOT_FN int32_t voice_amp(const int16_t *b, const amp_k_t *k, int32_t *restrict L, int32_t *restrict dsend)
{
    const int32_t a0 = k->a0, da = k->da, vol = k->vol, gm = k->gm, dry = k->dry, ds = k->ds;
    int32_t pk = 0;
    for (int i = 0; i < M2K_SUB; i++) {
        int32_t s = (int32_t)mul_sh_h(b[i], a0 + ((da * i) >> 4), 15);
        s = (int32_t)mul_sh_h(s, vol, 15);
        int32_t mm = CLAMP(s, -T_CLIP, T_CLIP);    /* (0.3: the timbre mono to the pan, post_block's last) */
        int32_t as = (int32_t)(((uint32_t)(mm < 0 ? -mm : mm) * (uint32_t)gm) >> 15);
        if (as > pk) pk = as;
        L[i] += (mm * dry) >> 15;
        dsend[i] = (mm * ds) >> 15;
    }
    return pk;
}
static void track_block(int ti, int32_t *restrict L, int32_t *restrict dsend)
{
    trk_t *t = &trk[ti];
    int m = rmach[ti];
    if (t->gate_left > 0 && --t->gate_left == 0) { t->gate = 0; t->gate_left = -1; mx_gate_end(ti); }   /* the step's gate:
                                                          * hold and decay go on; its note out marked, sent after */
    env_block(t);
    if (!t->sounding && t->astage == 0) {
        t->amp0 = t->amp1 = 0;
        t->peak = 0;
        mon.aenv[ti] = 0;
        mon.astage[ti] = 0;
        t->xlast = 0;                  /* (silent: nothing on the other's pitch, not its last sample held) */
        PROF(2);
        return;
    }
    if (t->mach != m) machine_reset(ti, m);
    /* pitch: the note, its glide, the track's PTCH. A step's size rounded away from zero both ways */
    int32_t g = t->slide && t->eff[P_PORT] == 0 ? T_GLIDE[40] : tq_u16(T_GLIDE, P8(t, P_PORT));
    int32_t gd = t->ptarget - t->pitch;
    int32_t gs = gd * g;                                                   /* notes 0..255 apart: under 2^31 */
    t->pitch += gd > 0 ? (gs + 65535) >> 16 : gs >> 16;
    int32_t pitch = t->pitch + (PB8(t, P_PTCH) >> 2);
    PROF(2);
    pitch += (t->xin * rxma[ti]) >> 13;   /* XMOD (0.9.3, the owner's: a knob a timbre, its send and its
                                                     * return): the others on this one's pitch (FM), by its own knob (64 and
                                                     * 64: x1, as 0.8's XMOD and 0.9.1's MIX and A at 64) */
    mach_block(ti, m, pitch);
    t->xlast = blk[ti][M2K_SUB - 1];
    if (t->eff[P_LPG]) t->xlast = (t->xlast * (t->lpgv > 32767 ? 32767 : t->lpgv)) >> 15;   /* LPG: a timbre it closes moves
                                                                     * the other no more (0.3, the owner's: "the AMs too") */
    if (t->eff[P_AAUD]) {                              /* AGIT's AUD: the agitation heard, under the AHD with the rest */
        const int32_t au = P7(t, P_AAUD);
        const int loop = agit_loops(t);
        uint32_t ph = t->agph - t->aginc * M2K_SUB;    /* (lfo_block moved it on: from this block's start) */
        for (int i = 0; i < M2K_SUB; i++, ph += t->aginc)
            blk[ti][i] = (int16_t)sat16(blk[ti][i] + ((agit_val(t, ph, loop) * au) >> 8));
    }
    PROF_M(m);
    t->amp0 = t->amp1;
    t->amp1 = (int32_t)(t->aenv >> 15);
    mon.aenv[ti] = t->amp1;
    mon.astage[ti] = t->astage;
    const int32_t vol = tq_u16(T_VOLK, P8(t, P_VOL));   /* (the accent burnt, the owner's: the level lives in ENV's VOL,
                                                         * a step's own by its lock) */
    int32_t lev = tq_u16(T_VOL, P8(t, P_LEVL));
    int32_t pan = (int32_t)TRK_PAN[ti] << 8;
    const int32_t gl = tq_u16(T_PAN, pan), gr = tq_u16(T_PAN, 127 * 256 - pan), gm = gl > gr ? gl : gr;   /* (the pan's: after
                                                                     * the chain now, post_block; here its louder side, for the peak) */
    /* the sends (straight in level: half way 6 dB under the most): to the timbre's TIME and to the reverb;
     * the dry always whole */
    const int32_t ds = tq_u16(T_SEND, P8(t, P_DSND)), dry = lev;
    t->rsg = tq_u16(T_SEND, P8(t, P_RSND));            /* (the reverb's send: after the chain, post_block) */
    t->dsent = ds != 0;
    t->ccost = C_TRACK;
    const amp_k_t ak = {t->amp0, t->amp1 - t->amp0, vol, gm, dry, ds};
    const int32_t pk = HOT(voice_amp)(blk[ti], &ak, L, dsend);
    t->peak = pk;
    if (pk > mon.peak[ti]) mon.peak[ti] = pk;
    PROF(2);
}
