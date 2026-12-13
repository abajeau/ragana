/* SPDX-License-Identifier: GPL-3.0-only */
/* MONO2K's effects. Each track has its own delay, as on the Monomachine (time in 1/64 notes, feedback, and a
 * base / width band in the loop); here it runs at half rate in 8-bit mu-law, which is the memory budget and the
 * colour. The bus is the lofi part: a reverb at 22 kHz (a feedback delay network, 0.3 to 24 s), a 4-bit ADPCM crunch
 * and a drive into the soft clip; and PERFORM's effects over them while FX is held (the repeats from the glitch's
 * ring, the tape's wow). 1.5 cut the bus's HISS, TAPE and GLCH for the FM-1's time (the owner's: "the important are
 * ADPC, reverb, drive"): a pattern keeps their bytes, unheard. */

HOT_INL uint8_t mulaw_enc(int32_t x)
{
    int sign = 0;
    if (x < 0) { sign = 0x80; x = -x; }
    if (x > 32635) x = 32635;
    x += 0x84;                         /* 0x84 .. 0x7FFF: the segment is the top bit's place over bit 7 */
    int exp = x >= 0x800 ? 4 : 0;
    if (x >= (0x200 << exp)) exp += 2;
    if (x >= (0x100 << exp)) exp += 1;
    int man = (x >> (exp + 3)) & 0x0F;
    return (uint8_t)~(sign | (exp << 4) | man);
}

static uint32_t sps_q8 = 1411200;      /* samples per sixteenth, Q8; the sequencer sets it */

/* the bus's record of a block (the render's, below: the bus plays a block behind the tracks) */
typedef struct { uint8_t kd, dtim, dfb, dbas, dwid, pan, levl, absb, fine, self, sqz; } dl_par_t;
typedef struct {
    int32_t L[M2K_SUB], R[M2K_SUB], rs[M2K_SUB];   /* the tracks' sums */
    int32_t tm[M2K_TRACKS][M2K_SUB];               /* each timbre's output (its mid): VELNS's modulator after the reverb */
    int32_t pre[M2K_TRACKS][M2K_SUB];              /* each timbre at the insert (before the filter, 0.7): GLUE's and VELNS's
                                                    * input there, the block after's detector and modulator */
    uint32_t gg0, gg1;                             /* the insert's: GLUE's gain across the block (Q16, its MIX in) */
    int32_t gx;                                    /* POS: GLUE's share before the filter (Q15) */
    uint8_t vdp[M2K_TRACKS], gon;                  /* VELNS's depth, each timbre's (its curve's, vel_gains's scale); GLUE on */
    uint32_t sps;                                  /* the tempo (sps_q8) */
    uint8_t glob[G_COUNT];                         /* the pattern's controls */
    uint8_t run, mvol, valid;                      /* playing; the master; filled */
    uint8_t matt;                                  /* GLO MIX's MSTR (S_MATT, stored) */
} brec_t;
static brec_t brec[2] POOL;
static uint8_t bcur;                   /* the record this block fills */
/* a timbre's voice handed to its chain a block later (0.9.1, the owner's: one timbre playing, the first core 38 %, the
 * second 20 % -- a chain waited for its voice in the same block, so voice and chain ran one after the other): the
 * voice's mono out with its sends, and what the chain reads of the voice as it stood then, so the two run apart, on
 * either core at once. Two of them: the voices fill one while the chains read the other */
typedef struct {
    int32_t tm[M2K_SUB], ds[M2K_SUB];  /* the timbre's out (TIME's echoes join it in the chain), its send to TIME */
    int32_t a15, pitch, rsg, peak;     /* its AHD (Q15), its pitch, its reverb send's gain, its peak */
    uint16_t ccost;
    uint8_t dsent;                     /* it sent to TIME */
} vh_t;
static vh_t vh[2][M2K_TRACKS];
static uint8_t vcur;                   /* the one the voices fill this block */

/* the tempo and the running the bus plays its block at (the record's) */
static uint32_t bsps = 1411200;
static uint8_t brun;

/* one line's sample at a fractional position, Q8 of a line sample (unsigned: it wraps, after minutes) */
HOT_INL int32_t dl_read(const uint8_t *b, uint32_t mask, uint32_t pos)
{
    uint32_t j = pos >> 8;
    int32_t f = (int32_t)(pos & 255);
    return (T_MULAW[b[j & mask]] * (256 - f) + T_MULAW[b[(j + 1) & mask]] * f) >> 8;
}

/* a line's sample, encoded. Under GATE (a feedback under unity's dead band: rounded to the nearest mu-law step, an
 * echo DFB / 64 as loud as the last can round back to it, a pass after a pass, for ever) it takes the step below
 * it instead, so a tail ends in silence */
HOT_INL uint8_t mulaw_line(int32_t x, int32_t gate)
{
    uint8_t q = mulaw_enc(x);
    int32_t a = x < 0 ? -x : x, d = T_MULAW[q];
    if (a < gate && q != 0xFF && q != 0x7F && (d < 0 ? -d : d) >= a) q++;   /* (a code on is a step nearer silence) */
    return q;
}

/* the track's delay, after the Monomachine's (measured): DTIM in 256ths of a note plus 7.6 ms; the send |d| / 64
 * (format 17: the Monomachine's square, (d / 64)^2, left a third of the knob near silent), negative keeping the
 * source's side, positive ping-pong; feedback DFB / 64, unity at 64 and saturating above; the
 * echoes through a one-pole HP at DBAS and a one-pole LP at DBAS + DWID. The line runs at half rate in 8-bit mu-law;
 * a time longer than the line slows its clock instead, the echoes darker, as a tape or a BBD would. Ping-pong
 * keeps a sum and a difference line, each half the memory */
/* a delay's settings as its track has them now */
static void dl_par(int ti, dl_par_t *p)
{
    const trk_t *t = &trk[ti];
    const m2k_pattern_t *pp = PAT(cur_pat);
    p->kd = 0;                                       /* (0.3: one line, mono -- PING gone, the owner's; the pan after) */
    int tm = pp->machine[ti] == M_SPIGA ? (t->subv * P7(t, P_SYN + 6)) >> 17 : 0;   /* TMOD: SPIGA's sub on the time */
    p->dtim = (uint8_t)CLAMP(P7(t, P_TIME) + tm, 0, 127); p->dfb = (uint8_t)P7(t, P_TDCY); p->dbas = (uint8_t)P7(t, P_TBAS);
    int w = P7(t, P_TFLT) - p->dbas;                 /* (the loop's LP at FILT) */
    p->dwid = (uint8_t)(w < 0 ? 0 : w); p->pan = TRK_PAN[ti]; p->levl = (uint8_t)P7(t, P_LEVL);
    p->absb = (uint8_t)P7(t, P_ABSB); p->fine = (uint8_t)P7(t, P_FINE);
    p->self = (uint8_t)P7(t, P_SELF); p->sqz = (uint8_t)P7(t, P_SQZ);
}

/* a block of track ti's line: its settings p (0: the track's now), sent to this block or not, at tempo sps */
/* a line no one can hear (0.9.2, the owner's: the first core at 30 % now and then mid-session, nothing sounding) sleeps:
 * DL_FAINT, a pass of the line under ~-54 dB (SQZ's compressor holds a decaying loop there for ever, the mu-law's
 * steps feeding it: SQZ 16 at ~40 of the line's 32767, ~-53 dB out); DL_HID, the LPG shut over it, the voice silent and nothing sent for 4 s (TDCY past unity, SQZ's
 * drone: heard again only as the next note opens the LPG -- now that note starts on an empty line) */
#define DL_FAINT 64
#define DL_HID (4 * M2K_SR / M2K_SUB)
static void delay_wipe(trk_t *t, int ti)    /* the line emptied, asleep */
{
    m_set(t->dl, 0x7F, DL_LEN);
    t->dacc[0] = t->dacc[1] = t->dn = 0;
    t->dhp[0] = t->dhp[1] = t->dlp[0] = t->dlp[1] = t->dprev[0] = t->dprev[1] = 0;
    t->dhr[0] = t->dhr[1] = t->dlr[0] = t->dlr[1] = 0;
    t->dquiet = DL_LEN;
    t->dfaint = 0;
    t->dhid = 0;
    t->dcut = 0;
    t->dsleep = 1;
    mon.dly[ti] = 0;
    t->loop = 0;
}
/* the line's loop over a block, in RAM on the FM-1 (HOT_FN, m2k_core.c): delay_run's values in a,
 * the echoes added to L and R, their peak back */
typedef struct {
    uint8_t *b;
    uint32_t n, mask, rate;
    int32_t back, fb, gate, ahp, alp, gl, gr, lev, dlev;
    int dual, absb;
} dl_loop_t;
HOT_FN int32_t delay_loop(trk_t *t, const dl_loop_t *a, const int32_t *restrict in, int32_t *restrict L,
                          int32_t *restrict R)
{
    uint8_t *const b = a->b;
    const uint32_t n = a->n, mask = a->mask, rate = a->rate;
    const int32_t back = a->back, fb = a->fb, gate = a->gate, ahp = a->ahp, alp = a->alp, gl = a->gl, gr = a->gr;
    const int32_t dlev = a->dlev;
    const int dual = a->dual, absb = a->absb;
    int32_t lev = a->lev, pk = 0;
    for (int i = 0; i < M2K_SUB; i += 2) {
        int32_t x = (in[i] + in[i + 1]) >> 1;
        uint32_t pos = (t->dw << 8) + (t->dph >> 8) - (uint32_t)back;
        int32_t e[2];
        for (int c = 0; c <= dual; c++) {
            /* the one-poles carry their remainders (as zop_lp does): without, they stalled up to 252 off zero and the
             * delay never went quiet */
            int32_t y = dl_read(b + c * n, mask, pos);
            int32_t q = (y - t->dhp[c]) * ahp + t->dhr[c];
            t->dhp[c] += q >> 15;
            t->dhr[c] = q & 32767;
            q = (y - t->dhp[c] - t->dlp[c]) * alp + t->dlr[c];
            t->dlp[c] += q >> 15;
            t->dlr[c] = q & 32767;
            e[c] = t->dlp[c];
        }
        {
            const int32_t ea = e[0] < 0 ? -e[0] : e[0];
            t->dself += ((e[0] - t->dself) * 5833) >> 15;                   /* (one-pole, ~689 Hz at 22 kHz) */
            t->dsqe = ea > t->dsqe ? ea : t->dsqe - (t->dsqe >> 12) - 1;
            if (t->dsqe < 0) t->dsqe = 0;
        }
        int32_t l, r;
        if (dual) {                    /* sum and difference: the echo crosses sides on every pass */
            /* the echo comes off its filters past 16 bits and DFB runs to 1.75: its product takes 64 bits */
            uint64_t ef = mul2_q15_h(fb, e[0], e[1]);
            t->dacc[0] += ((x * (gl + gr)) >> 15) + (int32_t)ef;
            t->dacc[1] += ((x * (gl - gr)) >> 15) - (int32_t)(ef >> 32);
            l = (e[0] - e[1]) >> 1;
            r = (e[0] + e[1]) >> 1;
        } else {
            t->dacc[0] += x + (int32_t)mul_sh_h(e[0], fb, 15);
            l = (e[0] * gl) >> 15;
            r = (e[0] * gr) >> 15;
        }
        t->dn++;
        t->dph += rate;
        if (t->dph >= 65536u) {        /* the clock ticks: the inputs since the last tick, averaged, go in */
            t->dph -= 65536u;
            int loud = 0, faint = 1;
            for (int c = 0; c <= dual; c++) {
                int32_t v = t->dacc[c] / t->dn;
                if (absb) {                                     /* ABSB: the loop's loud passes squashed */
                    const int32_t g = 64 + absb * 2;
                    v = lim_soft((v * g) >> 6) * 64 / g;
                }
                faint &= v < DL_FAINT && v > -DL_FAINT;
                uint8_t q = mulaw_line(v, gate);
                b[c * n + (t->dw & mask)] = q;
                loud |= q != 0xFF && q != 0x7F;           /* mu-law's two silences */
            }
            t->dquiet = loud ? 0 : t->dquiet < 0x40000000u ? t->dquiet + 1 : t->dquiet;
            t->dfaint = !faint ? 0 : t->dfaint < 0x40000000u ? t->dfaint + 1 : t->dfaint;
            t->dw++;
            t->dacc[0] = t->dacc[1] = t->dn = 0;
        }
        l = (l * lev) >> 15;
        r = (r * lev) >> 15;
        lev += dlev;
        L[i] += (t->dprev[0] + l) >> 1;
        R[i] += (t->dprev[1] + r) >> 1;
        L[i + 1] += l;
        R[i + 1] += r;
        t->dprev[0] = l;
        t->dprev[1] = r;
        t->loop = (l + r) >> 1;
        int32_t a = (l < 0 ? -l : l) + (r < 0 ? -r : r);
        if (a > pk) pk = a;
    }
    return pk;
}

static void delay_run(int ti, const dl_par_t *p, int sent, int hid, uint32_t sps, const int32_t *restrict in,
                      int32_t *restrict L, int32_t *restrict R)
{
    trk_t *t = &trk[ti];
    dl_par_t now;
    if (t->dsleep && !sent) {          /* quiet last block and nothing sent since: it would be again, as it stands */
        return;
    }
    /* the layout from the kit's DSND, not its locks' or LFOs' (each crossing of 64 wiped the lines), and only past 64
     * by a step (a kit turned to 64 keeps the echoes it has) */
    if (!p) { dl_par(ti, &now); p = &now; }          /* (a line asleep reads none) */
    int kd = p->kd, dual = t->dmode ? kd >= 64 : kd > 64;
    if (dual != t->dmode) {            /* the lines change their layout: start them empty */
        m_set(t->dl, 0x7F, DL_LEN);
        t->dmode = (uint8_t)dual;
        t->dacc[0] = t->dacc[1] = t->dn = 0;
        t->dhp[0] = t->dhp[1] = t->dlp[0] = t->dlp[1] = 0;
        t->dhr[0] = t->dhr[1] = t->dlr[0] = t->dlr[1] = 0;
        t->dquiet = DL_LEN;
    }
    if (t->dcut == 1) {        /* the CPU guard's cut faded out (m2k_guard): the line wiped, asleep */
        delay_wipe(t, ti);
        return;
    }
    uint32_t n = dual ? DL_LEN / 2 : DL_LEN, mask = n - 1;
    t->dhid = hid && !sent ? (t->dhid < 0xFFFFu ? (uint16_t)(t->dhid + 1) : t->dhid) : 0;
    if (!sent && (t->dfaint >= n || t->dhid >= DL_HID)) {   /* (nothing in this block either: sent counts the whole block) */
        int any = 0;
        for (int i = 0; i < M2K_SUB; i++) any |= in[i];
        if (!any) { delay_wipe(t, ti); return; }
    }
    /* nothing sent, every entry of the line written silent since, the filters settled: nothing to hear, nothing to
     * work out (most tracks, most of the time; the FM-1's time) */
    int quiet = t->dquiet >= n;
    for (int i = 0; quiet && i < M2K_SUB; i++) quiet = in[i] == 0;
    if (quiet) {
        int32_t s = 0;
        for (int c = 0; c < 2; c++) {
            int32_t v[4] = {t->dhp[c], t->dlp[c], t->dprev[c], t->dacc[c]};
            for (int k = 0; k < 4; k++) s |= v[k] > 3 || v[k] < -3;
        }
        if (!s) {
            t->dhp[0] = t->dhp[1] = t->dlp[0] = t->dlp[1] = t->dprev[0] = t->dprev[1] = t->dacc[0] = t->dacc[1] = 0;
            t->dhr[0] = t->dhr[1] = t->dlr[0] = t->dlr[1] = 0;
            mon.dly[ti] = 0;
            t->loop = 0;
            t->dsleep = 1;
            t->dcut = 0;
            return;
        }
    }
    t->dsleep = 0;
    /* the time, half-rate samples Q8: whole samples once it settles (a read between two samples dulls the top) */
    int32_t target = ((int32_t)((uint32_t)p->dtim * (sps >> 5)) + (167 << 8) + 128) & ~255;
    target += (p->fine - 64) * 2048;   /* FINE: +-8 line samples a step, +-23 ms */
    if (target < 256 * 8) target = 256 * 8;
    int32_t dd = target - t->dt_q8;
    /* a time turned glides (no zipper on what the line holds); a silent line holds nothing: its time at once (in the
     * slowed clock a glide from the last time ran it fast, the first echo 19 ms early at DTIM 127: chain_delay) */
    t->dt_q8 = (dd > -64 && dd < 64) || t->dquiet >= n ? target : t->dt_q8 + (dd >> 5);
    uint32_t th = (uint32_t)t->dt_q8 >> 8, room = n - 4;
    uint32_t rate = th <= room ? 65536u : (room << 16) / th;                  /* the line's clock, Q16 */
    int32_t back = th <= room ? t->dt_q8 : (int32_t)(room << 8);               /* the delay in line samples, Q8 */
    /* SELF (LIRA-8's): the echoes, low-passed near 689 Hz, move the time they come back at (a block's step) */
    if (p->self) back = CLAMP(back + ((t->dself * p->self) >> 5), 256 * 4, (int32_t)(room << 8));
    int dfb = p->dfb;
    /* mulaw_line's gate: the dead band of mu-law's first segment is 256 / (64 - DFB), the next ones' to 4 x that (DFB 62
     * and 63, a band wide open, can still hold an echo a little over it) */
    int32_t fb = dfb * 512, gate = dfb < 64 ? 1024 / (64 - dfb) : 0;
    /* SQZ (LIRA-8's): a compressor in the loop, the feedback up to x4 under it: loud passes held down, quiet ones
     * brought up (its level followed: at once up, ~0.2 s down) */
    if (p->sqz) {
        fb = fb * (127 + 3 * p->sqz) / 127;
        if (t->dsqe > 12000) fb = (int32_t)(((uint32_t)fb * 12000u) / (uint32_t)t->dsqe);   /* (2^18 x 12000: a word) */
        gate = 0;
    }
    int dbas = p->dbas;
    int32_t ahp = T_DLY_HP[dbas], alp = T_DLY_LP[CLAMP(dbas + p->dwid, 0, 127)];
    int pan = p->pan;
    int32_t gl = 32767, gr = 32767, lev = T_VOL[p->levl], dlev = 0;   /* (the echoes at the timbre's level; mono: its pan
                                                                     * after the chain, post_block) */
    (void)pan;
    if (t->dcut > 1) {         /* the guard's cut (a tail): the echoes straight down over PARK_N blocks, a line
                                        * across each (2^15 by 8 at most) */
        const int32_t l0 = lev * (t->dcut - 1) / PARK_N, l1 = lev * (t->dcut - 2) / PARK_N;
        lev = l0;
        dlev = (l1 - l0) / (M2K_SUB / 2);
        t->dcut--;
    }
    const dl_loop_t lp = {t->dl, n, mask, rate, back, fb, gate, ahp, alp, gl, gr, lev, dlev, dual, p->absb};
    mon.dly[ti] = HOT(delay_loop)(t, &lp, in, L, R);
}

/* a track's line in its own block */
static void delay_block(int ti, int sent, int hid, const int32_t *restrict in, int32_t *restrict L, int32_t *restrict R)
{
    delay_run(ti, 0, sent, hid, sps_q8, in, L, R);
}

/* 0.3's chain after TIME (the owner's), mono (the owner's: cheaper, the pan last): the timbre's dry and its echoes
 * through the RES MACHINE (MONO2K's FX-CHORUS machine, the timbre's own effect: no track of its own), the filter (its
 * drive, its own AD on CUT by ENV, the pitch by KTRK) and the low-pass gate (the AHD closing it, the echoes with it,
 * as fast as LPG says); PANIC's fade; then the reverb's send, VELNS's source (TM) and the pan into the mix. Kept
 * running ~1 s after its input fell silent (RES's line, the filter's ring) */
/* VELNS's gains for a block (0.7, the owner's: a textured wall of noise growing, not volumes jumping about -- after the
 * MS-20's AM: its VCA's exponential law). The modulator (the source timbre's sound) is low-passed by TONE and divided
 * by its own level, so its loudness is gone and its wave stays: the sound is moved at the modulator's rate, not by how
 * loud it is. It opens an exponential VCA, 2^(DEPTH x (m - 1)), the gain's spikes sharper and the sidebands more as it
 * grows; from 24 (of vel_depth's 64) noise (through TONE too: dark a rumble, open a hiss) takes the modulator over, to
 * 39 % at the top. Its level is the sound's: the in and out followed (~10 ms) and made up (x8 at most), so a deeper
 * DPTH is as loud, only rougher. 0.9.1 (the owner's: "radio static past half of DPTH, whatever TONE"): the depth is
 * vel_depth's, no further than 0.7's half way (past it the ring, the sound times the modulator's sign, and more of the
 * noise made the static: burnt). car: the sound (the gains' level), mod: the source, c: TONE's coefficient, dp: the
 * depth, 0..64; G: the gains, Q15 */
#define VEL_TOP 64                     /* the depth at DPTH 127: 0.7's DPTH 64 */
static inline int vel_depth(int dpth)  /* DPTH's curve: quick at first, easing into the top (0.9.1) */
{
    return (VEL_TOP * dpth * (254 - dpth)) / (127 * 127);
}
static uint32_t isqrt32(uint32_t x);
/* VELNS's ceiling (0.7: its limiter's gain jumped with the spikes): a soft clip, as it was clean to ~10/16 of 16/16's
 * 10/16 (VL_TOP), the spikes pressed into its knee -- density, not the volume moving */
#define VL_TOP 20480
static inline int32_t vel_clip(int32_t x, int32_t k)   /* k: its share, Q15 (DPTH's first quarter brings it in) */
{
    const int32_t y = (lim_soft(CLAMP(x, -81919, 81919) * 8 / 5) * 5) >> 3;
    return x + (int32_t)mul_sh(y - x, k, 15);
}
static void vel_gains(vel_t *s, const int32_t *car, const int32_t *mod, int32_t c, int dp, int32_t *G)
{
    const int32_t beta = dp * 1280 / 127;                         /* log2 Q8: 0 .. 2.5 octaves */
    const int32_t nzs = dp > 24 ? ((dp - 24) * 32767) / 103 : 0;  /* the noise's share of the modulator, Q15 */
    const int32_t inv = (int32_t)((1u << 30) / (uint32_t)(s->lv > 256 ? s->lv : 256));   /* 1 / the modulator's level */
    int32_t nk = (int32_t)((1u << 30) / (isqrt32((uint32_t)c << 15) | 1));               /* the noise's TONE made up */
    if (nk > 16 << 15) nk = 16 << 15;
    if (!s->mk) s->mk = 4096;
    int32_t mk1 = s->mk;
    if (s->eout > 64) { mk1 = ((s->ein < (1 << 19) ? s->ein : (1 << 19) - 1) << 12) / s->eout; mk1 = CLAMP(mk1, 4096, 8 << 12); }   /* (32-bit) */
    const int32_t mk0 = s->mk;
    s->mk = mk1;
    int32_t vm = s->vm, vn = s->vn, lv = s->lv;
    uint32_t nz = s->nz ? s->nz : 0x9E3779B9u, ein = 0, eout = 0;
    for (int i = 0; i < M2K_SUB; i++) {
        vm += (int32_t)mul_sh(mod[i] - vm, c, 15);
        const int32_t a = vm < 0 ? -vm : vm;
        lv += a > lv ? (a - lv) >> 3 : -((lv >> 11) + 1);         /* (up in ~8 samples, down in ~50 ms) */
        if (lv < 0) lv = 0;
        const int32_t mn = CLAMP((int32_t)mul_sh(vm, inv, 15), -32767, 32767);
        vn += (int32_t)mul_sh((int32_t)(noise_step(&nz) >> 16) - 32768 - vn, c, 15);
        const int32_t nv = CLAMP((int32_t)mul_sh(vn, nk, 15) * 3 / 4, -32767, 32767);
        const int32_t mx = mn + (int32_t)mul_sh(nv - mn, nzs, 15);
        const int32_t gi = (int32_t)(iexp2_q16((beta * (mx - 32767)) >> 15) >> 1);     /* Q15, 1 at the modulator's top */
        const int32_t x = car[i] < 0 ? -car[i] : car[i], y = (int32_t)mul_sh(x, gi, 15);
        ein += (uint32_t)x >> 4; eout += (uint32_t)y >> 4;
        G[i] = (int32_t)mul_sh(gi, mk0 + (((mk1 - mk0) * i) >> 4), 12);
    }
    s->vm = vm; s->vn = vn; s->lv = lv; s->nz = nz;
    s->ein += ((int32_t)ein - s->ein) >> 5;
    s->eout += ((int32_t)eout - s->eout) >> 5;
}

/* the insert (0.7, the owner's: the filter after every compressor and AM, the reverb after the filter): GLUE (with POS
 * BEFORE) and VELNS (always, 0.9.1) run in each timbre between the RES MACHINE and the filter, so the filter, the LPG
 * (closing the AM too) and the reverb's send come after them. GLUE is a gain, the same on the mix as on each timbre:
 * worked out once a block on the first core (ins_take) from the timbres' sum the block before, here each timbre takes
 * it. VELNS's modulator: the source timbre's own sound at the insert -- this timbre's this very sample, the other's a
 * block (0.36 ms) behind. Then SAT (0.9.1, the owner's: a simple saturation on one knob, for POS): the filter's DRIV's
 * soft clip, x1 .. x8 in, made up to about the level it had (x1/2.5 at the top) */
static void ins_block(int ti, int32_t *restrict M)
{
    brec_t *rc = &brec[bcur];
    const brec_t *pv = &brec[bcur ^ 1];
    m_cpy(rc->pre[ti], M, M2K_SUB * sizeof *M);
    trk_t *t = &trk[ti];
    if (rc->gon) {
        const uint32_t g0 = rc->gg0, g1 = rc->gg1;
        for (int i = 0; i < M2K_SUB; i++) M[i] = (int32_t)mul_sh(M[i], (int32_t)(g0 + (uint32_t)(((int32_t)(g1 - g0) * i) >> 4)), 16);
    }
    const uint8_t *g = rc->glob;
    const int vdp = rc->vdp[ti];
    if (!vdp) m_set(&t->vl, 0, sizeof t->vl);
    else {
        const int src = (g[G_VSRC] * VSRC_N) >> 7;         /* 0 A, 1 B, 2 C, 3 D, 4 A+B, 5 ALL (0.9.3: D) */
        int32_t mod[M2K_SUB], G[M2K_SUB];
        for (int i = 0; i < M2K_SUB; i++) {
            int32_t m = 0;
            for (int k = 0; k < M2K_TRACKS; k++) if (src < M2K_TRACKS ? src == k : src == M2K_TRACKS + 1 || k < 2) m += k == ti ? rc->pre[ti][i] : pv->pre[k][i];
            mod[i] = m;
        }
        vel_gains(&t->vl, M, mod, T_OP[g[G_VTON] & 127], vdp, G);
        const int32_t k = vdp >= 32 ? 32767 : vdp << 10;
        for (int i = 0; i < M2K_SUB; i++) M[i] = vel_clip((int32_t)mul_sh(M[i], G[i], 15), k);
    }
    /* SAT with the timbre's DPTH (0.9.2, the owner's: none at DPTH 0): in over DPTH's first part, as the clip's knee */
    const int32_t sat = vdp >= 32 ? g[G_VSAT] & 127 : ((g[G_VSAT] & 127) * vdp) >> 5;
    if (sat) {
        const int32_t dg = 256 + sat * 14, mk = (256 << 8) / (256 + sat * 3);
        for (int i = 0; i < M2K_SUB; i++) M[i] = (sat_soft((CLAMP(M[i], -131071, 131071) * dg) >> 8) * mk) >> 8;
    }
}

#define PT_TAIL 2756u                  /* blocks: 1 s */
#define PANIC_N 4134u                  /* PANIC's fade, blocks: 1.5 s */
/* the chain's loops, in RAM on the FM-1 (HOT_FN, m2k_core.c; chain_filter, chain_out):
 * RES's line, the filter with its drive, and the tail (the LPG, the fader, the pan and the sends) */
typedef struct { int32_t b8, dep, fb, lp, mix; uint32_t linc; } res_k_t;
HOT_FN void chain_res(trk_t *t, int16_t *ln, const res_k_t *k, int32_t *restrict M)
{
    const int32_t b8 = k->b8, dep = k->dep, fb = k->fb, lp = k->lp, mix = k->mix;
    const uint32_t linc = k->linc;
    uint32_t w = t->cw, cph = t->cph;
    int32_t m2 = t->cm2;
    for (int i = 0; i < M2K_SUB; i++) {
        const int32_t x = sat16(M[i]);
        uint32_t p = cph += linc;
        int32_t tri = (int32_t)((p ^ (uint32_t)((int32_t)p >> 31)) >> 15) - 32768;
        int32_t da = b8 + ((dep * tri) >> 11), db = b8 - ((dep * tri) >> 11);
        uint32_t ja = w - (uint32_t)(da >> 8), jb = w - (uint32_t)(db >> 8);
        int32_t fa = da & 255, fb2 = db & 255;
        int32_t a = (ln[ja & (CHO_LEN - 1)] * (256 - fa) + ln[(ja - 1) & (CHO_LEN - 1)] * fa) >> 8;
        int32_t c = (ln[jb & (CHO_LEN - 1)] * (256 - fb2) + ln[(jb - 1) & (CHO_LEN - 1)] * fb2) >> 8;
        ln[w & (CHO_LEN - 1)] = (int16_t)sat16(x + ((a * fb) >> 15));
        w++;
        m2 += ((((a + c) >> 1) - m2) * lp) >> 15;
        M[i] += (int32_t)mul_sh_h(m2, mix, 15);
    }
    t->cw = w; t->cph = cph; t->cm2 = m2;
}
HOT_FN void chain_filter(zsvf_t *f, int32_t drv, int32_t *restrict M)
{
    const int32_t dg = 256 + drv * 12, mk = (256 << 8) / (256 + drv * 5);
    for (int i = 0; i < M2K_SUB; i++) {
        int32_t m = M[i];
        if (drv) m = (sat_soft((m * dg) >> 8) * mk) >> 8;
        M[i] = zsvf_lp_h(f, CLAMP(m, -131071, 131071) << 8) >> 8;
    }
}
typedef struct { int32_t lg, gq, cq, pf, pg, lv, gl, gr, rg, rgc; } out_k_t;
HOT_FN void chain_out(trk_t *t, const out_k_t *k, int32_t *restrict M, int32_t *restrict L, int32_t *restrict R,
                      int32_t *restrict rs, int32_t *restrict tm)
{
    if (k->lg) {                                           /* LPG: its gain and a low-pass that closes with it */
        const int32_t gq = k->gq, cq = k->cq;
        int32_t l0 = t->lpl[0];
        for (int i = 0; i < M2K_SUB; i++) {
            l0 += (int32_t)mul_sh_h(M[i] - l0, cq, 15);
            M[i] = (int32_t)mul_sh_h(l0, gq, 15);
        }
        t->lpl[0] = l0;
    }
    if (k->pf) for (int i = 0; i < M2K_SUB; i++) M[i] = (int32_t)mul_sh_h(M[i], k->pg, 15);   /* PANIC's fade */
    const int32_t lv = k->lv, gl = k->gl, gr = k->gr, rg = k->rg, rgc = k->rgc;
    if (lv != 32767) for (int i = 0; i < M2K_SUB; i++) M[i] = (int32_t)mul_sh_h(M[i], lv, 15);
    for (int i = 0; i < M2K_SUB; i++) {                    /* the pan, the reverb's send, VELNS's source */
        const int32_t m = M[i];
        L[i] += (int32_t)mul_sh_h(m, gl, 15);
        R[i] += (int32_t)mul_sh_h(m, gr, 15);
        if (rg) rs[i] += (int32_t)mul_sh_h(m, rgc, 15);   /* (the send as the panned pair gave it: x0.707 of the mono) */
        tm[i] = m;
    }
}

static void post_block(int ti, const vh_t *h, int32_t *restrict M, int32_t *restrict L, int32_t *restrict R,
                       int32_t *restrict rs, int32_t *restrict tm)
{
    trk_t *t = &trk[ti];
    if (t->fstage == 1) {                                  /* FILT 2/2's AD: a straight rise, a fall in dB */
        uint32_t a = t->fenv + T_AATK_INC[t->eff[P_FATK]];
        if (a >= (1u << 30) || a < t->fenv) { a = 1u << 30; t->fstage = 2; }
        t->fenv = a;
    } else if (t->fstage == 2) {
        t->fenv = mulu_hi(t->fenv, tq_u32(T_ADEC_COEF, P8(t, P_FDEC)), 31);
        if (t->fenv < (1u << 15)) { t->fenv = 0; t->fstage = 0; }
    }
    const int32_t lg = P7(t, P_LPG);
    {   /* LPG's opening: up with the AHD at once, down after it at LPG's pace (1: ~60 s, 50: ~1 s, 127: ~3 ms) */
        const int32_t a = h->a15;
        if (!lg) t->lpg = 32768;
        else if (a >= t->lpg) t->lpg = a;
        else {
            const int32_t c20 = (int32_t)(((iexp2_q16(lg * 3661 / 127) >> 16) * 406u) >> 6);   /* Q20 a block */
            int32_t st = (int32_t)mul_sh(t->lpg - a, c20, 20);
            t->lpg -= st > 0 ? st : 1;
        }
    }
    int in = 0;
    for (int i = 0; i < M2K_SUB; i++) in |= M[i];
    if (in) t->ptail = PT_TAIL;
    else if (t->ptail) t->ptail--;
    else {                                                 /* silent, its tails out: nothing to run */
        m_set(tm, 0, M2K_SUB * sizeof *tm);
        m_set(brec[bcur].pre[ti], 0, sizeof brec[bcur].pre[ti]);
        return;
    }
    const int32_t mix = tq_u16(T_SEND, P8(t, P_CMIX)) >> 1;   /* RES: a send (0.9.1, the owner's: ENV 2/4's third, for the
                                                            * glide), Q15 -- the dry kept whole, as VERB's and TIME's */
    if (mix) {                                             /* (MONO2K's FX-CHORUS, its input the timbre itself; its two
                                                            * taps' mean, the width (WID) gone with the stereo) */
        int16_t *ln = cho_mem[ti];
        int32_t b8 = 22 << 8, bm = 22;                     /* (DEL burnt at its shortest, 0.9.3, the owner's: RES one page;
                                                            * its byte kept, unheard) */
        int32_t d8 = P8(t, P_CDEP), dv = d8 >> 8, dep = ((dv * bm) >> 7) << 4;           /* Q4 samples */
        if (d8 & 255) dep += ((((dv + 1) * bm >> 7) - (dv * bm >> 7)) * (d8 & 255)) >> 4;
        uint32_t linc = tq_u32(T_CHO_INC, P8(t, P_CSPD));
        int32_t fb = (PB8(t, P_CFB) * 58) >> 5;                                          /* Q15 of +-0.9 */
        int32_t l8 = P8(t, P_CLP), lp = T_FMLP[64 + ((l8 >> 8) >> 1)];
        if (l8 & 255) lp += ((T_FMLP[64 + (((l8 >> 8) + 1) >> 1)] - lp) * (l8 & 255)) >> 8;
        const res_k_t rk = {b8, dep, fb, lp, mix, linc};
        HOT(chain_res)(t, ln, &rk, M);
    }
    ins_block(ti, M);                                      /* GLUE and VELNS before the filter (POS BEFORE) */
    {   /* the filter (ZDF two-pole): its cutoff an eighth of a semitone a step over MIDI note 0 up to ~18 kHz,
         * its own AD opening it by up to 6 octaves (ENV), the note's pitch on it by KTRK; RES from no peak to a ringing
         * one; DRIV into it through a soft clip (x1 .. x7, made up). Open and flat at its defaults: skipped */
        const int32_t fs = t->eff[P_FENV], fe = fs <= 127 ? fs : 127 - fs;   /* (ENV both ways: m2k.h's P_FENV) */
        const int32_t cut = P8(t, P_FCUT), res = P7(t, P_FRES), kt = P7(t, P_FKTR), drv = P7(t, P_FDRV);
        if (cut < 127 * 256 || res || fe || drv) {
            int32_t pos = (cut * F_TOP / (127 * 256)) * 256;
            pos += (((((int32_t)(t->fenv >> 15) * fe) >> 7) * 576) >> 15) * 256;   /* (fe < 0: down) */
            pos += ((h->pitch - 60 * 64) * kt / 127) * 32;
            zsvf_set(&t->flt, fg_at(T_FG, pos), (uint32_t)(33554432 - res * 257000));
            HOT(chain_filter)(&t->flt, drv, M);
        } else t->flt.s1 = t->flt.s2 = 0;
    }
    const int32_t gq = t->lpg > 32767 ? 32767 : t->lpg, cq = 1200 + ((gq * 31500) >> 15);   /* (LPG's gain, its LP) */
    if (lg) t->loop = (int32_t)mul_sh(t->loop, gq, 15);   /* (the echoes SPIGA hears, its TINT FM and AINT AM: closed too) */
    int32_t pg = 0;
    const int pf = t->pfade != 0;
    if (pf) {                                              /* PANIC: down over 1.5 s, its square (a fade heard evenly) */
        const int32_t f = (int32_t)(((uint32_t)t->pfade << 15) / PANIC_N);
        pg = (f * f) >> 15;                                /* (on M in chain_out, after the LPG) */
        if (t->pfade > 2) t->pfade--;
        else if (t->pfade == 2) {                          /* the fade's end: the note and the echoes cut, as PANIC was, */
            t->pcut = 1;                                   /* (the note: by the first core, panic_cuts) */
            if (!t->dsleep && !t->dcut) t->dcut = PARK_N + 1;
            m_set(cho_mem[ti], 0, sizeof cho_mem[ti]);
            t->pfade = 1;                                  /* and held silent (g 0) till they are gone: no step back up */
        } else if (!t->sounding && (t->dsleep || t->dcut)) { t->pfade = 0; t->ptail = 0; }
    }
    const int32_t pan = (int32_t)TRK_PAN[ti] << 8;
    const int32_t lv = T_VOL[127];   /* (the fader burnt, 0.9.3, the owner's: MIX turns ENV's VOL; a pattern's old fader
                                      * folded into VOL as it is read, pat_lvl_fold) */
    const int32_t gl = tq_u16(T_PAN, pan), gr = tq_u16(T_PAN, 127 * 256 - pan), rg = h->rsg, rgc = (rg * 23170) >> 16;
    const out_k_t ok = {lg, gq, cq, pf, pg, lv, gl, gr, rg, rgc};
    HOT(chain_out)(t, &ok, M, L, R, rs, tm);   /* the LPG, PANIC's fade, the fader, the pan and the sends */
}

/* ------------------------------------------------------------------------------------------------ the bus */

/* the reverb's four lines at their whole size (22 kHz: 31 .. 47 ms, primes) and its two input diffusers, all in one
 * ring with one write place: each sits its longest (and the sample read past it) behind the next, so none reaches
 * another's, and none needs a wrap of its own */
static const uint16_t RV_LEN[4] = {683, 797, 907, 1031}, RD_LEN[2] = {149, 211};
/* 0.3 (the owner's: "more space"): the lines up to three times their size (SIZE), and a pre-delay of up to 250 ms
 * (PRE) after the diffusers' place in the ring */
#define RV_XL 3
#define RV_PRE_MAX 5512u
#define RV_N 16384u
static const uint16_t RV_AT[7] = {2051, 2051 + 2393, 2051 + 2393 + 2723, 2051 + 2393 + 2723 + 3095,
                                  10262 + 151, 10262 + 151 + 213, 10262 + 151 + 213 + RV_PRE_MAX + 2};   /* (16140) */
static int16_t rv_buf[RV_N] POOL;
static const int8_t ADPCM_IDX[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

static struct {
    /* reverb */
    uint32_t rw;                       /* the ring's write place */
    int32_t rlp[4], rlr[4];            /* the lines' damping and its remainders */
    int32_t rq[4], rdq[2], rrq[2];     /* the lines', the diffusers' and the swing's remainders */
    int32_t rbw, rbr;                  /* the input's top, and its remainder */
    int32_t rgo;                       /* its level out, Q12: T_RV_GO's, glided */
    uint32_t sh_ph;                    /* (rv_run's octave grain, its share 0 since PERFORM went: kept for rv_run) */
    int32_t sh_hp;
    int32_t rv_l, rv_r;                /* the last output, for the half-rate's in-between */
    uint32_t rsz;                      /* the room's size now, Q12 (it glides to DCAY's) */
    uint32_t rmph;                     /* the swing's phase */
    uint8_t rv_v, rv_d, rsleep;        /* DCAY and DAMP the coefficients were worked out for, rv_s the room */
    uint32_t rv_s;
    int32_t rgh, ra;                   /* the lines' gain / 2 and damping, Q15 */
    int32_t rfade;                     /* turned off: the tail's way out, Q15 */
    uint32_t rquiet;                   /* half-rate samples with nothing in and the lines within a step */
    /* adpcm */
    int32_t ad_pred[2], ad_idx[2], ad_hold[2];
    uint16_t ad_acc;                   /* Q8 samples since the 4-bit sample was taken */
    /* drive: its gain now (Q8), gliding to the control's */
    int32_t dv;
    uint8_t cut;                       /* PANIC again: the reverb emptied, at the bus's next block */
    int32_t gx;                        /* GLUE's share before the reverb (Q15): POS crossfades it, ~20 ms (0.5, the owner's:
                                        * no jump) */
    uint8_t xinit;
} bus;

static inline int32_t adpcm_step(int c, int32_t x)
{
    int32_t step = T_ADPCM_STEP[bus.ad_idx[c]], diff = x - bus.ad_pred[c];
    int code = 0;
    if (diff < 0) { code = 8; diff = -diff; }
    int32_t delta = step >> 3;
    if (diff >= step) { code |= 4; diff -= step; delta += step; }
    step >>= 1;
    if (diff >= step) { code |= 2; diff -= step; delta += step; }
    step >>= 1;
    if (diff >= step) { code |= 1; delta += step; }
    bus.ad_pred[c] = sat16(bus.ad_pred[c] + ((code & 8) ? -delta : delta));
    bus.ad_idx[c] = CLAMP(bus.ad_idx[c] + ADPCM_IDX[code & 7], 0, 88);
    return bus.ad_pred[c];
}

static uint32_t isqrt32(uint32_t x)
{
    uint32_t r = 0, b = 1u << 30;
    while (b > x) b >>= 2;
    while (b) { if (x >= r + b) { x -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}

/* 2^(-e / 65536), Q16: T_EXP2F's 1/256 octaves read between (a long tail's gain a line a pass wants the finer steps) */
static uint32_t exp2neg(uint32_t e)
{
    uint32_t n = e >> 16, g = 65536u - (e & 0xFFFFu);           /* 2^-e = 2^(g / 65536) / 2^(n + 1) */
    if (n > 15) return 0;
    if (g == 65536u) return 65536u >> n;
    uint32_t i = g >> 8, r = g & 255u, a = T_EXP2F[i], b = i < 255 ? T_EXP2F[i + 1] : 131072u;
    return (a + (((b - a) * r) >> 8)) >> (n + 1);
}

/* the reverb's coefficients for DCAY v, DAMP d, the room as it stands, at the lines' mean length (the matrix shares
 * every pass out among them): their gain g for the RT60, and their damping, a one-pole whose loss at the top gives the
 * top DAMP's share a of the bottom's RT60 (there the loop wants g^(1/a): the pole's r = g^(1/a - 1) = (1 - b) /
 * (1 + b)) */
#define RV_MEAN 855                    /* (683 + 797 + 907 + 1031) / 4 */
static void rv_coef(int v, int d)
{
    /* (0.3: the loss a pass as DCAY's own room has it: a larger room (SIZE) passes fewer times a second and rings
     * longer, a smaller one shorter -- the RT60 x SIZE's share, as a real room) */
    int32_t len = (int32_t)((RV_MEAN * ((uint32_t)T_RV_SZ[v] << 4)) >> 4);              /* Q8 samples */
    uint32_t e = (uint32_t)mul_sh((int32_t)T_RV_K[v], len, 16);                       /* Q16 octaves, < 2^16 */
    bus.rgh = (int32_t)(exp2neg(e) >> 2);
    uint32_t r = exp2neg((e * T_RV_DA[d]) >> 8);                                      /* 1/a - 1 Q8: < 2^28 */
    uint32_t bq = ((65536u - r) << 15) / (65536u + r);
    bus.ra = 32767 - (int32_t)(bq > 31000u ? 31000u : bq);
    bus.rv_v = (uint8_t)v;
    bus.rv_d = (uint8_t)d;
    bus.rv_s = bus.rsz;
}

static void rv_clear(void)
{
    m_set(rv_buf, 0, sizeof rv_buf);
    m_set(bus.rlp, 0, sizeof bus.rlp);
    m_set(bus.rlr, 0, sizeof bus.rlr);
    m_set(bus.rq, 0, sizeof bus.rq);
    bus.rdq[0] = bus.rdq[1] = bus.rrq[0] = bus.rrq[1] = 0;
    bus.rbw = bus.rbr = bus.rv_l = bus.rv_r = 0;
    bus.rquiet = 0;
}

/* a block of the reverb in three passes (each with few enough values live to stay in registers): the input through
 * its top and the diffusers; the lines; out into the mix. Specialised for a room settled (each line's read whole
 * samples behind its write: a read between two dulls the top every pass) or gliding (between them) */
/* SHIMMER (PERFORM): the bus thrown into the reverb at DCAY 92 (7 s) and DAMP 24 (its top a little sooner), the
 * longest line read back an octave up (three Hann grains of 44 ms at twice the speed, its last 1033 samples) into
 * every line's input: each pass round an octave more, as it dies */
#define SH_G 960u
#define SH_V 92
#define SH_D 24
#define SH_FB 3277                     /* the octave's share back in, Q15 (0.1: 0.35 ran away, the loop over unity) */
static inline __attribute__((always_inline)) void rv_run(const int32_t *rsend, int32_t *L, int32_t *R, int v,
                                                         int damp, int32_t fade, int32_t rs_, int32_t rc_, int glide,
                                                         int32_t shim, uint32_t pre, int32_t dco, int32_t wid)
{
    int32_t xin[M2K_SUB / 2], ol[M2K_SUB / 2], orr[M2K_SUB / 2];
    int16_t *b = rv_buf;
    const uint32_t M = RV_N - 1;
    uint32_t w0 = bus.rw;
    {
        int32_t gi = T_RV_GI[v], bw = T_RV_BW[damp], rbw = bus.rbw, rbr = bus.rbr, dq0 = bus.rdq[0], dq1 = bus.rdq[1];
        uint32_t w = w0;
        for (int k = 0; k < M2K_SUB / 2; k++, w++) {
            int32_t x = (((rsend[2 * k] + rsend[2 * k + 1]) >> 3) * gi) >> 15;   /* (six tracks' sends at most: < 2^16) */
            if (bw < 32767) {                             /* the input's top, its remainder carried */
                int32_t q = (x - rbw) * bw + rbr;
                rbw += q >> 15;
                rbr = q & 32767;
                x = rbw;
            }
            b[(RV_AT[6] + w) & M] = (int16_t)sat16(x);    /* PRE: the room heard that much later */
            x = b[(RV_AT[6] - pre + w) & M];
            /* two allpasses smear the attack */
            int32_t d = b[(RV_AT[4] - RD_LEN[0] + w) & M], p = d * dco + dq0, u = sat16(x + (p >> 15));
            dq0 = p & 32767;
            b[(RV_AT[4] + w) & M] = (int16_t)u;
            x = d - ((u * dco + 16384) >> 15);
            d = b[(RV_AT[5] - RD_LEN[1] + w) & M]; p = d * dco + dq1; u = sat16(x + (p >> 15));
            dq1 = p & 32767;
            b[(RV_AT[5] + w) & M] = (int16_t)u;
            xin[k] = d - ((u * dco + 16384) >> 15);
        }
        bus.rbw = rbw; bus.rbr = rbr; bus.rdq[0] = dq0; bus.rdq[1] = dq1;
    }
    {
        uint32_t rd[4];
        int32_t fr[4];
        for (int c = 0; c < 4; c++) {
            int32_t d = (int32_t)((RV_LEN[c] * bus.rsz) >> 4);                   /* Q8 */
            if (!glide) d = (d + 128) & ~255;
            rd[c] = RV_AT[c] - (uint32_t)(d >> 8);
            fr[c] = d & 255;
        }
        int32_t a = bus.ra, h = bus.rgh;
        int32_t lp0 = bus.rlp[0], lp1 = bus.rlp[1], lp2 = bus.rlp[2], lp3 = bus.rlp[3];
        int32_t lr0 = bus.rlr[0], lr1 = bus.rlr[1], lr2 = bus.rlr[2], lr3 = bus.rlr[3];
        int32_t q0 = bus.rq[0], q1 = bus.rq[1], q2 = bus.rq[2], q3 = bus.rq[3], rr0 = bus.rrq[0], rr1 = bus.rrq[1];
        uint32_t sph = bus.sh_ph;
        int32_t shp = bus.sh_hp;
        uint32_t w = w0;
#define RV_RD(c) (glide ? b[(rd[c] + w) & M] + (((b[(rd[c] + w - 1) & M] - b[(rd[c] + w) & M]) * fr[c] + 128) >> 8) \
                        : b[(rd[c] + w) & M])
#define RV_LP(s, lp, lr) do { int32_t q_ = ((s) - lp) * a + lr; lp += q_ >> 15; lr = q_ & 32767; } while (0)
        for (int k = 0; k < M2K_SUB / 2; k++, w++) {
            int32_t s0 = RV_RD(0), s1 = RV_RD(1), s2 = RV_RD(2), s3 = RV_RD(3);
            RV_LP(s0, lp0, lr0);                          /* (|s - lp| < 2^16) */
            RV_LP(s1, lp1, lr1);
            RV_LP(s2, lp2, lr2);
            RV_LP(s3, lp3, lr3);
            /* (the angle under 0.2 rad: each sum under 2^31) */
            int32_t p1 = rc_ * lp1 - rs_ * lp3 + rr0, p3 = rs_ * lp1 + rc_ * lp3 + rr1;
            rr0 = p1 & 32767;
            rr1 = p3 & 32767;
            int32_t y1 = p1 >> 15, y3 = p3 >> 15;
            int32_t s01 = lp0 + y1, d01 = lp0 - y1, s23 = lp2 + y3, d23 = lp2 - y3;
            /* the matrix's rows (< 2^17) by the gain / 2 (under 2^14), each with its remainder */
            int32_t f0 = (s01 + s23) * h + q0, f1 = (d01 + d23) * h + q1, f2 = (s01 - s23) * h + q2, f3 = (d01 - d23) * h + q3;
            q0 = f0 & 32767; q1 = f1 & 32767; q2 = f2 & 32767; q3 = f3 & 32767;
            int32_t x = xin[k];
            if (shim) {                                   /* SHIMMER: the longest line an octave up, back in */
                int32_t s = 0;
                for (uint32_t t = 0; t < 3; t++) {
                    uint32_t ph = sph + t * (SH_G / 3), j = RV_AT[3] + w - 1 - 3 - SH_G + ph;
                    if (ph >= SH_G) ph -= SH_G, j -= SH_G;
                    int32_t sn = sinp(ph * (0x80000000u / SH_G)), wn = (sn * sn) >> 15;
                    s += (((b[(j - 1) & M] + 2 * b[j & M] + b[(j + 1) & M]) >> 2) * wn) >> 15;   /* ([1 2 1]: no fold) */
                }
                sph = sph + 1 >= SH_G ? 0 : sph + 1;
                /* a high-pass at 240 Hz first: an octave of the bass's, the taps agreeing, would feed the lines back
                 * more than they lose a pass (DC's stays DC) and grow without end */
                shp += ((s - shp) * 2190) >> 15;
                x += ((s - shp) * shim) >> 15;            /* (|s| < 1.5 x 2^15) */
            }
            b[(RV_AT[0] + w) & M] = (int16_t)sat16(x + (f0 >> 15));
            b[(RV_AT[1] + w) & M] = (int16_t)sat16((f1 >> 15) - x);
            b[(RV_AT[2] + w) & M] = (int16_t)sat16(x + (f2 >> 15));
            b[(RV_AT[3] + w) & M] = (int16_t)sat16((f3 >> 15) - x);
            /* out before the damping: each pass darker than the last, the first as it came in */
            ol[k] = s0 + s2;
            orr[k] = -s1 - s3;
        }
#undef RV_RD
#undef RV_LP
        bus.rw = w;
        bus.rlp[0] = lp0; bus.rlp[1] = lp1; bus.rlp[2] = lp2; bus.rlp[3] = lp3;
        bus.rlr[0] = lr0; bus.rlr[1] = lr1; bus.rlr[2] = lr2; bus.rlr[3] = lr3;
        bus.rq[0] = q0; bus.rq[1] = q1; bus.rq[2] = q2; bus.rq[3] = q3;
        bus.rrq[0] = rr0; bus.rrq[1] = rr1;
        bus.sh_ph = sph;
        bus.sh_hp = shp;
    }
    {
        int32_t go = bus.rgo, pl = bus.rv_l, pr = bus.rv_r;     /* (T_RV_GO[v], glided) */
        go = (go * 23) >> 4;                              /* 0.3: +3 dB out (the owner's: it sounded thin) */
        {   /* SIZE: a larger room as loud as DCAY's own (its passes' energy spread over longer lines: up by the square
             * root of how much larger) */
            const uint32_t base = (uint32_t)T_RV_SZ[v] << 4, r12 = (bus.rsz << 12) / (base ? base : 1);
            const int32_t comp = (int32_t)isqrt32(r12 << 12);                       /* Q12 */
            go = (go * (comp > 10240 ? 10240 : comp)) >> 12;
        }
        if (fade < 32767) go = (go * fade) >> 15;         /* (go < 2^15) */
        for (int k = 0; k < M2K_SUB / 2; k++) {
            const int32_t mid = (ol[k] + orr[k]) >> 1, side = (((ol[k] - orr[k]) >> 1) * wid) >> 6;   /* WDTH: 64 as it was */
            int32_t l = ((mid + side) * go) >> 12, r = ((mid - side) * go) >> 12;   /* (|ol| < 2^16) */
            L[2 * k] += (pl + l) >> 1; R[2 * k] += (pr + r) >> 1;            /* the half rate's in-between */
            L[2 * k + 1] += l; R[2 * k + 1] += r;
            pl = l;
            pr = r;
        }
        bus.rv_l = pl; bus.rv_r = pr;
    }
}

/* the reverb at half rate: four lines through a Hadamard matrix (each feeds all: dense soon, smooth long), damped,
 * two of them turned into each other by a swaying angle. Every recursive product carries its remainder (a tail
 * decays at its rate to the last step, not faster, and holds no DC); once the input and the lines stay within a step
 * for a whole pass it empties and sleeps. Turned to 0 its tail fades in 6 ms */
static uint8_t rv_hush;               /* the fork: the panic's second press (SEQ + 10) -- the tail faded as if turned to 0 */
static void reverb_block(int verb, int damp, const uint8_t *g, const int32_t *rsend, int32_t *L, int32_t *R)
{
    int v = verb ? verb : bus.rv_v;
    if (!v) { rv_hush = 0; return; }
    if (rv_hush) verb = 0;             /* (the fork's: faded out below, emptied, then as ever) */
    int in = 0;
    for (int i = 0; i < M2K_SUB; i++) in |= rsend[i];
    if (bus.rsleep && !in && verb == bus.rv_v) return;
    bus.rsleep = 0;
    uint32_t tgt = (uint32_t)T_RV_SZ[v] << 4;            /* the room, Q12: it glides a 4096th a block (0.3 .. 1 in 1 s) */
    tgt = (tgt * (2048u + g[G_RSIZ] * 80u)) >> 12;       /* SIZE: x0.5 .. x3 (RV_XL) of DCAY's */
    if (tgt > (RV_XL << 12)) tgt = RV_XL << 12;
    int from_off = !bus.rv_v;
    if (from_off) bus.rsz = tgt;
    else if (verb && bus.rsz != tgt) bus.rsz += bus.rsz < tgt ? 1 : (uint32_t)-1;
    if (v != bus.rv_v || damp != bus.rv_d || bus.rsz != bus.rv_s) rv_coef(v, damp);
    /* its level out glides an eighth of the way a block to DCAY's (SHIMMER's DCAY and back: no jump in a tail) */
    {
        int32_t got = T_RV_GO[v], d = got - bus.rgo;
        bus.rgo = from_off || (d > -16 && d < 16) ? got : bus.rgo + d / 8;
    }
    int32_t fade = verb ? 32767 : bus.rfade;
    if (!verb) {
        bus.rfade -= rv_hush ? 8 : 2048;  /* (PANIC's: over 1.5 s, the owner's; turned to 0: 6 ms) */
        if (bus.rfade <= 0) { rv_clear(); bus.rv_v = 0; rv_hush = 0; return; }   /* the lines start empty next time */
    } else bus.rfade = 32767;
    /* the swing: lines 2 and 4 turned into each other by a small angle swaying at 0.7 Hz (energy kept, no line's
     * gain moves: a long tail's modes smeared instead of ringing) */
    bus.rmph += 1090862u;
    uint32_t ang = (uint32_t)((sinp(bus.rmph) * (int32_t)T_RV_MD[v] / 64) * (int32_t)g[G_RMOD]);   /* MOD: 64 as it was */
    const uint32_t pre = (g[G_RPRE] * RV_PRE_MAX) / 127u;
    const int32_t dco = 6000 + g[G_RDIF] * 150, wid = g[G_RWID];
    if (bus.rsz == tgt) rv_run(rsend, L, R, v, damp, fade, sinp(ang), sinp(ang + 0x40000000u), 0, 0, pre, dco, wid);
    else rv_run(rsend, L, R, v, damp, fade, sinp(ang), sinp(ang + 0x40000000u), 1, 0, pre, dco, wid);
    int32_t big = 0;
    for (int c = 0; c < 4; c++) big |= bus.rlp[c] > 1 || bus.rlp[c] < -1;
    /* quiet: nothing in, the lines within a step, a whole pass of the longest */
    bus.rquiet = in || big ? 0 : bus.rquiet + M2K_SUB / 2;   /* (the lines looked at once a block) */
    if (bus.rquiet > RV_LEN[3] * RV_XL + RV_PRE_MAX + 2u && verb) { rv_clear(); bus.rsleep = 1; }   /* (the longest line at
                                                                         * its largest, and PRE) */
}

/* the fork: GLUE (FX > GLUE), a compressor on the bus (the owner's, after mono8t's master: the mix pumping into one
 * dense texture). Its controls are three of the pattern's bytes MONO2K left unheard in 1.5: GLUE G_GAMT (0 off: none
 * of it runs), MIX G_GMIX (its share, wet), POS G_GPOS (below 64 after the reverb, the tail pumping too; from 64
 * before it, the dry mix alone). Feed-forward on the block's stereo peak, followed in log2 (DYNMX's way): an attack
 * of ~1 ms, a release of ~120 ms; GLUE sets the threshold (down 24 dB from GL_REF) and the ratio (2:1 .. 8:1)
 * together, made up by its own reduction followed over ~1.5 s (x1.0: as loud on as off, the dynamics squeezed). The gain
 * moves down at once and ramps up over the block. One log2 and one 2^x a block, a multiply a sample: on the second
 * core with the bus */
#ifndef GL_REF
#define GL_REF (14 * 256)              /* log2 Q8 of the bus's level GLUE counts down from (tuned on bank A) */
#endif
#define GL_ATK 9830                    /* Q15 a block (0.36 ms): ~1 ms */
#define GL_REL 99                      /* ~120 ms */
#define GL_MK 8                        /* the make-up's follower, Q15 a block: ~1.5 s */
typedef struct { int32_t env, g, gr, mk; } glue_t;   /* the follower (log2 Q8), the gain (Q16), its reduction (log2 Q8,
                                                     * the screen's), the make-up (log2 Q16) */
static glue_t glue, glue_pre;          /* after the reverb (the bus's), before the filter (the insert's, 0.7) */
/* a block's peak into the gain: the block's last and this one's (Q16), down at once, up across it */
static void glue_gain(glue_t *s, uint32_t pk, int amt, uint32_t *g0p, uint32_t *g1p)
{
    const int32_t lv = ilog2_q8(pk);
    if (!s->env) s->env = lv;
    s->env += ((lv - s->env) * (lv > s->env ? GL_ATK : GL_REL)) >> 15;
    const int32_t thr = GL_REF - (amt * 1020) / 127;       /* 24 dB: 4 octaves of log2 */
    const int32_t sl = 128 + (amt * 96) / 127;            /* 1 - 1 / ratio, Q8: 2:1 .. 8:1 */
    const int32_t over = s->env - thr, red = over > 0 ? (over * sl) >> 8 : 0;
    s->gr = red;
    s->mk += (((red << 8) - s->mk) * GL_MK) >> 15;
    const int32_t gl = -red + (s->mk >> 8);             /* made up by the reduction on average, x1.0 (the owner's: ON and
                                                         * OFF as loud; had a quarter more) -- the
                                                             * loud parts, squeezed most, are what is heard */
    uint32_t g1 = iexp2_q16(gl), g0 = s->g ? (uint32_t)s->g : g1;
    if (g1 < g0) g0 = g1;
    s->g = (int32_t)g1;
    *g0p = g0; *g1p = g1;
}
static void glue_block(int32_t *L, int32_t *R, int amt, int mix)
{
    uint32_t pk = 1, g0, g1;
    for (int i = 0; i < M2K_SUB; i++) {
        uint32_t a = (uint32_t)(L[i] < 0 ? -L[i] : L[i]), c = (uint32_t)(R[i] < 0 ? -R[i] : R[i]);
        if (a > pk) pk = a;
        if (c > pk) pk = c;
    }
    glue_gain(&glue, pk, amt, &g0, &g1);
    const int32_t w = (mix * 32767) / 127;
    for (int i = 0; i < M2K_SUB; i++) {
        int32_t g = (int32_t)(g0 + (uint32_t)mul_sh((int32_t)(g1 - g0), i, 4));
        int32_t yl = (int32_t)mul_sh(L[i], g, 16), yr = (int32_t)mul_sh(R[i], g, 16);
        L[i] += (int32_t)mul_sh(yl - L[i], w, 15);
        R[i] += (int32_t)mul_sh(yr - R[i], w, 15);
    }
}

/* GLO MIX's MSTR (0.9.1, the owner's: the whole quieter or louder, before MASTER): its knob's value 96 + the stored
 * (an old store's 0: 96, 0 dB), 6 dB a 32 steps: -18 dB at 1, +5.8 at 127, 0 silence; Q16 */
static int32_t matt_q16(uint8_t u)
{
    const int v = (u + 96) & 127;
    return v ? (int32_t)iexp2_q16((v - 96) * 8) : 0;
}
static void bus_block(brec_t *b, int16_t *out)
{
    if (bus.cut) { rv_clear(); bus.cut = 0; }
    int32_t *L = b->L, *R = b->R;
    const uint8_t *g = b->glob;
    /* silence in, the reverb asleep, GLUE and the crunch empty, the drive settled: silence out, nothing run (0.9.1,
     * the owner's: the first core at 23 % with nothing sounding) */
    {
        int32_t in = 0;
        for (int i = 0; i < M2K_SUB; i++) in |= L[i] | R[i] | b->rs[i];
        const int v = g[G_VERB] ? g[G_VERB] : bus.rv_v;
        if (!in && (!v || (bus.rsleep && g[G_VERB] == bus.rv_v)) && !glue.env && (!g[G_ADPC] || (!bus.ad_hold[0] && !bus.ad_hold[1]))
            && bus.dv == T_DRIV[g[G_DRIV]]) {
            m_set(out, 0, 2 * M2K_SUB * sizeof *out);
            return;
        }
    }
    /* GLUE with POS AFTER: on the bus after the reverb; BEFORE: in each timbre before its filter (the insert,
     * ins_block); while POS crossfades, at its shares in both. VELNS: always in the insert (0.9.1) */
    const int gamt = g[G_GAMT] & 127, gm_post = (g[G_GMIX] & 127) - (((g[G_GMIX] & 127) * b->gx) >> 15);
    if (!gamt) glue.env = glue.g = glue.gr = glue.mk = 0;
    reverb_block(g[G_VERB], g[G_DAMP], g, b->rs, L, R);
    if (gamt && b->gx < 32767) glue_block(L, R, gamt, gm_post);
    /* the 4-bit crunch, its rate falling to a third at the top */
    int adpc = g[G_ADPC];
    int32_t ad_mix = adpc * 2 > 127 ? 127 : adpc * 2, ad_div = T_ADPC_DIV[adpc];
    /* the drive: the control's gain, gliding a step a block to it (no zipper) */
    int32_t drv0 = T_DRIV[g[G_DRIV]];
    if (!bus.dv) bus.dv = drv0;
    int32_t dvp = bus.dv;
    { int32_t d = drv0 - bus.dv; bus.dv += d > 24 ? 24 : d < -24 ? -24 : d; }
    const int32_t drv = bus.dv, mvol = T_MVOL[b->mvol], mt = matt_q16(b->matt);   /* (GLO MIX's MSTR before MASTER) */
    for (int i = 0; i < M2K_SUB; i++) {
        int32_t l = L[i], r = R[i];
        if (ad_mix) {
            bus.ad_acc += 256;
            if (bus.ad_acc >= ad_div) {
                bus.ad_acc -= (uint16_t)ad_div;
                bus.ad_hold[0] = adpcm_step(0, sat16(l));
                bus.ad_hold[1] = adpcm_step(1, sat16(r));
            }
            l += ((bus.ad_hold[0] - l) * ad_mix) >> 7;
            r += ((bus.ad_hold[1] - r) * ad_mix) >> 7;
        }
        if (mt != 65536) { l = (int32_t)mul_sh(l, mt, 16); r = (int32_t)mul_sh(r, mt, 16); }
        int32_t dri = dvp == drv ? drv : dvp + (((drv - dvp) * (i + 1)) >> 4);
        uint64_t lr = mul2_q15(mvol, (l * dri) >> 8, (r * dri) >> 8);
        out[2 * i] = (int16_t)lim_soft((int32_t)lr);
        out[2 * i + 1] = (int16_t)lim_soft((int32_t)(lr >> 32));
    }
}

/* ------------------------------------------------------------------------------------------- the render */

static void seq_block(void);
static int seq_running(void);
static void mx_gates_out(void);

/* the bus a block behind (1.6.1, the owner's: their FM-1's first core had no room): block n's tracks sum into its
 * record (brec), and block n - 1's bus plays from the record before, on the second core beside block n's tracks (on
 * one core, before them), so the sound comes out a block (16 samples, 0.36 ms) later and otherwise as it was. What the
 * bus reads of the sequencer's block goes into the record as the block runs (its tempo, its step for the grid, the
 * pattern's controls, the master, running or not), and DUB's line (a borrowed track's delay, the bus feeding it and fed
 * by it) runs on the bus's side, its track's send and settings recorded. A PERFORM key pressed between two renders
 * reaches the bus a block early (the bus of the block before plays it): the owner's accepted edge */
/* the insert's gains for the block (ins_block), on the first core before the tracks, from the block before (pv: its
 * timbres finished): GLUE's POS crossfade (~20 ms, 55 blocks, 0.5), its gain from the timbres' summed peak there, MIX
 * in it (the dry and the squeezed are one gain); VELNS's depth on its curve */
static void ins_take(brec_t *rc, const brec_t *pv)
{
    const uint8_t *g = rc->glob;
    const int gpre = g[G_GPOS] >= 64, gamt = g[G_GAMT] & 127;
    if (!bus.xinit) { bus.gx = gpre ? 32767 : 0; bus.xinit = 1; }
    { const int32_t tg = gpre ? 32767 : 0, st = 600;
      bus.gx += bus.gx < tg ? (tg - bus.gx < st ? tg - bus.gx : st) : -(bus.gx - tg < st ? bus.gx - tg : st); }
    rc->gx = bus.gx;
    const int gm = ((g[G_GMIX] & 127) * bus.gx) >> 15;
    for (int t = 0; t < M2K_TRACKS; t++) rc->vdp[t] = (uint8_t)vel_depth(g[G_VDP1 + t] & 127);
    rc->gon = (uint8_t)(gamt && bus.gx);
    if (!gamt || !bus.gx) glue_pre.env = glue_pre.g = glue_pre.gr = glue_pre.mk = 0;
    uint32_t pk = 1;
    for (int i = 0; i < M2K_SUB; i++) {
        int32_t s = 0;
        for (int k = 0; k < M2K_TRACKS; k++) s += pv->pre[k][i];
        const uint32_t a = (uint32_t)(s < 0 ? -s : s);
        if (a > pk) pk = a;
    }
    if (rc->gon) {
        uint32_t g0, g1;
        glue_gain(&glue_pre, pk, gamt, &g0, &g1);
        const int32_t w = (gm * 32767) / 127;             /* x + MIX (x g - x): one gain, Q16 */
        rc->gg0 = 65536u + (uint32_t)(int32_t)mul_sh((int32_t)g0 - 65536, w, 15);
        rc->gg1 = 65536u + (uint32_t)(int32_t)mul_sh((int32_t)g1 - 65536, w, 15);
    }
}

/* what the bus reads of the block, as it stands now */
static void brec_take(brec_t *b)
{
    b->sps = sps_q8;
    m_cpy(b->glob, PAT(cur_pat)->glob, G_COUNT);
    b->run = (uint8_t)seq_running();
    b->mvol = master_vol;
    b->matt = 0;                                   /* (MSTR burnt: 0.9.3, the owner's -- 0 dB, the stored one kept unread) */
}

/* the platform's clock (the FM-1's ticks), unset elsewhere: each part's time a block where it runs (a timbre's voice,
 * its chain, the bus, the first core's own: the sequencer, the LFOs), smoothed, Q4 ticks (0: none yet); the plan
 * weighs them */
uint32_t (*m2k_clock)(void);
uint32_t m2k_clock_per_ms;
#define PM_V 0                                     /* + t: timbre t's voice (its machine, track_block) */
#define PM_C M2K_TRACKS                            /* + t: its chain (its TIME, RES, the insert, the filter: post_block) */
#define PM_BUS (2 * M2K_TRACKS)                    /* the bus (the reverb, GLUE AFTER, the crunch, the drive) */
#define PM_OWN (2 * M2K_TRACKS + 1)                /* the first core's own */
#define PM_N (2 * M2K_TRACKS + 2)
static int32_t par_meas[PM_N];
static uint16_t par_mcc[M2K_TRACKS];       /* the estimate a timbre's measure began at (another: measured again) */
static int8_t clk_k;                       /* what is being timed */
static inline uint32_t clk_now(int k) { clk_k = (int8_t)k; return m2k_clock(); }
static inline void par_note(int k, uint32_t dt)
{
    int32_t v = (int32_t)(dt > 0x3FFFFFu ? 0x3FFFFFu : dt) << 4;
    par_meas[k] = par_meas[k] ? par_meas[k] + ((v - par_meas[k]) >> 3) : v | 1;
}

/* a timbre's block in two halves, apart (0.9.1, the owner's: the first core at 37 %, the second at 17 %; then 38 against
 * 20 with one timbre playing): its voice (the machine, the AHD, the sends) into this block's hand-off (vh), and its
 * chain from the block before's (its TIME, then post_block: RES, the insert, the filter, the LPG, the pan into the
 * sums). Neither waits for the other: each on either core */
static int32_t u_tr[M2K_TRACKS][M2K_SUB];  /* (the delay's second side: unused, mono) */
static void run_voice(int t)
{
    uint32_t c0 = m2k_clock ? clk_now(PM_V + t) : 0;
    vh_t *h = &vh[vcur][t];
    trk_t *k = &trk[t];
    m_set(h->ds, 0, sizeof h->ds);
    m_set(h->tm, 0, sizeof h->tm);       /* the timbre's own, mono: TIME's echoes join its dry, the chain after, panned last */
    k->dsent = 0;
    track_block(t, h->tm, h->ds);
    h->dsent = k->dsent; h->a15 = (int32_t)(k->aenv >> 15); h->pitch = k->pitch; h->rsg = k->rsg; h->peak = k->peak;
    h->ccost = k->ccost;
    if (m2k_clock) par_note(PM_V + t, m2k_clock() - c0);
}
static void run_chain(int t, int32_t *L, int32_t *R, int32_t *rs)
{
    uint32_t c0 = m2k_clock ? clk_now(PM_C + t) : 0;
    vh_t *h = &vh[vcur ^ 1][t];
    trk_t *k0 = &trk[t];
    delay_block(t, h->dsent, P7(k0, P_LPG) && k0->lpg == 0 && h->a15 == 0, h->ds, h->tm, u_tr[t]);   /* (hidden: the LPG shut
                                                                       * as it stood after the last block, the voice silent) */
    post_block(t, h, h->tm, L, R, rs, brec[bcur].tm[t]);
    trk_t *k = &trk[t];                /* how loud it is heard (its peak by its LEVL), for the CPU guard; falling at least
                                        * a step a block, to 0 (the peak under T_CLIP, the level 2^15: a word) */
    int32_t hh = (int32_t)(((uint32_t)h->peak * tq_u16(T_VOL, P8(k, P_LEVL))) >> 15), f = k->lvl - (k->lvl >> 8) - (k->lvl > 0);
    k->lvl = hh > f ? hh : f;
    if (m2k_clock) { par_note(PM_C + t, m2k_clock() - c0); par_mcc[t] = h->ccost; }
}
/* PANIC's fade ended in a chain: the note cut here, on the first core before the voices (they may run on the other) */
static void panic_cuts(void)
{
    for (int ti = 0; ti < M2K_TRACKS; ti++) {
        trk_t *t = &trk[ti];
        if (!t->pcut) continue;
        t->pcut = 0;
        if (t->sounding && !t->park) { if (t->astage == 1) t->astage = 4; voice_hush(ti); trk_park(ti, 0, 0); }
    }
}

/* the bus of the record's block into out: its steps for the grid, DUB's line, then the bus (the first block after
 * init has none before it: silence) */
static void bus_run(brec_t *b, int16_t *out)
{
    if (!b->valid) { m_set(out, 0, 2 * M2K_SUB * sizeof *out); return; }
    uint32_t c0 = m2k_clock ? clk_now(PM_BUS) : 0;
    bsps = b->sps;
    brun = b->run;
    bus_block(b, out);
    if (m2k_clock) par_note(PM_BUS, m2k_clock() - c0);
}

/* the plan of a block: each part (the timbres' voices, their chains of the block before, the bus of the block before
 * that) on a core, all at once, the cores meeting at the block's end. The first core's own part (the sequencer, the
 * LFOs) goes before; the second core touches no MIDI (a gate's end only marked, its note-off sent by the first after) */
int (*m2k_par_begin)(void (*job)(void));
void (*m2k_par_end)(void);
#define PU_BUS (2 * M2K_TRACKS)
#define PU_N (2 * M2K_TRACKS + 1)
static uint8_t plan[PU_N];                 /* the parts' cores: 0 the first, 1 the second */
static int32_t par_L[M2K_SUB], par_R[M2K_SUB], par_rs[M2K_SUB];
static int16_t *par_out;

/* one core's share: the bus, the chains, the voices (none needs another: any order) */
static void run_part(int place, int32_t *L, int32_t *R, int32_t *rs, int16_t *out)
{
    if (plan[PU_BUS] == place) bus_run(&brec[bcur ^ 1], out);
    for (int t = 0; t < M2K_TRACKS; t++) if (plan[PM_C + t] == place) run_chain(t, L, R, rs);
    for (int t = 0; t < M2K_TRACKS; t++) if (plan[PM_V + t] == place) run_voice(t);
}
static void par_job(void) { run_part(1, par_L, par_R, par_rs, par_out); }

/* the plan that ends the block soonest: the first core its own part and its share, the second its share and the
 * meeting (C_PAR), the block as long as the longer. Each part weighs what it measured where a clock is (the FM-1's:
 * par_meas; a timbre not measured yet, or since its machine or stages changed, its estimate scaled to the measured),
 * else its estimate (T_MCOST's: a voice's machine, a chain its delay while it rings and the rest; the host and the
 * browser, no clock: the same plan every time). Worked out again every 32nd block; a part that costs nothing stays on
 * the first core, and ties keep the second core out (no meeting) */
#define C_IDLE 12                      /* a timbre that does not sound */
#define C_DLY 92                       /* a delay that rings: one line, ping-pong */
#define C_DLY2 116
#define C_PAR 10                       /* a meeting of the cores */
#define C_BUS 360                      /* the bus (its reverb, the crunch, the drive) */
#define C_OWN 60                       /* the first core's own (the sequencer, the LFOs) */
static int par_force = -1;             /* (the self-test: a plan of its own, par_force_plan's) */
static uint8_t par_force_plan[PU_N];
static uint8_t par_age;
static void est_track(int t, int32_t *v, int32_t *c)
{
    const int32_t m = trk[t].sounding ? trk[t].ccost : C_IDLE;
    *v = m / 2;
    *c = m - m / 2 + (trk[t].dsleep ? 0 : trk[t].dmode ? C_DLY2 : C_DLY);
}
static void par_plan(void)
{
    if (par_force >= 0) { m_cpy(plan, par_force_plan, sizeof plan); return; }
    if (par_age++ & 31) return;
    int32_t ev[M2K_TRACKS], ec[M2K_TRACKS], es = 0, ms = 0;
    for (int t = 0; t < M2K_TRACKS; t++) {
        est_track(t, &ev[t], &ec[t]);
        if (par_mcc[t] != trk[t].ccost) par_meas[PM_V + t] = par_meas[PM_C + t] = 0;   /* (its machine or stages changed) */
        if (m2k_clock && par_meas[PM_V + t] && par_meas[PM_C + t]) {
            es += ev[t] + ec[t];
            ms += (par_meas[PM_V + t] >> 4) + (par_meas[PM_C + t] >> 4);
        }
    }
    const int32_t sc = es ? (int32_t)(((uint32_t)ms << 8) / (uint32_t)es) : 0;   /* ticks an estimate's unit, Q8 */
    int32_t w[PU_N];
    for (int t = 0; t < M2K_TRACKS; t++) {
        const int known = sc && par_meas[PM_V + t] && par_meas[PM_C + t];
        w[PM_V + t] = !sc ? ev[t] : known ? par_meas[PM_V + t] >> 4 : (ev[t] * sc) >> 8;
        w[PM_C + t] = !sc ? ec[t] : known ? par_meas[PM_C + t] >> 4 : (ec[t] * sc) >> 8;
    }
    w[PU_BUS] = !sc ? C_BUS : par_meas[PM_BUS] ? par_meas[PM_BUS] >> 4 : (C_BUS * sc) >> 8;
    const int32_t cp = sc ? (C_PAR * sc) >> 8 : C_PAR;
    const int32_t own = m2k_clock && par_meas[PM_OWN] ? par_meas[PM_OWN] >> 4 : sc ? (C_OWN * sc) >> 8 : C_OWN;
    int32_t all = 0;
    for (int u = 0; u < PU_N; u++) all += w[u];
    /* every split, a bit a part (1: the second core); the first core's sum is the rest's */
    int32_t best = own + all - (own + all) / 8;          /* (a split must take an eighth off the block: else none, no
                                                            * meeting -- idle, all on the first core) */
    uint32_t bm = 0;
    for (uint32_t m = 1; m < (1u << PU_N); m++) {
        int32_t two = cp;
        for (int u = 0; u < PU_N; u++) if (m >> u & 1) two += w[u];
        const int32_t one = own + all - (two - cp), tot = one > two ? one : two;
        if (tot < best) { best = tot; bm = m; }
    }
    for (int u = 0; u < PU_N; u++) plan[u] = (uint8_t)(bm >> u & 1);
}

/* a timbre's cost a block, for the CPU guard and CPU FULL: what it measured where a clock is (Q4 ticks: the FM-1's),
 * else its estimate */
static int32_t trk_cost(int t)
{
    if (m2k_clock && par_meas[PM_V + t] && par_meas[PM_C + t]) return par_meas[PM_V + t] + par_meas[PM_C + t];
    int32_t v, c;
    est_track(t, &v, &c);
    return v + c;
}

/* the dearest track (CPU FULL names it: the one to lighten) */
static int trk_dearest(void)
{
    int best = 0;
    for (int t = 1; t < M2K_TRACKS; t++) if (trk_cost(t) > trk_cost(best)) best = t;
    return best;
}

void m2k_render(int16_t *lr, int frames)
{
    for (int f = 0; f + M2K_SUB <= frames; f += M2K_SUB) {
        PROF_START();
        brec_t *rc = &brec[bcur];
        uint32_t c0 = m2k_clock ? clk_now(PM_OWN) : 0;
        panic_cuts();
        seq_block();
        for (int t = 0; t < M2K_TRACKS; t++) lfo_block(t);
        mod_apply();
        brec_take(rc);
        ins_take(rc, &brec[bcur ^ 1]);
        m_set(rc->L, 0, sizeof rc->L);
        m_set(rc->R, 0, sizeof rc->R);
        m_set(rc->rs, 0, sizeof rc->rs);
        hold_bpm = ext_bpm ? ext_bpm : 30u + PAT(cur_pat)->glob[G_TMPO];
        for (int t = 0; t < M2K_TRACKS; t++) { trk[t].loopv = trk[t].loop; trk[t].lpgv = trk[t].lpg; }
        if (m2k_par_begin) par_plan();
        else m_set(plan, 0, sizeof plan);
        if (m2k_clock) par_note(PM_OWN, m2k_clock() - c0);
        PROF(0);
        /* the second core's share handed to it (if it could not take it, done here), this core's beside it, the two
         * meeting at the end */
        int has2 = 0, two = 0;
        for (int u = 0; u < PU_N; u++) has2 |= plan[u];
        if (has2) {
            m_set(par_L, 0, sizeof par_L);
            m_set(par_R, 0, sizeof par_R);
            m_set(par_rs, 0, sizeof par_rs);
            par_out = lr + 2 * f;
            two = m2k_par_begin(par_job);
            if (!two) run_part(1, rc->L, rc->R, rc->rs, lr + 2 * f);
        }
        run_part(0, rc->L, rc->R, rc->rs, lr + 2 * f);
        if (two) {
            m2k_par_end();
            for (int i = 0; i < M2K_SUB; i++) { rc->L[i] += par_L[i]; rc->R[i] += par_R[i]; rc->rs[i] += par_rs[i]; }
        }
        PROF(3);
        mx_gates_out();                /* the gates ended on either core: their notes out, in track order */
        rc->valid = 1;
        bcur ^= 1;
        vcur ^= 1;
    }
}
