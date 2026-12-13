/* SPDX-License-Identifier: GPL-3.0-only */
/* RAGANA's UI, phase 1 of the cut: a skeleton in place of MONO2K's pages (its m2k_ui.c is in the history, commit
 * 2f15547). It keeps what the rest of the core and the FM-1's platform call: the API (keys, buttons, encoders, the frame,
 * the LEDs, the meter, the battery, the CPU guard) and held(), keys_home(), ui_init(), undo_forget(), go(). The pages
 * after the mockups (FM-1/ragana/mockups) come later on this. For now: SELECT picks the timbre, the keys play it, PLAY
 * starts and stops, SAVE keeps the pattern (stopped only), OCT-/+ the octave, KNOB 1-4 the amp (ATK HOLD DEC VOL),
 * MASTER the volume */

#ifndef M2K_VER
#define M2K_VER ""                         /* the version the build is made as: tools/fm1/build.py */
#endif

static struct {
    uint32_t now, boot_t0;
    uint8_t trk, page;
    int8_t oct[M2K_TRACKS];            /* each track's keyboard octave, from its home */
    int8_t ohome[M2K_TRACKS];          /* the octave its home gave it: OCT 0 on the toast and OCT-/+ (0.9.1) */
    uint8_t note[M2K_TRACKS];          /* the last note played on each track: new trigs take it */
    uint8_t btn[B_COUNT], keys[M2K_KEYS], knote[M2K_KEYS];
    uint32_t toast_t;
    uint8_t toast_gold;                /* the toast a refusal (or a panic): in gold */
    uint8_t kmode;                     /* the keys: KM_KEYS play the timbre in view, KM_GRID its steps */
    uint8_t gpage, gsel;               /* GRID: the page of 16 steps in view, the step selected (of 64) */
    int8_t gheld;                      /* the first step held in GRID (its card), -1 none */
    uint32_t gheld_t;
    /* controls (the port, below) */
    uint8_t nheld, held[8], held_added[8], held_edit;   /* GRID's steps held; each put there (1) or a lock step (2) */
    uint32_t held_t;
    uint8_t kact[M2K_KEYS], karg[M2K_KEYS], ktrk_of[M2K_KEYS];   /* what each key's press did, for its release */
    uint32_t kt0[M2K_KEYS];
    uint8_t follow, pkey, pkey_k, pfired;   /* GRID's view follows the play; a page key held, its length set */
    uint32_t pkey_t0;
    uint8_t cursor;                    /* step entry's */
    uint32_t rec_t0, save_t0, lfo_t0, link_t, dtap_t;
    uint8_t rec_used, save_fired, lfo_used;
    uint8_t octd, octd_used, octu, octu_used, ctl_mark;
    uint32_t kn_t[E_COUNT];            /* each knob's last click (its speed) */
    uint32_t skip_keys;                /* the presses that ended the splash: their releases too */
    uint16_t skip_btns;
    uint8_t latch, dtap_b;             /* a layer latched (its button + 1); the last layer tapped, for a double tap */
    uint8_t dt_page, dt_last, dt_kmode, dt_gpage;
    uint8_t ask;                       /* a question open (ask): 1 a preset over another; OCT+ YES, else NO */
    uint32_t ask_t;
    char ask_b[20];
    uint8_t card, card_used;           /* a button held alone (its + 1), for its card (card_up); something else done since */
    uint32_t card_t0;   /* (what the first tap changed: the second undoes it) */
    uint8_t ntap;
    uint32_t tap_t[4];
    uint8_t pbank, pick[(M2K_PATTERNS + 7) / 8];   /* HOME held: the bank, the patterns picked */
    uint8_t mom_on, mom_keep;          /* LFO held: the knobs come back (unless kept) */
    uint32_t fill_tap;                 /* GLO + 15's last press (a second within 400 ms latches FILL) */
    uint32_t arp_tap;                  /* ARP's last press: a second within 300 ms is the arp's HOLD */
    uint8_t arp_pg;                    /* (the page that press left, + 1: HOLD puts it back) */
    uint8_t mom_kit[M2K_TRACKS][P_COUNT], mom_glob[G_COUNT];
    uint8_t pre_back, pre_machine, pre_kit[P_COUNT];   /* PRESETS tried: the timbre's own sound kept */
    uint8_t layer, layer_used;         /* the layer's button held (HOME, GLO, SEQ), 0xFF none; something done with it */
    uint32_t layer_t;
    uint8_t link;                      /* GLO + LFO: the next knob turned on a timbre's page becomes the LFO's DEST */
    uint8_t undo_ok;                   /* the undo's copy holds the pattern before the last CLEAR or PASTE */
    uint8_t clip_ok;                   /* COPY took a pattern */
    uint32_t panic_t;                  /* the last PANIC (again within 2 s: all cut) */
    uint8_t pre;                       /* PRESETS: the slot selected */
    uint8_t nslot, ncur, ncat;         /* NAME: the slot it saves to, the cursor, the category */
    char nbuf[11];                     /* and the name, 10 characters */
    char toast[24], toast2[24];
    uint8_t leds[M2K_KEYS + B_COUNT];
    int ui_batt_raw;
    int8_t batt_shown;                 /* the battery's % on the screen, in fives (0: none yet) */
    uint32_t flash_t[M2K_TRACKS];      /* a timbre's last trig, when the screen saw it (its key flashes) */
    uint8_t seen_trig[M2K_TRACKS];
} ui;

#define SPLASH_MS 2600                 /* the splash at power-on: the symbol surfaces (1.1 s), the water moves on */

static char *s_cpy(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *s_int(char *d, int v)
{
    if (v < 0) { *d++ = '-'; v = -v; }
    char t[12];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}

static void toast(const char *a, const char *b)
{
    s_cpy(ui.toast, a ? a : "");
    s_cpy(ui.toast2, b ? b : "");
    ui.toast_t = ui.now | 1u;
}

void m2k_battery(int raw) { ui.ui_batt_raw = raw; }
/* the battery's % as shown (0.9.1, the owner's: 56-57 % flickering on GLO SET): a count of the ADC is 1.3 % of the
 * scale (~520 empty .. ~595 full on the ch3 divider), and the reading wavers a count either way -- an icon
 * hid it, a number does not. Shown in fives, moved only when the reading is a whole step (5 %, nearly four counts)
 * off the shown: steady while it wavers, a step down as it drains. -1: none (the web: not read) */
static int batt_pct(void)
{
    if (ui.ui_batt_raw <= 0) return -1;
    const int p = CLAMP((ui.ui_batt_raw - 520) * 100 / (595 - 520), 0, 100), s = ui.batt_shown - 1;
    if (!ui.batt_shown || p >= s + 5 || p <= s - 5) ui.batt_shown = (int8_t)((p + 2) / 5 * 5 + 1);
    return ui.batt_shown - 1;
}

/* a track at home on note n: its new trigs take n, its keys the octave whose lowest F is 1 to 12 semitones under n */
static void track_home(int t, int n)
{
    ui.note[t] = (uint8_t)n;
    ui.oct[t] = (int8_t)CLAMP((n + 66) / 12 - 10, -3, 3);      /* floor((n - 54) / 12), n from 0 */
    ui.ohome[t] = ui.oct[t];
}
/* the octave as the player sees it: from the timbre's home, 0 there whatever the machine (0.9.1, the owner's: SPIGA,
 * SWARM and WSHP started at OCT -1, MODAL at 0) */
static int oct_shown(int t) { return ui.oct[t] - ui.ohome[t]; }

/* every track of the open pattern at home: on its root (its trigs'), or its machine's home note without trigs */
static void keys_home(void)
{
    const m2k_pattern_t *p = PAT(cur_pat);
    for (int t = 0; t < M2K_TRACKS; t++) {
        int r = pat_root(p, t);
        track_home(t, r >= 0 ? r : mach_home(p->machine[t]));
    }
}

/* the platform's meter (m2k_cpu, the FM-1's every half second): GLO > PLAY shows it; a short more than the last, or
 * a step of the guard (m2k_guard), asks for CPU FULL (m2k_frame: at most every 5 s, a rest after a tail's cut at once);
 * the track whose tail was cut last and when, for GLO > PLAY's cells */
static struct { int16_t c1, c2; uint32_t shorts, short_t, full_t, cut_t; uint8_t on, full, shed, what, said; int8_t faded, cut; } cpu;
void m2k_cpu(int core1_pct, int core2_pct, int shorts)
{
    cpu.c1 = (int16_t)CLAMP(core1_pct, 0, 999);
    cpu.c2 = (int16_t)(core2_pct < 0 ? -1 : CLAMP(core2_pct, 0, 999));
    if (cpu.on && (uint32_t)shorts != cpu.shorts) cpu.full = 1;     /* (one at power-on, before the first: none) */
    cpu.shorts = (uint32_t)shorts;
    cpu.on = 1;
}

/* the platform's CPU guard (m2k.h; the FM-1's), a call a render. 1.11 (the owner's, after playing 1.10: "a bit intense
 * cutting the track ... give more room and also give the option to which one and/or be smarter"; 1.7's rested a track
 * on any short over 70 %, the screen's or a flash write's too, and its 8 renders' wait was shorter than its own load's
 * average took to show the saving, so a second track went for the first's sake). The load judged is the render's less
 * what the last steps will still take off its average (credit: the average follows ~8 renders). Danger:
 * - over: the render alone over its real time, the ring empty within GRD_SEC / 8 at that rate;
 * - tight: over 95 % with a third left (the render and the loop's own work, the screen's, over it): the screen gives way
 *   first, its frames GRD_GAP ms apart (m2k_guard_gap), the sound only if it stays tight GRD_SEC / 10 after;
 *   either lets a tail go; a track rests only when the load followed (~64 renders) is over its real time too;
 * - a short (the interrupt found the ring empty): the render's when over 90 %; over 80 % when it is the second within a
 *   second with the ring half full between them (the screen gave way at the first), or the ring has not refilled a
 *   third of a second after the first (nor after a step): a tail or a track may go; else the screen's or a flash
 *   write's: the screen gives way, the sound as it is.
 * In danger one step, then GRD_SETTLE renders (its fade, the split's turn), the least heard first: a tail (a note
 * ended that only rings: its release, its decay past its gate, its delay's echoes alone) faded out, the quietest for
 * what it saves, its next note as ever; a voice of a POLY chord (guard_voice_steal: faded, its next note as ever; when
 * the sound still runs short within a second of one, tracks rest first for 2 s: a chord's onsets bring them back); then
 * a track rests, as REST says (GLO > PLAY, S_REST): AUTO the quietest for what it costs (its level held ~0.4 s and
 * followed ~1.5 s, so a hit a beat counts as loud and a rare one little), never the track in view; T1..T6 that one
 * first, then AUTO; NONE none (the sound may run short: DROP counts it). A rested track plays again from its next
 * trig once for a second nothing was in danger and the load with it back stayed under 85 % (the ring half full), the
 * last to go first (one back only to rest again within 4 s, as bars heavy and light take turns: the next waits twice
 * as long, up to 8 s); the track in view never kept resting (but the one REST names) */
#define GRD_SEC 345                    /* renders a second (128 frames) */
#define GRD_SETTLE 4                   /* renders after a step before the next */
#define GRD_GAP 200                    /* ms between the screen's frames while it gives way */
#define GRD_FALL 138                   /* AUTO's level held: falling over ~0.4 s (renders) */
enum { GR_TAIL = 1, GR_VOICE, GR_REST };
static struct {
    uint32_t tick, shorts, ev_t, ep_t, wide_t, wide_from, calm_t, back_t;   /* renders: now; the interrupt's count; the
                                                                            * last short, the first of these shorts; the
                                                                            * screen given way until, since; the last in
                                                                            * danger; the last back */
    uint32_t voice_t, vfail_t;         /* renders: the last POLY voice cut; the last short within a second of one (a
                                        * chord's next onset brought them back: tracks rest first for 2 s) */
    int32_t credit, slow;              /* Q8 %: the last steps' saving its average has yet to show; the load followed */
    int32_t hold[M2K_TRACKS], lv[M2K_TRACKS];   /* each track's level, held (GRD_FALL), then followed ~1.5 s: AUTO's */
    uint16_t settle, calm;             /* renders: before the next step; with nothing in danger before one comes back */
    uint8_t n, ep;                     /* resting; shorts since the ring was last half full */
    int8_t rest[M2K_TRACKS];           /* resting, in the order they went */
} grd;

static char *s_trk(char *d, int t) { d[0] = 'T'; d[1] = (char)('1' + t); d[2] = 0; return d + 2; }

/* REST's choice: 0 AUTO, 1..6 that track first, 7 NONE */
#define REST_NONE (M2K_TRACKS + 1)
/* RAGANA: never a timbre rested -- one of two is half the instrument (the owner's, 2026-12-01): the guard fades a tail
 * (a note that only rings, its echoes) and no more */
static int rest_choice(void) { return 0; }   /* (0.9.1, the owner's: a third timbre -- "at worst the guard cuts": AUTO) */

/* a track's cost as a share of real time, Q8 % (the FM-1's measure; elsewhere the estimate against the yardstick,
 * 1570 Mac instructions a sample) */
static int32_t cost_q8(int32_t c)
{
    if (m2k_clock && m2k_clock_per_ms) {
        uint32_t tpb = m2k_clock_per_ms * 160u / 441u;      /* ticks a block of real time (16 samples) */
        return (int32_t)((uint32_t)(c >> 4) * 25600u / (tpb ? tpb : 1u));   /* (2^16 ticks a block at most: a word) */
    }
    return c * 25600 / 1570;
}

/* the share of real time that comes off the render with track t faded (or back), Q8 %: half where the second core
 * shares the tracks */
static int32_t cores_q8(int32_t c) { return m2k_par_begin ? c / 2 : c; }

/* what fading track t takes off the render: its voice and chain's share of what it costs (its delay rings on), or
 * (DLY) its delay's, the line's echoes alone */
static int32_t grd_saving(int t, int dly)
{
    const trk_t *k = &trk[t];
    const int32_t em = k->sounding ? k->ccost : C_IDLE, ed = k->dsleep ? 0 : k->dmode ? C_DLY2 : C_DLY;
    const int32_t c = cost_q8(trk_cost(t));                         /* (2^16 at most, by 2^11: a word) */
    return cores_q8(c * (dly ? ed : em) / (em + ed));
}

/* the tail to cut, the quietest for what it saves (its level now), the track in view only when no other has one;
 * *dly: its delay's echoes alone */
static int grd_tail(int *dly)
{
    int best = -1;
    uint32_t bs = 0;
    for (int pass = 0; pass < 2 && best < 0; pass++)
        for (int t = 0; t < M2K_TRACKS; t++) {
            const trk_t *k = &trk[t];
            if ((t == ui.trk) != pass || k->held || k->park || k->dcut) continue;
            int d;
            uint32_t lv;
            if (k->sounding && (k->astage == 4 || (k->astage == 3 && !k->gate))) {
                d = 0;
                lv = ((uint32_t)CLAMP(k->peak, 0, T_CLIP) * tq_u16(T_VOL, P8(k, P_LEVL))) >> 15;
            } else if (!k->sounding && !k->astage && !k->dsleep) {
                d = 1;
                lv = (uint32_t)CLAMP(mon.dly[t], 0, 131071) >> 1;
            } else continue;
            const int32_t sv = grd_saving(t, d);
            if (sv <= 0) continue;
            uint32_t v = (lv << 12) / (uint32_t)sv;                        /* (2^29 at most) */
            if (best < 0 || v < bs) { best = t; bs = v; *dly = d; }
        }
    return best;
}

/* a voice of a POLY chord (m2k_seq.c), before a whole track rests: faded, not resting (its next note as ever). A chord
 * on the keys gives up the voice POLY itself would take for a new key past VOIC (poly_oldest: the oldest note held),
 * freed (poly_steal); a chord from the steps, whose notes start together, the quietest of its voices for what it saves,
 * never the lead's own (the chord's lowest note, its step). A hit's onset (ATK 0) is left; a swell (ATK past 0) may go
 * in its attack, quiet there (every attack runs its whole time from silence since 2026-11-18: a chord's voices sit in
 * theirs at each onset), and a chord keeps its last voice; the chord in view the last, as a tail */
static int grd_voice_ok(int v)
{
    const trk_t *k = &trk[v];
    return k->sounding && (k->astage > 1 || (k->astage == 1 && k->eff[P_ATK])) && !k->park && !k->held && !k->dcut;
}
static int guard_voice_steal(void) { return -1; }   /* (no POLY: no voice to take) */

/* the track to rest: REST's first (unless it rests), else the quietest for what it costs, never the track in view */
static int grd_rest(int rs)
{
    if (rs >= 1 && rs <= M2K_TRACKS && rs <= M2K_TRACKS && !trk[rs - 1].held) return rs - 1;
    int best = -1;
    uint32_t bs = 0;
    for (int t = 0; t < M2K_TRACKS; t++) {
        const trk_t *k = &trk[t];
        if (t == ui.trk || !k->sounding || k->held) continue;
        const int32_t sv = grd_saving(t, 0);
        uint32_t v = ((uint32_t)CLAMP(grd.lv[t] >> 8, 0, 65535) << 12) / (uint32_t)(sv > 0 ? sv + 1 : 1);   /* (2^28) */
        if (best < 0 || v < bs) { best = t; bs = v; }
    }
    return best;
}

static void grd_back(int t)
{
    trk[t].held = 0;
    grd.back_t = grd.tick;
    grd.credit -= cores_q8(cost_q8(trk[t].park_cost));                /* (its cost to come) */
    int j = 0;
    for (int i = 0; i < grd.n; i++) if (grd.rest[i] != t) grd.rest[j++] = grd.rest[i];
    grd.n = (uint8_t)j;
}

static void grd_wide(uint32_t now)
{
    if ((int32_t)(grd.wide_t - now) <= 0) grd.wide_from = now;
    grd.wide_t = now + 2 * GRD_SEC;
}

int m2k_guard_gap(void) { return (int32_t)(grd.wide_t - grd.tick) > 0 ? GRD_GAP : 0; }

int m2k_guard(int load_pct, int ahead, int ring, int shorts)
{
    const uint32_t now = ++grd.tick;
    const int rs = rest_choice();
    grd.credit -= grd.credit / 8;                                     /* (the average catching up) */
    const int eff = CLAMP(load_pct, 0, 999) - grd.credit / 256;
    grd.slow += ((eff << 8) - grd.slow) / 64;                         /* (~64 renders) */
    for (int t = 0; t < M2K_TRACKS; t++) {
        const int32_t h = CLAMP(trk[t].lvl, 0, 65535) << 8;
        grd.hold[t] = h > grd.hold[t] ? h : grd.hold[t] - grd.hold[t] / GRD_FALL;
        grd.lv[t] += (grd.hold[t] - grd.lv[t]) / 512;                  /* (~1.5 s) */
    }
    if (trk[ui.trk].held && rs != ui.trk + 1) grd_back(ui.trk);
    int sound = 0;                     /* 1: a tail may go; 2: a track may rest too */
    if (ahead * 2 >= ring) grd.ep = 0;                                 /* the ring half full again: shorts over */
    if ((uint32_t)shorts != grd.shorts) {                              /* a short: the render's, or the screen's */
        if (!grd.ep) {                                                 /* (the first since the ring was half full) */
            if (eff > 90 || (eff > 80 && grd.ev_t && now - grd.ev_t < GRD_SEC)) sound = 2;
            grd.ep = 1;
            grd.ep_t = now;
        } else if (eff > 90 || (eff > 80 && now - grd.ep_t >= GRD_SEC / 3)) sound = 2;   /* (the ring not refilling) */
        if (grd.voice_t && now - grd.voice_t < GRD_SEC) grd.vfail_t = now;   /* (a chord's next onset: the voices back) */
        grd.ev_t = now;
        grd_wide(now);
    }
    grd.shorts = (uint32_t)shorts;
    /* over: the ring empty within GRD_SEC / 8 at this load; tight: the loop's own work on top */
    const int over = eff > 100 && ahead * 100 < (eff - 100) * (GRD_SEC / 8), tight = ahead * 3 <= ring && eff > 95;
    if (tight || over) grd_wide(now);
    if (over) sound = 2;
    else if (tight && now - grd.wide_from >= GRD_SEC / 10 && !sound) sound = grd.slow >= (100 << 8) ? 2 : 1;
    if (sound || tight) grd.calm_t = now;
    if (grd.settle) { grd.settle--; return -1; }
    if (!sound) {                                                      /* room: the last to rest, back */
        if (grd.n) {
            const int t = grd.rest[grd.n - 1];
            if (grd.slow + cores_q8(cost_q8(trk[t].park_cost)) >= (85 << 8)) grd.calm_t = now;   /* (no room for it yet) */
            if (rs == REST_NONE || (now - grd.calm_t >= (grd.calm ? grd.calm : GRD_SEC) && ahead * 2 >= ring)) {
                grd_back(t);
                grd.settle = GRD_SETTLE;
            }
        } else if (now - grd.calm_t >= 10 * GRD_SEC) grd.calm = 0;    /* (calm a while: a second again) */
        return -1;
    }
    int dly = 0, what = GR_TAIL, t = grd_tail(&dly);
    if (t < 0 && sound > 1 && rs != REST_NONE && grd.vfail_t && now - grd.vfail_t < 2 * GRD_SEC && (t = grd_rest(rs)) >= 0)
        what = GR_REST;                /* (voices cut, and still the sound ran short: they do not hold, a track rests) */
    if (t < 0 && (t = guard_voice_steal()) >= 0) what = GR_VOICE;
    if (t < 0 && sound > 1 && rs != REST_NONE && (t = grd_rest(rs)) >= 0) what = GR_REST;
    if (t < 0) return -1;
    grd.credit += grd_saving(t, dly);
    if (dly) trk[t].dcut = PARK_N + 1;
    else trk_park(t, trk_cost(t), what == GR_REST);
    if (what == GR_VOICE) grd.voice_t = now;
    if (what == GR_REST) {
        grd.rest[grd.n++] = (int8_t)t;
        if (grd.back_t && now - grd.back_t < 4 * GRD_SEC) grd.calm = (uint16_t)CLAMP(2 * (grd.calm ? grd.calm : GRD_SEC), 0, 8 * GRD_SEC);
    }
    else { cpu.cut = (int8_t)t; cpu.cut_t = ui.now | 1u; }
    grd.settle = GRD_SETTLE;
    grd.ev_t = 0;                                                      /* (a short next: the ring refilling) */
    grd.ep_t = now;
    cpu.faded = (int8_t)t;
    cpu.what = (uint8_t)what;
    cpu.shed = 1;
    return t;
}

static int held(int b) { return ui.btn[b]; }
static m2k_pattern_t undo_pat POOL, clip_pat POOL;  /* UNDO's copy (before a CLEAR or a PASTE), COPY's */
static void undo_forget(void) { ui.undo_ok = 0; }
enum { N_PAT, N_TRK, N_PICK, N_SND, N_STEP };   /* the verbs' nouns: the pattern, the timbre's steps, the patterns
                                                 * picked, the sound, the steps held */
enum { V_COPY, V_PASTE, V_CLEAR };
enum { KA_NONE, KA_NOTE, KA_SOLO, KA_PKEY, KA_STEP, KA_FILL };   /* a key's press, for its release */
static void go(int page) { ui.page = (uint8_t)page; }

static void pages_reset(void);

static void ui_init(void)
{
    m_set(&ui, 0, sizeof ui);
    m_set(&cpu, 0, sizeof cpu);
    m_set(&grd, 0, sizeof grd);
    pages_reset();
    keys_home();
    ui.boot_t0 = 0xFFFFFFFFu;
}

/* the splash (the approved mockup's, tools/gen_splash.py): the wordmark and the line under it (NUBO. gold) still,
 * Laimas slotina surfacing from the water through a dot raster over 1.1 s, its reflection broken by the ripples, the
 * ripples drifting each row its own way, the version under all */
static void spl_band(const uint8_t *b, int y0, int y1)
{
    for (int y = y0; y < y1; y++)
        for (int i = 0; i < ROWB; i++) { const uint8_t v = b[(y - y0) * ROWB + i]; if (v) INK(&fb[y * ROWB + i], v); }
}
static void spl_raster(const uint8_t *b, const uint8_t *lv, int y0, int y1, int e16, int below)
{
    static const uint8_t B4[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (int y = y0; y < y1; y++) {
        const int l = lv[y - y0] * e16 / 16;
        if (!l || y < below) continue;
        for (int x = 0; x < M2K_W; x++) {
            if (!((b[(y - y0) * ROWB + (x >> 3)] >> (7 - (x & 7))) & 1)) continue;
            if (l >= 16 || (!(x & 1) && !(y & 1) && B4[(y >> 1) & 3][(x >> 1) & 3] < l)) px(x, y, 1);
        }
    }
}
static void splash_draw(uint32_t t)
{
    const int e16 = t >= 1100u ? 16 : (int)(t * 16u / 1100u), phase = (int)(t / 90u);
    pen(COL_BONE);
    spl_raster(SPL_SYM, SPL_SYM_LV, SPL_SYM_Y0, SPL_SYM_Y1, e16, 0);
    spl_raster(SPL_REF, SPL_REF_LV, SPL_REF_Y0, SPL_REF_Y1, e16, SPL_WATER + 3);
    static const uint8_t RW[4][3] = {{0, 62, 12}, {5, 48, 8}, {10, 34, 5}, {15, 22, 3}};   /* below the water, spread, dash */
    for (int row = 0; row < 4; row++) {
        const int yy = SPL_WATER + RW[row][0], spread = RW[row][1], dash = RW[row][2], per = (dash + 3) + (dash / 2 + 3);
        const int drift = (((phase * (row & 1 ? -1 : 1) * (row + 1)) % per) + per) % per;
        int x = 120 - spread - per + drift, k = 0;
        while (x < 120 + spread) {
            const int ln = k & 1 ? dash / 2 : dash;
            if (!(k & 1)) {
                const int a = x > 120 - spread ? x : 120 - spread, b = x + ln < 120 + spread ? x + ln : 120 + spread;
                if (b > a) hline(a, yy, b - a, 1);
            }
            x += ln + 3;
            k++;
        }
    }
    spl_band(SPL_STILL, SPL_STILL_Y0, SPL_STILL_Y1);
    pen(COL_GOLD);
    spl_band(SPL_GOLD, SPL_GOLD_Y0, SPL_GOLD_Y1);
    pen(COL_BONE);
    if (M2K_VER[0]) text_c(&F_S, 120, 203, "V" M2K_VER, TX_INK, 0);
}

static int splash_on(void) { return ui.boot_t0 == 0xFFFFFFFFu || ui.now - ui.boot_t0 < SPLASH_MS; }

/* ------------------------------------------------------------------------------------------------- the pages */
/* RAGANA's pages (the mockups, FM-1/ragana/mockups; their generator tools/screens.py holds the bands): a header (the
 * pattern, the tempo), four knobs (an icon, a label under it, inverted while turned), a dotted rule, the picture, a
 * caption (the knob last turned: its long name, its value; gold where an LFO or the S+H moves it), the timbre's 16
 * steps of the page it plays, and a footer (the bar, the timbre in gold, where you are, the page). In four colours:
 * black, bone, dim, gold */
#define ICON_Y 31
#define LAB_Y 46
#define RULE_Y 60
#define PIC_Y0 64
#define PIC_Y1 176
#define CAP_Y 186
#define STEP_Y 205
#define FTR_Y 222
#define TY(y) ((y) - 2)                /* a line of the small type at its capitals' top (the mockups' y) */

enum { K_NONE, K_DIAL, K_BIP, K_ENUM, K_BOX };   /* the icon: a dial, one centred (bipolar), a box with the choice, a
                                                  * box with the number */
enum { W_KIT, W_GLOB, W_GTRK, W_SET, W_RO, W_STEP, W_UI, W_TVOL };   /* the value's place: the timbre's kit, the pattern's
                                                  * globals, the globals' entry of the timbre (idx + t), a setting; read alone;
                                                  * W_TVOL timbre idx's VOL (HOME MIX: 0.9.3, the owner's) */
enum { F_NUM, F_BIP, F_OPT, F_INF, F_HOLD, F_PROB, F_LEN, F_BPM, F_SWNG, F_CH, F_CHB, F_DEST, F_RVS, F_PCT, F_CHC, F_DB, F_ENVB, F_CHD, F_AMODE };
typedef struct {
    const char *lab, *name;            /* under the icon (four letters at most); the caption's (0: the LFO's or the S+H's
                                        * depth, "LFO > " its destination) */
    uint8_t icon, where, idx, fmt, n;  /* n: F_OPT's choices; a raw value's top (PROB 15, LEN 64, BPM 225); else 0: 127 */
    const char *const *opt;
} kn_t;
#define KN0 {0, 0, K_NONE, 0, 0, 0, 0, 0}

static const char *const O_DIV[DIV_N] = {"8", "4", "2", "1", "1/2", "1/2T", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/32"};
static const char *const O_WAVE[WAVE_N] = {"SIN", "TRI", "SQR", "SAW", "RMP", "S+H"};
static const char *const O_MODE[2] = {"MONO", "PING"};
static const char *const O_GATE[3] = {"FREE", "NOTE", "STEP"};
/* AGIT's MODE (0.9.3, the owner's: GATE and LOOP one knob): its two bytes as they were (every sound saved keeps its own),
 * FREE always around, NOTE and STEP around or once (LOOP off) */
static const char *const O_AMODE[5] = {"FREE", "RTG.N", "RTG.S", "ENV.N", "ENV.S"};   /* (0.9.3, the owner's names) */
static const char *const O_AMODE_L[5] = {"FREE RUN", "RETRIG NOTE LOOP", "RETRIG STEP LOOP", "ENVELOPE NOTE", "ENVELOPE STEP"};
                                                        /* (their hints, spelled out on the info row) */
static const char *const O_SPD[7] = {"1/8X", "1/4X", "1/2X", "3/4X", "1X", "3/2X", "2X"};
static const char *const O_OFFON[2] = {"OFF", "ON"};
static const char *const O_POSTPRE[2] = {"AFTER", "BEFORE"};   /* (GLUE against the reverb: from 64 before it) */
static const char *const O_VSRC[VSRC_N] = {"A", "B", "C", "D", "A+B", "ALL"};   /* VELNS's modulator: a timbre's output, A and B, all
                                                                     * three (0.9.1, the owner's: C and A+B+C) */
static const char *const O_SYNI[4] = {"INT", "USB", "TRS", "BOTH"};
static const char *const O_NTIN[4] = {"BOTH", "USB", "TRS", "OFF"};
static const char *const O_MUTQ[2] = {"BAR", "NOW"};
static const char *const O_STRMOD[2] = {"STR", "MOD"};
static const char *const O_EXCT[2] = {"NOTE", "DUST"};
static const char *const O_AMOD[6] = {"OFF", "UP", "DOWN", "U/D", "RND", "ORDR"};   /* the arp's (POLY burnt) */
static const char *const O_ASPD[4] = {"1/32", "1/16", "1/8", "1/4"};
static const char *const O_ARNG[4] = {"1 OCT", "2 OCT", "3 OCT", "4 OCT"};
static const char *const M_NAME[M_COUNT] = {"SPIGA", "MODAL", "SWARM", "WSHP"};

#define KD(l, nm, p) {l, nm, K_DIAL, W_KIT, p, F_NUM, 0, 0}
#define KB(l, nm, p) {l, nm, K_BIP, W_KIT, p, F_BIP, 0, 0}
#define KE(l, nm, p, o, n) {l, nm, K_ENUM, W_KIT, p, F_OPT, n, o}
/* TONE: each machine's two pages over its eight (P_SYN + 0..7) */
static const kn_t K_TONE[M_COUNT][2][4] = {
    [M_SPIGA] = {{KB("TUNE", "TUNE", P_SYN), KD("TONS", "TONES", P_SYN + 1), KD("TINT", "TONIC INTERF", P_SYN + 2),
                  KD("ACTV", "ACTIVATION", P_SYN + 3)},
                 {KD("AINT", "ACTIV INTERF", P_SYN + 4), KD("SUB", "SUBHARMONICS", P_SYN + 5), KD("TMOD", "SUBS > TIME", P_SYN + 6), KN0}},
    [M_MODAL] = {{KE("TYPE", "TYPE", P_SYN, O_STRMOD, 2), KD("MATR", "MATERIAL", P_SYN + 1), KD("BRIT", "BRIGHTNESS", P_SYN + 2),
                  KD("DCAY", "DECAY", P_SYN + 3)},
                 {KE("EXCT", "EXCITER", P_SYN + 4, O_EXCT, 2), KB("TUNE", "TUNE", P_SYN + 5), KD("WET", "WET", P_SYN + 6), KN0}},
    [M_SWARM] = {{KD("SPRD", "SPREAD", P_SYN), KD("DENS", "DENSITY", P_SYN + 1), KD("GRAN", "GRAIN", P_SYN + 2),
                  KB("TUNE", "TUNE", P_SYN + 3)},
                 {KD("AUX", "SAW > SINE", P_SYN + 4), KN0, KN0, KN0}},
    [M_WSHP] = {{KD("SHAP", "SHAPE", P_SYN), KD("FOLD", "FOLD", P_SYN + 1), KD("ASYM", "ASYMMETRY", P_SYN + 2),
                 KB("TUNE", "TUNE", P_SYN + 3)},
                {KD("AUX", "AUX FOLD", P_SYN + 4), KN0, KN0, KN0}},
};
static const kn_t K_AHD[4] = {KD("ATK", "ATTACK", P_ATK), {"HOLD", "HOLD", K_DIAL, W_KIT, P_HOLD, F_HOLD, 0, 0},
                              {"DEC", "DECAY", K_DIAL, W_KIT, P_DEC, F_INF, 0, 0}, KD("VOL", "VOLUME", P_VOL)};
static const kn_t K_TIME1[4] = {KD("TIME", "TIME", P_TIME), {"DCAY", "DECAY", K_DIAL, W_KIT, P_TDCY, F_INF, 0, 0},
                                KD("FILT", "FILTER", P_TFLT), KD("ABSB", "ABSORB", P_ABSB)};
static const kn_t K_TIME2[4] = {KB("FINE", "FINE TIME", P_FINE), KD("BASE", "BASE", P_TBAS), KD("SELF", "SELF MOD", P_SELF), KD("SQZ", "SQUEEZE", P_SQZ)};
/* ENV 2/2: the timbre's sends (the dry kept whole) and its glide */
/* FILT (0.3: after TIME, the owner's): 1/2 the filter and its drive; 2/2 its own AD, its reach (ENV) and KTRK */
static const kn_t K_FILT[4] = {KD("CUT", "CUTOFF", P_FCUT), KD("RES", "RESONANCE", P_FRES), KD("DRIV", "FILTER DRIVE", P_FDRV), KN0};
static const kn_t K_FILT2[4] = {{"ENV", "FILT ENV > CUT", K_BIP, W_KIT, P_FENV, F_ENVB, 254, 0},   /* (both ways: 0.9.3, the owner's) */ KD("KTRK", "KEY TRACK", P_FKTR), KD("ATK", "FILT ATTACK", P_FATK),
                                KD("DEC", "FILT DECAY", P_FDEC)};
static const kn_t K_SEND[4] = {KD("VERB", "REVERB SEND", P_RSND), KD("TIME", "TIME SEND", P_DSND),
                               KD("RES", "RES SEND", P_CMIX),   /* (RES's MIX, a send: for GLID, now on HOME -- 0.9.1) */
                               KD("LPG", "LPG FOLLOW", P_LPG)};
/* SEL's RES MACHINE: MONO2K's FX-CHORUS machine, the timbre's own effect after TIME (renamed and on SEL: the owner's) */
/* SEL RES (0.9.3, the owner's: one page, DEL burnt at its shortest): the swing's depth and speed, the loop, the tone */
static const kn_t K_CHOR1[4] = {KD("DEP", "RES DEPTH", P_CDEP), KD("SPD", "RES SPEED", P_CSPD), KB("FB", "RES FEEDBACK", P_CFB),
                                KD("LP", "RES TONE", P_CLP)};   /* (its MIX: RES SEND on ENV 4/4, 0.9.1) */
/* AGIT (0.9.1, the owner's: DCY burnt, the four destinations on one page; 0.9.3 KTRK burnt, AUD on 1/2): 1/2 its shape,
 * MODE and AUD, 2/2 where it goes */
static const kn_t K_AGIT1[4] = {KD("SPD", "SPEED", P_ASPD), KB("ANGL", "ANGLE", P_ANGL),
                                {"MODE", "AGIT MODE", K_ENUM, W_KIT, P_AGAT, F_AMODE, 5, O_AMODE},   /* (GATE + LOOP) */
                                KD("AUD", "AGIT AUDIO", P_AAUD)};   /* (from 3/3 in MODE's place; KTRK burnt: AGIT two pages) */
/* (its third, the machine's own (0.9.3, the owner's: TUNE there was PIT twice; then "ACT is not obvious": OSC on every
 * machine, the caption naming its knob; MODAL's MATR, a weightier one than DCAY): SPIGA's ACTV, MODAL's MATR, SWARM's
 * SPRD, WSHP's FOLD -- m2k_dsp.c's agit_block) */
#define K_AGIT2_M(l, nm) {KB("FLT", "AGIT > FILT", P_AFLT), KB("TIM", "AGIT > TIME", P_ATIM), KB(l, nm, P_AACT),                           KB("PIT", "AGIT > PITCH", P_APIT)}
static const kn_t K_AGIT2[M_COUNT][4] = {[M_SPIGA] = K_AGIT2_M("OSC", "AGIT > OSC ACTV"),
                                         [M_MODAL] = K_AGIT2_M("OSC", "AGIT > OSC MATERIAL"),
                                         [M_SWARM] = K_AGIT2_M("OSC", "AGIT > OSC SPREAD"),
                                         [M_WSHP] = K_AGIT2_M("OSC", "AGIT > OSC FOLD")};
/* ARP (0.9.2, the owner's: arp back, on ARP's own page; ARP's one page since 0.9.3, AGIT on LFO): the timbre's arp in the pattern (its MODE SPD
 * RNG, and GATE: a note's share of its time); ARP twice its HOLD */
static const kn_t K_ARP[4] = {{"MODE", "ARP MODE", K_ENUM, W_GTRK, G_AMD1, F_OPT, 6, O_AMOD},
                              {"SPD", "ARP SPEED", K_ENUM, W_GTRK, G_ASP1, F_OPT, 4, O_ASPD},
                              {"RNG", "ARP RANGE", K_ENUM, W_GTRK, G_ARN1, F_OPT, 4, O_ARNG},
                              {"GATE", "ARP GATE", K_DIAL, W_GTRK, G_AGT1, F_PCT, 0, 0}};
static const kn_t K_LFO[4] = {KE("SPD", "LFO SPEED", P_LSPD, O_DIV, DIV_N), KE("WAVE", "LFO WAVE", P_LWAV, O_WAVE, WAVE_N),
                              {"DEST", "LFO DEST", K_ENUM, W_KIT, P_LDST, F_DEST, MOD_N, 0}, KB("DPTH", 0, P_LDPT)};
static const kn_t K_SNH[4] = {KE("RATE", "S+H RATE", P_SRAT, O_DIV, DIV_N), KD("SLEW", "SLEW", P_SSLW),
                              {"DEST", "S+H DEST", K_ENUM, W_KIT, P_SDST, F_DEST, MOD_N, 0}, KB("DPTH", 0, P_SDPT)};
static const kn_t K_HOME[4] = {{"LEN", "LENGTH", K_BOX, W_GTRK, G_TLEN1, F_LEN, 64, 0},
                               {"SPD", "SPEED", K_ENUM, W_GTRK, G_SPD1, F_OPT, 7, O_SPD},
                               {"PROB", "CHANCE", K_DIAL, W_GTRK, G_TPRB1, F_PROB, 15, 0},
                               KD("GLID", "GLIDE", P_PORT)};   /* (from ENV 2/4: 0.9.1, the owner's) */
#define GB(l, nm, g) {l, nm, K_BIP, W_GLOB, g, F_BIP, 0, 0}
#define GD(l, nm, g) {l, nm, K_DIAL, W_GLOB, g, F_NUM, 0, 0}
#define GE(l, nm, g, o, n) {l, nm, K_ENUM, W_GLOB, g, F_OPT, n, o}
#define KS(l, nm, s, o, n) {l, nm, K_ENUM, W_SET, s, F_OPT, n, o}
/* HOME 3/3 XMOD (0.9.1, the owner's: A B C and MIX, the pans burnt): how far each timbre's pitch is moved by the others,
 * and how far all of it goes (MIX 0: none) */
static const kn_t K_MIX[4] = {GD("A", "XMOD A", G_XMA1), GD("B", "XMOD B", G_XMA1 + 1), GD("C", "XMOD C", G_XMA1 + 2),
                              GD("D", "XMOD D", G_XMA1 + 3)};   /* (0.9.3, the owner's: a knob a timbre, its send and its
                                                                  * return in one; MIX burnt; all 0, none) */
/* FX's reverb (0.3: more room, a second page) and the bus's crunch and drive on a page of their own */
static const kn_t K_VERB[4] = {{"DCAY", "REVERB DECAY", K_DIAL, W_GLOB, G_VERB, F_RVS, 0, 0}, GD("DAMP", "DAMPING", G_DAMP),
                               GD("SIZE", "ROOM SIZE", G_RSIZ), GD("PRE", "PRE DELAY", G_RPRE)};
static const kn_t K_VERB2[4] = {GD("DIFF", "DIFFUSION", G_RDIF), GD("MOD", "MODULATION", G_RMOD), GD("ADPC", "ADPCM", G_ADPC),
                                GD("DRIV", "DRIVE", G_DRIV)};
static const kn_t K_GLUE[4] = {{"GLUE", "GLUE", K_ENUM, W_GLOB, G_GAMT, F_OPT, 2, O_OFFON}, GD("AMT", "GLUE AMOUNT", G_GKEEP),
                               {"MIX", "GLUE MIX", K_DIAL, W_GLOB, G_GMIX, F_PCT, 0, 0}, GE("POS", "GLUE PLACE", G_GPOS, O_POSTPRE, 2)};
static const kn_t K_VELNS[4] = {GE("SRC", "VELNS SOURCE", G_VSRC, O_VSRC, VSRC_N), GD("TONE", "SOURCE TONE", G_VTON), {"DPTH", "VELNS DEPTH", K_DIAL, W_GTRK, G_VDP1, F_NUM, 0, 0},
                                GD("SAT", "SATURATION", G_VSAT)};   /* (POS burnt: always before the filter, 0.9.1) */
static const kn_t K_GTIME[4] = {{"BPM", "TEMPO", K_BOX, W_GLOB, G_TMPO, F_BPM, 225, 0}, {"SWNG", "SWING", K_DIAL, W_GLOB, G_SWNG, F_SWNG, 0, 0},
                                KS("SYNC", "SYNC IN", S_SYNI, O_SYNI, 4), KS("CLKO", "CLOCK OUT", S_SYNO, O_OFFON, 2)};
/* GLO SET (0.9.3, the owner's: SET and PLAY one page): the lights, the notes out, the mutes' timing, the CPU's messages */
static const kn_t K_GSET[4] = {KS("LEDS", "LED GRID INDICATION", S_BEAT, O_OFFON, 2),   /* (0.9.6: the keys' on/off burnt) */ KS("NOTO", "NOTES OUT", S_NOTO, O_OFFON, 2),
                               KS("MUTE", "MUTES", S_MUTQ, O_MUTQ, 2), KS("CPU", "CPU MESSAGES", S_CPUM, O_OFFON, 2)};   /* (MOTN burnt: the owner) */
/* GLO MIDI (0.9.3, the owner's: MIDI and IN one page): A's channel (B C D the next ones, on the picture), where the
 * notes and the CCs come from, TRS THRU */
static const kn_t K_GMIDI[4] = {{"CH", "CHANNEL A", K_BOX, W_SET, S_MCH, F_CH, 0, 0}, KS("NOTE", "NOTES FROM", S_NTIN, O_NTIN, 4),
                                KS("CC", "CCS FROM", S_CCIN, O_NTIN, 4), KS("THRU", "TRS THRU", S_THRU, O_OFFON, 2)};
/* HOME 2/3 MIX, GLO MIX before 0.9.3 (0.9.1, the owner's): the timbres' levels and the master's trim (before MASTER; the soft limiter after it) */
#define TV(l, nm, t) {l, nm, K_DIAL, W_TVOL, t, F_NUM, 0, 0}
static const kn_t K_GMIX[4] = {TV("A", "VOLUME A", 0), TV("B", "VOLUME B", 1), TV("C", "VOLUME C", 2),
                               TV("D", "VOLUME D", 3)};   /* (MSTR burnt: 0.9.3, the owner's; each the timbre's ENV VOL
                                                               * itself, the fader burnt: 0.9.3, the owner's) */   /* (the sync's on GLO TIME: SYNC, CLKO) */

#define SPAN_MAX 8                     /* a long note: 8 steps at most (the keys' and LEN's) */
/* GRID: the selected step's note, its gate (a GATE lock), its chance and its condition (one field: the last set) */
static const kn_t K_GRID[4] = {{"NOTE", "NOTE", K_BOX, W_STEP, 0, F_NUM, 0, 0}, {"LEN", "NOTE LENGTH", K_BOX, W_STEP, 1, F_NUM, 0, 0},
                               {"PROB", "CHANCE", K_DIAL, W_STEP, 2, F_NUM, 0, 0}, {"COND", "CONDITION", K_BOX, W_STEP, 3, F_NUM, 0, 0}};
static const uint8_t PROBS[10] = {C_ALWAYS, C_P90, C_P75, C_P60, C_P50, C_P40, C_P33, C_P25, C_P12, C_P10};
static const uint8_t PROB_V[10] = {100, 90, 75, 60, 50, 40, 33, 25, 12, 10};
static const uint8_t CONDS[16] = {C_ALWAYS, C_1_2, C_2_2, C_1_3, C_2_3, C_3_3, C_1_4, C_2_4, C_3_4, C_4_4, C_1ST, C_N1ST, C_PRE,
                                  C_NPRE, C_FILL, C_NFILL};
static const char *const COND_N[16] = {"-", "1:2", "2:2", "1:3", "2:3", "3:3", "1:4", "2:4", "3:4", "4:4", "1ST", "!1ST", "PRE",
                                       "!PRE", "FILL", "!FIL"};

/* PRESETS: LIST (the slot); NAME: SLOT CURS CHAR CAT (W_UI: the UI's own) */
static const kn_t K_PRESETS[4] = {KN0, KN0, KN0, KN0};   /* (the owner's: no knob, PRESETS turns the list) */
static const kn_t K_NAME[4] = {{"SLOT", "SLOT", K_BOX, W_UI, 1, F_NUM, 0, 0}, {"CURS", "CURSOR", K_BOX, W_UI, 2, F_NUM, 0, 0},
                               {"CHAR", "CHARACTER", K_BOX, W_UI, 3, F_NUM, 0, 0}, {"CAT", "CATEGORY", K_BOX, W_UI, 4, F_NUM, 0, 0}};
static const char NCHARS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.";

/* the pages, by section (a section's button again: its next page) */
enum { PG_HOME, PG_GMIX, PG_MIX, PG_TONE1, PG_TONE2, PG_NAME, PG_AHD, PG_FILT, PG_FILT2, PG_SEND, PG_TIME1, PG_TIME2, PG_CHOR1, PG_LFO, PG_SNH,
       PG_AGIT1, PG_AGIT2, PG_ARP, PG_VERB, PG_GLUE, PG_VELNS, PG_VERB2, PG_GTIME, PG_GSET, PG_GMIDI, PG_GRID, PG_PRESETS, PG_N };
enum { SEC_HOME, SEC_TONE, SEC_AHD, SEC_TIME, SEC_ARP, SEC_LFO, SEC_FX, SEC_GLO, SEC_SEQ, SEC_PRE, SEC_N };
enum { KM_KEYS, KM_GRID };   /* (no PADS: two mono synths, nothing to hit as drums) */
static const struct { uint8_t first, n, btn; } SEC[SEC_N] = {
    [SEC_HOME] = {PG_HOME, 3, B_HOME}, [SEC_TONE] = {PG_TONE1, 3, B_EDIT}, [SEC_AHD] = {PG_AHD, 4, B_ENV},
    [SEC_TIME] = {PG_TIME1, 3, B_SEL}, [SEC_ARP] = {PG_ARP, 1, B_ARP}, [SEC_LFO] = {PG_LFO, 4, B_LFO},   /* (AGIT on LFO: 0.9.3, the owner's) */
    [SEC_FX] = {PG_VERB, 4, B_FX}, [SEC_GLO] = {PG_GTIME, 3, B_GLO}, [SEC_SEQ] = {PG_GRID, 1, B_SEQ}, [SEC_PRE] = {PG_PRESETS, 1, B_COUNT},
};
/* a page: its section, its crumb (after the machine's name on a timbre's page, after the section's own elsewhere), a
 * timbre's (the badge, the machine's name) or the pattern's, its knobs */
static const struct { uint8_t sec; const char *crumb; uint8_t timbre; const kn_t *k; } PG[PG_N] = {
    [PG_HOME] = {SEC_HOME, "HOME", 1, K_HOME},      [PG_GMIX] = {SEC_HOME, "MIX", 0, K_GMIX},   /* (from GLO: 0.9.3, the owner's) */
    [PG_MIX] = {SEC_HOME, "XMOD", 0, K_MIX},
    [PG_TONE1] = {SEC_TONE, "TONE", 1, 0},          [PG_TONE2] = {SEC_TONE, "TONE", 1, 0},
    [PG_AHD] = {SEC_AHD, "AHD", 1, K_AHD},        [PG_SEND] = {SEC_AHD, "SEND", 1, K_SEND},
    [PG_FILT] = {SEC_AHD, "FILT", 1, K_FILT},      [PG_FILT2] = {SEC_AHD, "FILT", 1, K_FILT2},
    [PG_TIME1] = {SEC_TIME, "TIME", 1, K_TIME1},    [PG_TIME2] = {SEC_TIME, "TIME", 1, K_TIME2},
    [PG_AGIT1] = {SEC_LFO, "AGIT", 1, K_AGIT1},     [PG_AGIT2] = {SEC_LFO, "AGIT", 1, K_AGIT2[M_SPIGA]},
    [PG_ARP] = {SEC_ARP, "ARP", 1, K_ARP},
    [PG_LFO] = {SEC_LFO, "LFO", 1, K_LFO},          [PG_SNH] = {SEC_LFO, "S+H", 1, K_SNH},
    [PG_CHOR1] = {SEC_TIME, "RES", 1, K_CHOR1},     /* (the timbre's: on SEL, the owner's) */
    [PG_VERB] = {SEC_FX, "VERB", 0, K_VERB},        [PG_VERB2] = {SEC_FX, "VERB", 0, K_VERB2},
    [PG_GLUE] = {SEC_FX, "GLUE", 0, K_GLUE},
    [PG_VELNS] = {SEC_FX, "VELNS", 0, K_VELNS},
    [PG_GTIME] = {SEC_GLO, "TIME", 0, K_GTIME},     [PG_GSET] = {SEC_GLO, "SET", 0, K_GSET},
    [PG_GMIDI] = {SEC_GLO, "MIDI", 0, K_GMIDI},
    [PG_GRID] = {SEC_SEQ, "PAGE", 1, K_GRID},
    [PG_PRESETS] = {SEC_PRE, "PRESETS", 1, K_PRESETS},
    [PG_NAME] = {SEC_TONE, "SAVE", 1, K_NAME},          /* EDIT 3/3: the preset saved (the owner's, 2026-12-01) */
};
static const char *const SEC_NAME[SEC_N] = {"HOME", "", "", "", "", "", "FX", "GLO", "GRID", "PRESETS"};

static struct {
    uint8_t last[SEC_N];               /* each section's page last shown */
    uint8_t cap[PG_N];                 /* each page's knob last turned: its caption */
    int8_t edit;                       /* the knob being turned (its label inverted), -1 none */
    uint32_t edit_t;
} pg;

static void pages_reset(void)
{
    m_set(&pg, 0, sizeof pg);
    pg.edit = -1;
    ui.gheld = -1;
    ui.layer = 0xFF;
}

static const kn_t *page_knobs(int page)
{
    if (page == PG_GRID && !ui.nheld) return K_HOME;    /* GRID: its knobs a held step's, HOME's without one (0.9.1, the owner's) */
    if (page == PG_TONE1 || page == PG_TONE2) return K_TONE[PAT(cur_pat)->machine[ui.trk] % M_COUNT][page - PG_TONE1];
    if (page == PG_AGIT2) return K_AGIT2[PAT(cur_pat)->machine[ui.trk] % M_COUNT];
    return PG[page].k;
}

/* ----------------------------------------------------------------------------------- a knob's value */
/* a choice's value: the middle of its share of 0..127 */
static inline uint8_t kn_enc(int i, int n) { return (uint8_t)((i * 128 + 64) / n); }

static int kn_top(const kn_t *k) { return k->fmt == F_OPT || k->fmt == F_DEST || k->fmt == F_AMODE ? 127 : k->n ? k->n : 127; }

static uint8_t *kn_ref(const kn_t *k)
{
    m2k_pattern_t *p = PAT(cur_pat);
    switch (k->where) {
    case W_KIT: return &p->kit[ui.trk][k->idx];
    case W_GLOB: return &p->glob[k->idx];
    case W_GTRK: return &p->glob[k->idx + ui.trk];
    case W_TVOL: return &p->kit[k->idx][P_VOL];
    default: return &store_.set[k->idx];
    }
}
/* a timbre's parameter as its knob shows it: a held step's lock over the sound in GRID (shown_kit) */
static int kit_shown(int prm)
{
    const m2k_pattern_t *p = PAT(cur_pat);
    if (ui.kmode == KM_GRID && ui.nheld) { const int li = lock_find(ui.trk, ui.held[0], prm); if (li >= 0) return p->lock[li].val; }
    else if (sq.rec && sq.playing) return trk[ui.trk].eff[prm];   /* recording: the value heard, what a turn writes to the
                                                                    * step's lock -- not the sound's */
    return p->kit[ui.trk][prm];
}
/* FILT ENV both ways (0.9.3, the owner's): stored 0..127 up (as every sound saved before), 128..254 down 1..127; its
 * knob 0..254, 127 none */
static inline int envb_knob(int s) { return s <= 127 ? 127 + s : 254 - s; }
static inline int envb_store(int v) { return v >= 127 ? v - 127 : 254 - v; }
static inline int envb_val(int s) { return s <= 127 ? s : 127 - s; }   /* -127..127 */
static int kn_get(const kn_t *k)
{
    if (k->where == W_STEP || k->where == W_UI) return 0;
    if (k->fmt == F_DB) return (*kn_ref(k) + 96) & 127;   /* (MSTR: stored 96 off, an old store's 0 its 0 dB) */
    const int v = k->where == W_KIT ? kit_shown(k->idx) : *kn_ref(k);
    return k->fmt == F_ENVB ? envb_knob(v) : v;
}
static void preset_to(int n);
static int nchar_at(int c) { for (int i = 0; NCHARS[i]; i++) if (NCHARS[i] == c) return i; return 0; }
static void slot_text(char *o, int n) { o[0] = (char)('0' + (n + 1) / 10); o[1] = (char)('0' + (n + 1) % 10); o[2] = 0; }
static void ui_text(int f, char *o)
{
    switch (f) {
    case 0: slot_text(o, ui.pre); return;
    case 1: slot_text(o, ui.nslot); return;
    case 2: s_int(o, ui.ncur + 1); return;
    case 3: o[0] = ui.nbuf[ui.ncur] == ' ' ? '_' : ui.nbuf[ui.ncur]; o[1] = 0; return;
    default: s_cpy(o, CAT_N[ui.ncat]); return;
    }
}
static void ui_turn(int f, int d)
{
    const int dir = d > 0 ? 1 : -1;
    switch (f) {
    case 0: preset_to(CLAMP(ui.pre + dir, 0, M2K_SOUNDS - 1)); return;
    case 1: ui.nslot = (uint8_t)CLAMP(ui.nslot + dir, 0, M2K_SOUNDS - 1); return;
    case 2: ui.ncur = (uint8_t)CLAMP(ui.ncur + dir, 0, 9); return;
    case 3: { const int n = (int)sizeof NCHARS - 1; ui.nbuf[ui.ncur] = NCHARS[(nchar_at(ui.nbuf[ui.ncur]) + dir + n) % n]; return; }
    default: ui.ncat = (uint8_t)CLAMP(ui.ncat + dir, 1, CAT_COUNT - 1); return;
    }
}

static m2k_step_t *gstep(void) { return &PAT(cur_pat)->step[ui.trk][ui.gsel]; }
static int idx_of(const uint8_t *a, int n, int v) { for (int i = 0; i < n; i++) if (a[i] == v) return i; return -1; }
static int step_gate(void)
{
    int i = lock_find(ui.trk, ui.gsel, P_GATE);
    return i >= 0 ? PAT(cur_pat)->lock[i].val : PAT(cur_pat)->kit[ui.trk][P_GATE];
}
static void note_name(char *o, int n)
{
    static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    s_int(s_cpy(o, NN[n % 12]), n / 12 - 1);
}
static void step_text(int f, char *o)
{
    const m2k_step_t *st = gstep();
    int p = idx_of(PROBS, 10, st->cond), c = idx_of(CONDS, 16, st->cond);
    if (!(st->flags & ST_TRIG) && f != 2) { s_cpy(o, "--"); return; }   /* (no trig there: nothing to say) */
    switch (f) {
    case 0: note_name(o, st->note); return;
    case 1: { int g = step_gate(); if (g < 16) s_cpy(s_int(o, g), "/16"); else s_cpy(s_int(o, g >= 127 ? 8 : g / 16), " ST"); return; }   /* (a whole
                                                                         * step and on: steps, "ST", not a step's number) */
    case 2: s_cpy(s_int(o, p >= 0 ? PROB_V[p] : 100), "%"); return;
    default: s_cpy(o, c >= 0 ? COND_N[c] : "-"); return;
    }
}
static void step_turn(int f, int d)
{
    m2k_step_t *st = gstep();
    const int dir = d > 0 ? 1 : -1;
    switch (f) {
    case 0: st->note = (uint8_t)CLAMP(st->note + d, 0, 127); break;
    case 1: {                          /* by sixteenths under a step, then by whole steps, 8 at most: as the keys set a long
                                        * note (span_tap: GATE n x 16, HOLD 127), the same lock */
        const int g = step_gate(), w = g >= 127 ? 8 : g / 16;
        int n = g < 16 || (g == 16 && d < 0) ? g + d : (w + dir) * 16;
        if (g < 16 && n > 16) n = 16;
        if (n > SPAN_MAX * 16) { n = SPAN_MAX * 16; toast("MAX LENGTH 8", "STEPS"); ui.toast_gold = 1; }
        n = CLAMP(n, 1, 127);
        lock_set(ui.trk, ui.gsel, P_GATE, n);
        const int h = lock_find(ui.trk, ui.gsel, P_HOLD);
        if (n >= 16) lock_set(ui.trk, ui.gsel, P_HOLD, 127);
        else if (h >= 0 && PAT(cur_pat)->lock[h].val == 127) PAT(cur_pat)->lock[h].trk = 0xFF;
        lockmap_build();
        break;
    }
    case 2: { int p = idx_of(PROBS, 10, st->cond); st->cond = PROBS[CLAMP((p < 0 ? 0 : p) + dir, 0, 9)]; break; }
    default: { int c = idx_of(CONDS, 16, st->cond); st->cond = CONDS[CLAMP((c < 0 ? 0 : c) + dir, 0, 15)]; break; }
    }
}
static int kn_choice(const kn_t *k) { int n = k->fmt == F_DEST ? MOD_N : k->n; return (kn_get(k) * n) >> 7; }
/* AGIT's MODE of its two bytes (GATE thirds, LOOP), and back */
static int amode_of(int gate, int loop) { const int g = (gate * 3) >> 7; return g && loop < 64 ? g + 2 : g; }
static void amode_bytes(int m, int *gate, int *loop)
{
    *gate = kn_enc(m > 2 ? m - 2 : m, 3);
    *loop = m > 2 ? 0 : 127;
}

/* GLUE's ON / OFF: its amount kept while off (G_GKEEP) */
static void glue_set(int on)
{
    uint8_t *g = PAT(cur_pat)->glob;
    if (on && !g[G_GAMT]) g[G_GAMT] = g[G_GKEEP] ? g[G_GKEEP] : 50;   /* (50 by default: the owner's, 0.3) */
    if (!on && g[G_GAMT]) { g[G_GKEEP] = g[G_GAMT]; g[G_GAMT] = 0; }
}

static void kn_turn(const kn_t *k, int d)
{
    if (k->icon == K_NONE || k->where == W_RO) return;
    if (k->where == W_STEP) { step_turn(k->idx, d); return; }
    if (k->where == W_UI) { ui_turn(k->idx, d); return; }
    uint8_t *v = kn_ref(k);
    if (k->where == W_GLOB && k->idx == G_GAMT) { glue_set(d > 0); return; }
    if (k->where == W_GLOB && k->idx == G_GKEEP) {     /* AMT: GLUE's amount, on or kept */
        uint8_t *g = PAT(cur_pat)->glob;
        uint8_t *a = g[G_GAMT] ? &g[G_GAMT] : &g[G_GKEEP];
        *a = (uint8_t)CLAMP(*a + d, 1, 127);
        return;
    }
    int nv;
    if (k->fmt == F_OPT || k->fmt == F_DEST) {
        int n = k->fmt == F_DEST ? MOD_N : k->n;
        nv = kn_enc(CLAMP(kn_choice(k) + (d > 0 ? 1 : -1), 0, n - 1), n);
    } else if (k->fmt == F_LEN) nv = CLAMP((*v ? *v : seq_len()) + d, 1, 64);   /* (its own length from the one it plays) */
    else if (k->fmt == F_DB) { *v = (uint8_t)((CLAMP(kn_get(k) + d, 0, 127) - 96) & 127); return; }
    else if (k->fmt == F_PROB) nv = CLAMP(*v - d, 0, kn_top(k));   /* (0 is 100 %: right is more, 0.9.2 the owner's) */
    else if (k->fmt == F_ENVB) nv = envb_store(CLAMP(envb_knob(*v) + d, 0, 254));
    else nv = CLAMP(*v + d, 0, kn_top(k));
    *v = (uint8_t)nv;
    if (k->where == W_KIT) trk[ui.trk].eff[k->idx] = (uint8_t)nv;
    if (k->where == W_TVOL) trk[k->idx].eff[P_VOL] = (uint8_t)nv;   /* (heard at once, as ENV's VOL) */
}

/* a knob's dial, 0..256 of its sweep */
static int kn_pos(const kn_t *k)
{
    if (k->where == W_UI) return ui.pre * 256 / (M2K_SOUNDS - 1);
    if (k->where == W_STEP) { int p = idx_of(PROBS, 10, gstep()->cond); return (9 - (p < 0 ? 0 : p)) * 256 / 9; }
    int v = kn_get(k);
    if (k->where == W_GLOB && k->idx == G_GKEEP) { const uint8_t *g = PAT(cur_pat)->glob; v = g[G_GAMT] ? g[G_GAMT] : g[G_GKEEP]; }
    if (k->fmt == F_PROB) return (15 - v) * 256 / 15;
    return v * 256 / kn_top(k);
}

/* is it moved by the timbre's LFO or S+H (a depth on it)? */
static int kn_moved(const kn_t *k)
{
    if (k->where != W_KIT) return 0;
    const uint8_t *kit = PAT(cur_pat)->kit[ui.trk];
    return (MOD_DEST[(kit[P_LDST] * MOD_N) >> 7] == k->idx && kit[P_LDPT] != 64) ||
           (MOD_DEST[(kit[P_SDST] * MOD_N) >> 7] == k->idx && kit[P_SDPT] != 64);
}

/* a destination's name: the machine's own as its TONE pages call it */
static const char *dest_name(int i)
{
    int p = MOD_DEST[i];
    if (p == 0xFF) return "-";
    if (p < P_SYN + 8) {
        const kn_t *k = &K_TONE[PAT(cur_pat)->machine[ui.trk] % M_COUNT][p >= P_SYN + 4][(p - P_SYN) & 3];
        return k->lab ? k->lab : "-";
    }
    static const struct { uint8_t p; const char *s; } N[] = {
        {P_ATK, "ATK"}, {P_HOLD, "HOLD"}, {P_DEC, "DEC"}, {P_VOL, "VOL"}, {P_TIME, "TIME"}, {P_TDCY, "DCAY"},
        {P_TFLT, "FILT"}, {P_ABSB, "ABSB"}, {P_DSND, "TSND"}, {P_FINE, "FINE"}, {P_TBAS, "BASE"}, {P_SELF, "SELF"},
        {P_SQZ, "SQZ"}, {P_LEVL, "LEVL"}, {P_PTCH, "PTCH"}, {P_FCUT, "CUT"}, {P_FRES, "RES"}};
    for (unsigned j = 0; j < sizeof N / sizeof *N; j++) if (N[j].p == p) return N[j].s;
    return "-";
}

/* a knob's value as the caption and its box say it */
static void kn_text(const kn_t *k, char *o)
{
    if (k->where == W_STEP) { step_text(k->idx, o); return; }
    if (k->where == W_UI) { ui_text(k->idx, o); return; }
    int v = kn_get(k);
    switch (k->fmt) {
    case F_BIP: if (v > 64) *o++ = '+'; s_int(o, v - 64); return;
    case F_ENVB: if (v > 127) *o++ = '+'; s_int(o, v - 127); return;
    case F_AMODE: s_cpy(o, O_AMODE[amode_of(kit_shown(P_AGAT), kit_shown(P_ALOOP))]); return;
    case F_OPT:
        if (k->where == W_GLOB && k->idx == G_GAMT) { s_cpy(o, PAT(cur_pat)->glob[G_GAMT] ? "ON" : "OFF"); return; }
        s_cpy(o, k->opt[kn_choice(k)]);
        return;
    case F_DEST: s_cpy(o, dest_name(kn_choice(k))); return;
    case F_INF: if (v == 127) { s_cpy(o, "INF"); return; } break;
    case F_HOLD: if (v == 127) { s_cpy(o, "NOTE"); return; } break;
    case F_PROB: s_cpy(s_int(o, PROB_PCT[v & 15]), "%"); return;
    case F_LEN: s_int(o, v ? v : seq_len()); return;
    case F_BPM: s_int(o, 30 + v); return;
    case F_SWNG: s_cpy(s_int(o, 50 + (v * 25) / 127), "%"); return;
    case F_CH: s_int(o, 1 + ((v * 16) >> 7)); return;
    case F_CHB: s_int(o, 1 + ((((v * 16) >> 7) + 1) & 15)); return;
    case F_CHC: s_int(o, 1 + ((((v * 16) >> 7) + 2) & 15)); return;
    case F_CHD: s_int(o, 1 + ((((v * 16) >> 7) + 3) & 15)); return;
    case F_DB: {                                     /* MSTR: 6 dB a 32 steps from 96, tenths */
        if (!v) { s_cpy(o, "-INF"); return; }
        int t = (v - 96) * 60 / 32;
        if (t > 0) *o++ = '+'; else if (t < 0) { *o++ = '-'; t = -t; }
        o = s_int(o, t / 10); *o++ = '.'; o = s_int(o, t % 10);
        s_cpy(o, " DB");
        return;
    }
    case F_PCT: s_cpy(s_int(o, (v * 100 + 63) / 127), "%"); return;   /* (GLUE's MIX: the owner's 50 %) */
    case F_RVS: {                                    /* the reverb's RT60 (the mockup's "4.2 S"): tenths under 10 s */
        int ms = T_RV_MS[v & 127];                   /* (0.3: x SIZE's share of the room, up to x3: m2k_fx.c) */
        if (ms) { const int sz = 2048 + PAT(cur_pat)->glob[G_RSIZ] * 80; ms = (ms * (sz > 12288 ? 12288 : sz)) >> 12;   /* (65535 x 12288 < 2^30: a word) */ }
        if (!ms) { s_cpy(o, "OFF"); return; }
        if (ms < 9950) { o = s_int(o, (ms + 50) / 1000); *o++ = '.'; o = s_int(o, (ms + 50) / 100 % 10); }
        else o = s_int(o, (ms + 500) / 1000);
        s_cpy(o, " S");
        return;
    }
    default: break;
    }
    if (k->where == W_GLOB && k->idx == G_GKEEP) { const uint8_t *g = PAT(cur_pat)->glob; v = g[G_GAMT] ? g[G_GAMT] : g[G_GKEEP]; }
    s_int(o, v);
}

static void kn_name(const kn_t *k, char *o)
{
    if (k->name) { s_cpy(o, k->name); return; }
    const kn_t *d = k->idx == P_LDPT ? &K_LFO[2] : &K_SNH[2];          /* the depth: "LFO > " its destination */
    s_cpy(s_cpy(o, k->idx == P_LDPT ? "LFO > " : "S+H > "), dest_name(kn_choice(d)));
}

/* ------------------------------------------------------------------------------------------ the drawing */
static void ring(int cx, int cy, int r)
{
    int x = r, y = 0, e = 1 - r;
    while (x >= y) {
        px(cx + x, cy + y, 1); px(cx + y, cy + x, 1); px(cx - y, cy + x, 1); px(cx - x, cy + y, 1);
        px(cx - x, cy - y, 1); px(cx - y, cy - x, 1); px(cx + y, cy - x, 1); px(cx + x, cy - y, 1);
        y++;
        if (e < 0) e += 2 * y + 1;
        else { x--; e += 2 * (y - x) + 1; }
    }
}

/* knob icon: - (a ring and its pointer, -135 .. +135 degrees) +; a centred one marked at the top */
static void dial(int cx, int cy, int pos, int bip)
{
    ring(cx, cy, 8);
    uint32_t ph = (uint32_t)((-135 * 256 + 270 * pos) * 46603);     /* degrees Q8 to a turn's 2^32 */
    int32_t s = sinp(ph), c = sinp(ph + 0x40000000u);
    line(cx, cy, cx + (7 * s) / 32767, cy - (7 * c) / 32767, 1);
    hline(cx - 15, cy + 6, 3, 1);
    hline(cx + 13, cy + 6, 5, 1);
    vline(cx + 15, cy + 4, 5, 1);
    if (bip) px(cx, cy - 10, 1);
}

static void box_text(int cx, int cy, const char *s)
{
    int w = text_w(&F_S, s, 0) + 10;
    if (w < 40) w = 40;
    rframe(cx - w / 2, cy - 9, w, 19, 1, 1);
    text_c(&F_S, cx, TY(cy - 5), s, TX_INK, 0);
}

static void knob_row(const kn_t *k)
{
    char o[24];
    for (int i = 0; i < 4; i++) {
        const int cx = 30 + 60 * i;
        if (k[i].icon == K_NONE) { pen(COL_DIM); text_c(&F_S, cx, TY(LAB_Y), "-", TX_INK, 0); continue; }
        const int over = k[i].where == W_UI && k[i].idx == 1 && snd[ui.nslot].name[0];   /* NAME's SLOT taken: gold
                                                                         * (the mockup's overwrite) */
        pen(kn_moved(&k[i]) || over ? COL_GOLD : COL_BONE);
        if (k[i].icon == K_DIAL || k[i].icon == K_BIP) dial(cx, ICON_Y, kn_pos(&k[i]), k[i].icon == K_BIP);
        else { kn_text(&k[i], o); box_text(cx, ICON_Y, o); }
        if (kn_moved(&k[i]) && k[i].icon != K_ENUM && k[i].icon != K_BOX) { ring(cx, ICON_Y, 11); ring(cx, ICON_Y, 12); }   /* (an LFO
                                                                         * or the S+H on it: a gold ring) */
        if (ui.link && k[i].where == W_KIT && idx_of(MOD_DEST, MOD_N, k[i].idx) > 0) {   /* LINK: what it can take, dashed gold */
            pen(COL_GOLD);
            for (int j = 0; j < 54; j += 4) { hline(cx - 27 + j, 17, 2, 1); hline(cx - 27 + j, 57, 2, 1); }
            for (int j = 0; j < 40; j += 4) { vline(cx - 27, 17 + j, 2, 1); vline(cx + 26, 17 + j, 2, 1); }
            pen(kn_moved(&k[i]) ? COL_GOLD : COL_BONE);
        }
        pen(COL_BONE);
        const int locked = ui.kmode == KM_GRID && ui.nheld && k[i].where == W_KIT && lock_find(ui.trk, ui.held[0], k[i].idx) >= 0;
        if (locked || (pg.edit == i && ui.now - pg.edit_t < 1500u)) {
            int w = text_w(&F_S, k[i].lab, 0) + 6;
            rfill(cx - w / 2, LAB_Y - 2, w, 14, 1);
            text_c(&F_S, cx, TY(LAB_Y), k[i].lab, TX_PAPER, 0);
        } else text_c(&F_S, cx, TY(LAB_Y), k[i].lab, TX_INK, 0);
    }
    pen(COL_DIM);
    dots_h(4, RULE_Y, M2K_W - 8);
    pen(COL_BONE);
}

static void caption(const char *name, const char *value, int gold)
{
    pen(COL_DIM);
    hline(4, CAP_Y - 6, M2K_W - 8, 1);
    pen(COL_BONE);
    text(&F_S, 4, TY(CAP_Y), name, TX_INK, 0);
    pen(gold ? COL_GOLD : COL_BONE);
    text_r(&F_S, M2K_W - 5, TY(CAP_Y), value, TX_INK, 0);
    pen(COL_BONE);
}

/* the page of 16 steps a timbre shows: where it plays, else its first */
static int view_page(int t)
{
    if (!sq.playing) return 0;
    int s = track_pos(t);
    return s < 0 ? 0 : s >> 4;
}

static void steps_row(int t)
{
    const m2k_pattern_t *p = PAT(cur_pat);
    const int vp = view_page(t), len = tlen_of(t), now = sq.playing ? track_pos(t) : -1;
    for (int i = 0; i < 16; i++) {
        const int x = 6 + i * 13 + (i >> 2) * 6, s = vp * 16 + i;
        if (s >= len) continue;
        const int trig = p->step[t][s].flags & ST_TRIG, lk = has_locks(t, s);
        if (s == now) { pen(COL_GOLD); rect(x, STEP_Y, 9, 9, 1); }
        else if (trig) { pen(COL_BONE); rect(x, STEP_Y, 9, 9, 1); }
        else { pen(COL_DIM); frame(x, STEP_Y, 9, 9, 1); }
        /* locks (marks): on a trig its top corner cut; alone (a trigless lock) the step underlined */
        if (lk && trig) { rect(x + 6, STEP_Y, 3, 1, 0); rect(x + 7, STEP_Y + 1, 2, 1, 0); rect(x + 8, STEP_Y + 2, 1, 1, 0); }
        else if (lk) { pen(COL_BONE); rect(x, STEP_Y + 11, 9, 2, 1); }
    }
    pen(COL_BONE);
}

static void pat_label(char *o, int n)
{
    o[0] = (char)('A' + n / 16);
    o[1] = (char)('0' + (n % 16 + 1) / 10);
    o[2] = (char)('0' + (n % 16 + 1) % 10);
    o[3] = 0;
}

static void header(void)
{
    char o[8];
    pen(COL_BONE);
    rect(0, 0, M2K_W, 17, 1);
    rframe(2, 2, 35, 13, 1, 0);
    pat_label(o, cur_pat);
    text_c(&F_S, 19, TY(5), o, TX_PAPER, 0);
    s_int(o, (int)seq_bpm());
    const int xb = 222 - text_r(&F_S, 222, TY(5), o, TX_PAPER, 0) - 8;
    for (int j = 0; j < 9; j++) vline(227 + j / 2, 4 + j / 2, 9 - 2 * (j / 2), 0);   /* the play mark */
    /* the tags between (0.3, the owner's): GRID while the keys are its steps, on any page (SEQ blinks off its page);
     * on TONE the knob that picks the machine */
    int x = 44;
    if (ui.kmode == KM_GRID) { rect(x, 3, 34, 11, 0); text_c(&F_S, x + 17, TY(5), "GRID", TX_INK, 0); x += 40; }
    if (sq.fill_latch) {                               /* FILL latched (0.5, the owner's): seen on every page, HOME and SEQ too */
        pen(COL_GOLD); rect(x, 3, 34, 11, 1); text_c(&F_S, x + 17, TY(5), "FILL", TX_PAPER, 0); pen(COL_BONE); x += 40;
    }
    if (ui.page == PG_TONE1 || ui.page == PG_TONE2) {
        const int w = text(&F_S, x, TY(5), "ALGO:", TX_PAPER, 0);
        if (x + w + 4 + text_w(&F_S, M_NAME[PAT(cur_pat)->machine[ui.trk] % M_COUNT], 0) < xb)
            text(&F_S, x + w + 4, TY(5), M_NAME[PAT(cur_pat)->machine[ui.trk] % M_COUNT], TX_PAPER, 0);
    }
}

static void footer(int page)
{
    char o[8];
    pen(COL_BONE);
    rect(0, FTR_Y, M2K_W, M2K_H - FTR_Y, 1);
    /* the timbre's pages of 16 (0.9.1, the owner's: "the four squares do nothing" -- they showed the page playing alone,
     * the first while stopped or 16 steps long): a square a page of its length, a dot where it has none; filled the
     * page in view (GRID's, else the one playing), a dot in the one playing when another is in view */
    const int pages = (tlen_of(ui.trk) + 15) / 16, play = sq.playing ? view_page(ui.trk) : -1;
    const int bar = ui.kmode == KM_GRID ? ui.gpage : play < 0 ? 0 : play;
    int x = 3;
    for (int i = 0; i < 4; i++, x += 11) {
        if (i >= pages) rect(x + 3, 229, 3, 3, 0);
        else if (i == bar) rect(x, 226, 9, 9, 0);
        else { frame(x, 226, 9, 9, 0); if (i == play) rect(x + 3, 229, 3, 3, 0); }
    }
    x += 3;
    /* the timbre's badge on every page (0.9.1, the owner's: which timbre is selected, seen everywhere) */
    const char *first = SEC_NAME[PG[page].sec];
    pen(COL_GOLD);
    rect(x, 224, 15, 14, 1);
    o[0] = (char)('A' + ui.trk); o[1] = 0;
    text_c(&F_S, x + 7, TY(227), o, TX_PAPER, 0);
    pen(COL_BONE);
    x += 18;
    if (PG[page].timbre)
        first = page == PG_HOME || page == PG_PRESETS ? 0 : page == PG_GRID ? "GRID" :
                M_NAME[PAT(cur_pat)->machine[ui.trk] % M_COUNT];
    const char *crumbs[2] = {first, PG[page].crumb};
    if (ui.link) { crumbs[0] = "LFO"; crumbs[1] = "LINK"; }
    for (int i = 0; i < 2; i++) {
        if (!crumbs[i] || !crumbs[i][0]) continue;
        {                                                  /* a mark before each (the badge's first) */
            for (int j = 0; j < 5; j++) vline(x + j, 226 + j, 9 - 2 * j, 0);
            x += 8;
        }
        x += text(&F_S, x, TY(227), crumbs[i], TX_PAPER, 0) + 4;   /* (text: its width) */
    }
    if (page == PG_GRID) s_int(s_cpy(s_int(o, ui.gpage + 1), "/"), (tlen_of(ui.trk) + 15) / 16);
    else if (page == PG_PRESETS) s_int(s_cpy(s_int(o, ui.pre + 1), "/"), M2K_SOUNDS);
    else s_int(s_cpy(s_int(o, page - SEC[PG[page].sec].first + 1), "/"), SEC[PG[page].sec].n);
    if (ui.link) s_cpy(o, "1/1");
    text_r(&F_S, M2K_W - 4, TY(227), o, TX_PAPER, 0);
}

/* HOME: the timbres' steps, a lane each (the page they play, their pages under it, their length) */
static void tline(int x0, int y0, int x1, int y1, int w);
#define HL_Y 64                        /* HOME's lanes: the first's top, each one's height (four: 0.9.3) */
#define HL_H 29
static void dframe(int x, int y, int w, int h)     /* a dotted frame (a muted lane's) */
{
    dots_h(x, y, w); dots_h(x, y + h - 1, w); dots_v(x, y + 1, h - 2); dots_v(x + w - 1, y + 1, h - 2);
}
static void home_lanes(void)
{
    const m2k_pattern_t *p = PAT(cur_pat);
    char o[8];
    for (int t = 0; t < M2K_TRACKS; t++) {
        const int y = HL_Y + t * HL_H, sel = t == ui.trk, len = tlen_of(t), vp = view_page(t);   /* (four: 0.9.3, the owner's) */
        const int now = sq.playing ? track_pos(t) : -1;
        /* muted (0.9.3, the owner's: seen at a glance, dim and dotted, an M): its letter and its steps dim, their frames
         * dotted, an M on its info row; a mute (or unmute) waiting for the bar, the M blinking */
        const int muted = p->mute >> t & 1, will = mute_will(t), mt = muted || will;
        o[0] = (char)('A' + t); o[1] = 0;
        if (sel) { pen(COL_GOLD); rfill(4, y, 22, 26, 1); text_c(&F_L, 15, y + 2, o, TX_PAPER, 0); }
        else if (mt) { pen(COL_DIM); dframe(4, y, 22, 26); text_c(&F_L, 15, y + 2, o, TX_INK, 0); }
        else { pen(COL_BONE); rframe(4, y, 22, 26, 2, 1); text_c(&F_L, 15, y + 2, o, TX_INK, 0); }
        for (int i = 0; i < 16; i++) {                /* (narrower since 0.9.3: the lane's numbers a column of their own) */
            const int x = 32 + i * 10 + (i >> 2) * 2, s = vp * 16 + i;
            if (s >= len) continue;
            if (s == now) { pen(COL_GOLD); rect(x, y, 8, 14, 1); }
            else if (p->step[t][s].flags & ST_TRIG) {
                pen(mt ? COL_DIM : COL_BONE); rect(x, y, 8, 14, 1);
                if (has_locks(t, s)) { rect(x + 4, y, 4, 2, 0); rect(x + 6, y + 2, 2, 2, 0); }   /* (its locks: a corner cut) */
            } else if (has_locks(t, s)) {          /* (a trigless lock: framed, a block at its foot) */
                pen(mt ? COL_DIM : COL_BONE); if (mt) dframe(x, y, 8, 14); else frame(x, y, 8, 14, 1); rect(x + 2, y + 9, 4, 3, 1);
            } else if (mt) { pen(COL_DIM); dframe(x, y, 8, 14); }
            else { pen(sel ? COL_BONE : COL_DIM); frame(x, y, 8, 14, 1); }
        }
        const int pages = (len + 15) / 16, px0 = mt ? 46 : 32;     /* (the page bars after the M) */
        for (int i = 0; i < pages && pages > 1; i++) { pen(i == vp ? COL_BONE : COL_DIM); rect(px0 + i * 26, y + 18, 22, 3, 1); }
        if (mt && (muted == will || (ui.now & 511) < 340)) { pen(COL_BONE); text(&F_S, 32, TY(y + 16), "M", TX_INK, 0); }
        /* the lane's numbers in a column of their own right of the steps (0.9.3, the owner's: they ran into the steps):
         * its length over its speed (no X), else its chance; both off their default, the chance a gold bar under them,
         * its length the share (the owner's pick, B) */
        pen(sel ? COL_BONE : COL_DIM);
        s_int(o, len);
        text_r(&F_S, M2K_W - 4, TY(y + 1), o, TX_INK, 0);
        const int sp = (p->glob[G_SPD1 + t] * 7) >> 7, pr = p->glob[G_TPRB1 + t] & 15;
        char q[8] = "";
        if (sp != 4) { char *e = s_cpy(q, O_SPD[sp]); e[-1] = 0; }   /* (1/2X: 1/2) */
        else if (pr) s_cpy(s_int(q, PROB_PCT[pr]), "%");
        if (q[0]) text_r(&F_S, M2K_W - 4, TY(y + 15), q, TX_INK, 0);
        if (pr && sp != 4) {
            rect(M2K_W - 38, y + 27, 34, 1, 1);
            pen(COL_GOLD); rect(M2K_W - 38, y + 26, 34 * PROB_PCT[pr] / 100, 2, 1);
        }
        const int gl = p->kit[t][P_PORT];                                             /* its glide (HOME's GLID): a slope */
        if (gl) tline(176, y + 26, 194, y + 25 - gl / 16, 2);                         /* (under the lane's last steps) */
    }
    pen(COL_BONE);
}

/* GRID: the page's 16 steps as pads, two rows of eight: a trig bone, none a dim frame, the playhead gold, the selected
 * one framed gold and underlined, a step with locks marked over it */
static void grid_pads(void)
{
    const m2k_pattern_t *p = PAT(cur_pat);
    const int t = ui.trk, len = tlen_of(t), now = sq.playing ? track_pos(t) : -1;
    const int pages = (len > seq_len() ? len : seq_len()) + 15;
    const int gl = step_gate(), glen_n = gl >= 127 ? 8 : (gl + 15) / 16, glen_part = gl >= 127 ? 0 : gl % 16;   /* the selected step's LEN: steps, the last's share */
    for (int i = 0; i < pages / 16 && pages / 16 > 1; i++) {   /* the pages over the pads, the one in view bone */
        pen(i == ui.gpage ? COL_BONE : COL_DIM);
        rect(228 - (pages / 16 - i) * 20, 64, 16, 4, 1);
    }
    /* every note longer than a step (its GATE, the lock or the sound's): a bone bar under the steps it goes over, a note
     * from the page before reaching into this one too (0.5, the owner's: the length seen on SEQ's page) */
    uint8_t cover = 0, cov[16];
    m_set(cov, 0, sizeof cov);
    for (int s0 = ui.gpage * 16 - (SPAN_MAX - 1); s0 < ui.gpage * 16 + 16; s0++) {
        if (s0 < 0 || s0 >= len || !(p->step[t][s0].flags & ST_TRIG)) continue;
        const int li = lock_find(t, s0, P_GATE), g = li >= 0 ? p->lock[li].val : p->kit[t][P_GATE];
        const int n = g >= 127 ? SPAN_MAX : (g + 15) / 16;
        if (n < 2) continue;
        for (int s = s0; s < s0 + n && s < len; s++) if (s >= ui.gpage * 16 && s < ui.gpage * 16 + 16) { cov[s - ui.gpage * 16] = 1; cover = 1; }
    }
    for (int i = 0; i < 16 && cover; i++) {
        if (!cov[i]) continue;
        const int x = 10 + (i & 7) * 28, y = 76 + (i >> 3) * 46, joined = (i & 7) != 7 && i < 15 && cov[i + 1];
        pen(COL_BONE);
        rect(x, y + 30, joined ? 28 : 24, 3, 1);
    }
    for (int i = 0; i < 16; i++) {
        const int s = ui.gpage * 16 + i, x = 10 + (i & 7) * 28, y = 76 + (i >> 3) * 46;
        if (s >= len) continue;
        if (s == now) { pen(COL_GOLD); rfill(x, y, 24, 26, 1); }
        else if (p->step[t][s].flags & ST_TRIG) { pen(COL_BONE); rfill(x, y, 24, 26, 1); }
        else { pen(COL_DIM); rframe(x, y, 24, 26, 2, 1); }
        if (has_locks(t, s)) { pen(COL_BONE); rect(x + 4, y - 6, 16, 3, 1); }
        if (ui.nheld && s == ui.gsel) { pen(COL_GOLD); rframe(x - 2, y - 2, 28, 30, 2, 1); }
        if (ui.nheld && s >= ui.gsel && s < ui.gsel + glen_n && (p->step[t][ui.gsel].flags & ST_TRIG)) {   /* its LEN: a bar under the
                                                                         * steps the note goes over (0.3), a share of one under one */
            pen(COL_GOLD);
            const int w = s == ui.gsel + glen_n - 1 && glen_part ? 24 * glen_part / 16 : (i & 7) == 7 || s == ui.gsel + glen_n - 1 ? 24 : 28;
            rect(x, y + 30, w, 3, 1);
        } else if (ui.nheld && s == ui.gsel) { pen(COL_GOLD); rect(x, y + 30, 24, 3, 1); }
    }
    pen(COL_BONE);
}

/* PRESETS: six slots around the selected, its row bone with a gold mark */
static void presets_list(void)
{
    char o[8];
    const int first = CLAMP(ui.pre - 2, 0, M2K_SOUNDS - 6);
    for (int r = 0; r < 6; r++) {
        const int n = first + r, y = 66 + r * 18, sel = n == ui.pre;
        slot_text(o, n);
        if (sel) { pen(COL_BONE); rect(4, y - 2, 228, 17, 1); }
        pen(sel ? COL_BONE : COL_DIM);
        text(&F_S, 10, TY(y + 2), o, sel ? TX_PAPER : TX_INK, 0);
        pen(sel ? COL_BONE : snd[n].name[0] ? COL_BONE : COL_DIM);
        text(&F_S, 40, TY(y + 2), snd[n].name[0] ? snd[n].name : "---", sel ? TX_PAPER : TX_INK, 0);
        if (sel) { pen(COL_GOLD); for (int j = 0; j < 5; j++) vline(222 + j, y + 1 + j, 11 - 2 * j, 1); }
    }
    pen(COL_BONE);
}

/* NAME: the slot (EMPTY, or the name it would overwrite in gold), the ten cells (the cursor's gold), the categories */
static void name_page(void)
{
    char o[16];
    s_cpy(s_cpy(o, "SLOT "), "");
    slot_text(o + 5, ui.nslot);
    pen(COL_BONE);
    text(&F_S, 8, TY(68), o, TX_INK, 0);
    const char *had = snd[ui.nslot].name;
    pen(had[0] ? COL_GOLD : COL_DIM);
    text_r(&F_S, 232, TY(68), had[0] ? had : "EMPTY", TX_INK, 0);
    for (int i = 0; i < 10; i++) {
        const int x = 6 + i * 23;
        o[0] = ui.nbuf[i]; o[1] = 0;
        if (i == ui.ncur) { pen(COL_GOLD); rect(x, 90, 20, 32, 1); text_c(&F_L, x + 10, 96, o, TX_PAPER, 0); }
        else { pen(COL_BONE); text_c(&F_L, x + 10, 96, o, TX_INK, 0); }
        pen(COL_DIM);
        rect(x + 1, 128, 18, 3, 1);
    }
    for (int c = 1; c < CAT_COUNT; c++) {
        const int x = 6 + ((c - 1) & 3) * 58, y = 140 + ((c - 1) >> 2) * 20;
        if (c == ui.ncat) { pen(COL_GOLD); rfill(x, y, 54, 17, 1); text_c(&F_S, x + 27, TY(y + 3), CAT_N[c], TX_PAPER, 0); }
        else { pen(COL_DIM); rframe(x, y, 54, 17, 1, 1); text_c(&F_S, x + 27, TY(y + 3), CAT_N[c], TX_INK, 0); }
    }
    pen(COL_BONE);
}


/* where a parameter is on the pages: its section's crumb and its label */
static int param_where(int prm, const char **sec, const char **lab)
{
    for (int pgi = 0; pgi < PG_N; pgi++) {
        const kn_t *k = page_knobs(pgi);
        for (int i = 0; k && i < 4; i++)
            if (k[i].where == W_KIT && k[i].idx == prm && k[i].icon != K_NONE) {
                *sec = pgi == PG_TONE1 || pgi == PG_TONE2 ? M_NAME[PAT(cur_pat)->machine[ui.trk] % M_COUNT] : PG[pgi].crumb;
                *lab = k[i].lab;
                return 1;
            }
    }
    return 0;
}

/* a held step's card: its number, its note, its locks */
static const char *cond_name(int c);
/* a held step's card (the owner's: the controls' hints): its number and note; what SELECT (the note), ALGO (accent,
 * slide) and PRESETS (the condition) set on it, with their values; its locks (two at most); how one is cleared */
static void step_card(void)
{
    if (ui.gheld < 0 || ui.now - ui.gheld_t < 300u) return;
    const m2k_pattern_t *p = PAT(cur_pat);
    const m2k_step_t *st = &p->step[ui.trk][ui.gheld];
    char o[24];
    rect(6, 64, 228, 150, 0);
    pen(COL_GOLD);
    rframe(6, 64, 228, 150, 2, 1);
    s_int(s_cpy(o, "STEP "), ui.gheld + 1);
    text(&F_S, 14, TY(72), o, TX_INK, 0);
    note_name(o, st->note);
    text_r(&F_S, 226, TY(72), o, TX_INK, 0);
    pen(COL_DIM);
    hline(14, 88, 212, 1);

    char nn[8];
    note_name(nn, st->note);
    const char *const LAB[3] = {"SELECT", "ALGO", "PRESETS"};
    const char *const VAL[3] = {nn, st->flags & ST_SLD ? "SLIDE" : "PLAIN", cond_name(st->cond)};
    for (int r = 0; r < 3; r++) {                      /* the control dim, what it sets bone (0.3: the owner's) */
        const int y = 94 + r * 15;
        pen(COL_DIM);
        text(&F_S, 14, TY(y), LAB[r], TX_INK, 0);
        pen(COL_BONE);
        text_r(&F_S, 226, TY(y), VAL[r], TX_INK, 0);
    }
    pen(COL_DIM);
    hline(14, 142, 212, 1);
    int y = 150, n = 0;
    for (int i = 0; i < M2K_LOCKS && n < 2; i++) {
        const m2k_lock_t *l = &p->lock[i];
        if (l->trk != ui.trk || l->step != ui.gheld) continue;
        const char *sec = "", *lab = "";
        if (!param_where(l->param, &sec, &lab)) { sec = "STEP"; lab = l->param == P_GATE ? "LEN" : "?"; }
        const int up = l->val > p->kit[ui.trk][l->param];
        pen(COL_GOLD);
        for (int j = 0; j < 5; j++) {                    /* (an outlined triangle, 9 px) */
            const int yy = up ? y + 8 - j * 2 : y + j * 2;
            px(14 + j, yy, 1); px(22 - j, yy, 1);
            if (j == 4) px(18, yy, 1);
        }
        hline(14, up ? y + 8 : y, 9, 1);
        pen(COL_BONE);
        text(&F_S, 30, TY(y), sec, TX_INK, 0);
        s_int(s_cpy(s_cpy(o, lab), " "), l->val);
        text_r(&F_S, 226, TY(y), o, TX_INK, 0);
        y += 20; n++;
    }
    if (!n) { pen(COL_DIM); text(&F_S, 14, TY(y), "NO LOCKS", TX_INK, 0); }
    pen(COL_DIM);
    text(&F_S, 14, TY(194), "OCT- + KNOB: CLEAR LOCK", TX_INK, 0);
    pen(COL_BONE);
}

static int white_of(int k);
static int black_of(int k);
static void section(int s);
static void select_pattern(int n);
static void track_to(int t);

/* a keyboard of the panel's 16 lower and their upper keys, coloured by COL(kind, index) (0 none: a dim frame) */
static void keyboard(int y, int (*col)(int black, int i))
{
    for (int w = 0; w < 16; w++) {
        const int x = 8 + w * 14, c = col(0, w);
        if (c) { pen(c); rect(x, y, 12, 70, 1); } else { pen(COL_DIM); frame(x, y, 12, 70, 1); }
    }
    for (int k = 0; k < M2K_KEYS; k++) {
        const int b = black_of(k);
        if (b < 0) continue;
        const int x = 8 + (white_of(k - 1) + 1) * 14 - 6, c = col(1, b);
        rect(x - 1, y, 12, 42, 0);
        if (c) { pen(c); rect(x, y, 10, 40, 1); } else { pen(COL_DIM); frame(x, y, 10, 40, 1); }
    }
    pen(COL_BONE);
}
static int home_col(int black, int i)
{
    const int bank = cur_pat / 16;
    if (black) return i < M2K_BANKS ? (i == bank ? COL_GOLD : COL_BONE) : 0;
    const int n = bank * 16 + i;
    return n == cur_pat ? COL_GOLD : n == sq.queued && sq.playing ? COL_BONE : pat_has_trigs(n) ? COL_DIM : 0;
}
static int seq_col(int black, int i) { return black ? 0 : i == 8 ? COL_BONE : i == 9 ? COL_GOLD : 0; }

static int layer_of(void);
static int picked(int n);
/* GLO's white keys: FILL on 15, TAP on 16 (0.9.3, the owner's: apart from the mutes on 1-4) */
#define GLO_FILL_W 14
#define GLO_TAP_W 15
/* a key's box on a held layer's map: its number and a letter or a word, gold when on; its width */
static int key_box(int x, int y, int num, char c, const char *word, int on)
{
    char o[16];
    char *e = s_int(o, num);
    *e++ = ' ';
    if (word) s_cpy(e, word); else { e[0] = c; e[1] = 0; }
    const int w = text_w(&F_S, o, 0) + 8;
    if (on) { pen(COL_GOLD); rfill(x, y - 3, w, 16, 1); text(&F_S, x + 4, TY(y), o, TX_PAPER, 0); }
    else { pen(COL_BONE); rframe(x, y - 3, w, 16, 1, 1); text(&F_S, x + 4, TY(y), o, TX_INK, 0); }
    pen(COL_BONE);
    return w;
}
/* a held layer's map: what its keys and buttons do, in words (the owner's: no keyboard to decode) */
static void legend2(int y, const char *l, const char *r, int gold)
{
    pen(gold ? COL_GOLD : COL_BONE);
    text(&F_S, 12, TY(y), l, TX_INK, 0);
    text_r(&F_S, 228, TY(y), r, TX_INK, 0);
}
/* SEL ENV ARP PLAY OCT- OCT+ held a second with nothing else touched: a card of what they do, RAGANA's (
 * cards); its release then does nothing */
#define CARD_MS 1000
static int card_of(int b) { return b == B_PLAY || b == B_OCTD || b == B_OCTU; }   /* (SEL's, ENV's and
                                                     * ARP's burnt, the owner's: held they do nothing of their own, their cards were noise) */
static int card_up(void) { return ui.card && !ui.card_used && ui.btn[ui.card - 1] && ui.now - ui.card_t0 >= CARD_MS; }
static void card_draw(void)
{
    if (!card_up()) return;
    static const char *const C_PLAY[] = {"PLAY AND PASTE", "TAP", "PLAY, STOP", "GLO +", "THE PATTERN", "HOME +",
                                         "ON THE PICKED", "EDIT +", "THE SOUND", "SEQ +", "THE STEPS", "STEP +",
                                         "ONTO IT", 0};
    static const char *const C_OCTD[] = {"OCT- AND BACK", "TAP", "OCTAVE, PAGE", "+ KNOB", "ITS DEFAULT", "STEP +",
                                         "KNOB: LOCK OFF", "GLO +", "UNDO", "PRESETS", "YOURS BACK", 0};
    static const char *const C_OCTU[] = {"OCT+ AND KEEP", "TAP", "OCTAVE, PAGE", "GRID +", "KNOB: ALL", "GLO +",
                                         "REDO", "LFO +", "KEEP THE KNOBS", "PRESETS", "KEEP IT", 0};
    const int b = ui.card - 1;
    const char *const *c = b == B_PLAY ? C_PLAY
                         : b == B_OCTD ? C_OCTD : C_OCTU;
    rect(4, 62, 232, 156, 0);
    pen(COL_GOLD);
    rframe(4, 62, 232, 156, 2, 1);
    text(&F_S, 12, TY(68), c[0], TX_INK, 0);
    for (int r = 0; c[1 + 2 * r]; r++) {
        const int y = 88 + r * 18;
        const int w = text_w(&F_S, c[1 + 2 * r], 0) + 8;
        pen(COL_BONE);
        rframe(12, y - 3, w, 16, 1, 1);
        text(&F_S, 16, TY(y), c[1 + 2 * r], TX_INK, 0);
        text_r(&F_S, 228, TY(y), c[2 + 2 * r], TX_INK, 0);
    }
    pen(COL_BONE);
}

static void layer_draw(void)
{
    const int lay = layer_of();
    if (lay == 0xFF || (ui.layer != 0xFF && ui.now - ui.layer_t < 300u)) return;
    char o[8];
    rect(4, 62, 232, 156, 0);
    pen(COL_BONE);
    rframe(4, 62, 232, 156, 2, 1);
    pen(COL_GOLD);
    if (lay == B_HOME) {
        /* HOME: the bank's 16 patterns as a grid (the open one gold, picked bone, with notes framed, empty dim), the
         * banks as tabs; under, the keys' and buttons' words */
        text(&F_S, 12, TY(68), ui.latch ? "HOME LATCHED" : "HOME HELD", TX_INK, 0);
        for (int b = 0; b < M2K_BANKS; b++) {
            const int x = 132 + b * 25;
            o[0] = (char)('A' + b); o[1] = 0;
            if (b == ui.pbank) { pen(COL_GOLD); rfill(x, 64, 22, 15, 1); text_c(&F_S, x + 11, TY(68), o, TX_PAPER, 0); }
            else { pen(b == cur_pat / 16 ? COL_BONE : COL_DIM); rframe(x, 64, 22, 15, 1, 1); text_c(&F_S, x + 11, TY(68), o, TX_INK, 0); }
        }
        for (int i = 0; i < 16; i++) {
            const int n = ui.pbank * 16 + i, x = 12 + (i & 3) * 55, y = 84 + (i >> 2) * 20, blinkq = sq.playing && sq.queued == n && n != cur_pat;
            o[0] = (char)('0' + (i + 1) / 10); o[1] = (char)('0' + (i + 1) % 10); o[2] = 0;
            if (n == cur_pat) { pen(COL_GOLD); rfill(x, y, 51, 18, 1); text_c(&F_S, x + 25, TY(y + 4), o, TX_PAPER, 0); }
            else if (picked(n) || (blinkq && ((ui.now >> 8) & 1))) { pen(COL_BONE); rfill(x, y, 51, 18, 1); text_c(&F_S, x + 25, TY(y + 4), o, TX_PAPER, 0); }
            else { pen(pat_has_trigs(n) ? COL_BONE : COL_DIM); rframe(x, y, 51, 18, 1, 1); text_c(&F_S, x + 25, TY(y + 4), o, TX_INK, 0); }
        }
        pen(COL_DIM); hline(12, 165, 216, 1);
        legend2(170, "WHITE: PATTERN", "", 0);
        legend2(186, "BLACK: BANK", "SEQ CLEAR", 0);
        legend2(202, "REC COPY", "PLAY PASTE", 0);
    } else if (lay == B_EDIT) {
        /* EDIT held: the verbs on the timbre's sound, in words */
        text(&F_S, 12, TY(68), "EDIT HELD", TX_INK, 0);
        pen(COL_BONE);
        o[0] = (char)('A' + ui.trk); o[1] = 0;
        text_r(&F_S, 228, TY(68), o, TX_INK, 0);
        legend2(96, "REC", "COPY SOUND", 0);
        legend2(120, "PLAY", "PASTE SOUND", 0);
        legend2(144, "SEQ", "INIT SOUND", 0);
        legend2(168, "SAVE", "TO A PRESET", 1);
        pen(COL_DIM); hline(12, 186, 216, 1);
        legend2(196, "LET GO: BACK", "", 0);
    } else if (lay == B_SEQ) {
        /* SEQ: the white keys' tools on the timbre's steps, two columns, the panic gold */
        /* the white keys' tools by kind, a heading each (dim), the keys' numbers with them */
        static const struct { int x, y; const char *s; uint8_t head; } T[] = {
            {12, 84, "NOTES", 1}, {12, 98, "1 RND NOTES", 0}, {12, 112, "2 INVERT", 0}, {12, 126, "3 OCT +", 0},
            {12, 140, "4 OCT -", 0}, {12, 158, "RHYTHM", 1}, {12, 172, "5 RND RHYTHM", 0}, {12, 186, "6 REVERSE", 0},
            {150, 84, "LENGTH", 1}, {150, 98, "7 LEN X2", 0}, {150, 112, "8 HALF", 0},
            {150, 130, "CLEAR", 1}, {150, 144, "9 STEPS", 0}, {150, 158, "10 LOCKS", 0}, {150, 172, "16 PANIC", 2},
            {150, 190, "2ND: UNDO", 1}, {12, 200, "REC COPY  PLAY PASTE", 0}};   /* (the timbre's steps:
                                                                         * said what they do, not a heading -- 0.5) */
        text(&F_S, 12, TY(68), ui.latch ? "SEQ LATCHED" : "SEQ HELD", TX_INK, 0);
        pen(COL_BONE);
        o[0] = (char)('A' + ui.trk); o[1] = 0;
        text_r(&F_S, 228, TY(68), o, TX_INK, 0);
        for (unsigned i = 0; i < sizeof T / sizeof *T; i++) {
            pen(T[i].head == 1 ? COL_DIM : T[i].head == 2 ? COL_GOLD : COL_BONE);
            text(&F_S, T[i].x, TY(T[i].y), T[i].s, TX_INK, 0);
        }
    } else {
        /* GLO held: the buttons' verbs boxed in two columns, then the white keys' (GLO layer) */
        static const char *const L[8][2] = {{"REC", "COPY"}, {"PLAY", "PASTE"}, {"SEQ", "CLEAR"}, {"SAVE", "RELOAD"},
                                            {"OCT-", "UNDO"}, {"OCT+", "REDO"}, {"LFO", "LINK"}, {"SEL", "TEMPO"}};
        text(&F_S, 12, TY(68), ui.latch ? "GLO LATCHED" : "GLO HELD", TX_INK, 0);
        pen(COL_BONE);
        for (int i = 0; i < 8; i++) {
            const int x = i < 4 ? 12 : 134, y = 86 + (i & 3) * 18, w = text_w(&F_S, L[i][0], 0) + 8;
            rframe(x, y - 3, w, 16, 1, 1);
            text(&F_S, x + 4, TY(y), L[i][0], TX_INK, 0);
            text_r(&F_S, i < 4 ? 124 : 228, TY(y), L[i][1], TX_INK, 0);
        }
        /* the white keys (0.9.3, the owner's: FILL and TAP apart on 15 16, and told plainer): each key a box with its
         * number, as the buttons' above; a timbre muted (or to be), FILL on, gold */
        pen(COL_DIM); hline(12, 159, 216, 1);
        pen(COL_BONE);
        text(&F_S, 12, TY(166), "MUTE", TX_INK, 0);
        int x = 12 + text_w(&F_S, "MUTE", 0) + 8;
        for (int t = 0; t < M2K_TRACKS; t++) x += key_box(x, 166, t + 1, (char)('A' + t), 0, mute_will(t)) + 6;
        x = key_box(12, 186, GLO_FILL_W + 1, 0, "FILL", sq.fill || sq.fill_latch) + 18;
        key_box(x, 186, GLO_TAP_W + 1, 0, "TAP", 0);
        pen(sq.fill_latch ? COL_GOLD : COL_DIM);
        text_r(&F_S, 228, TY(186), sq.fill_latch ? "LATCHED" : "x2 LATCH", TX_INK, 0);
    }
    pen(COL_BONE);
}

static void link_draw(void)
{
    if (!ui.link) return;
    rect(16, 96, 208, 58, 0);
    pen(COL_GOLD);
    rframe(16, 96, 208, 58, 2, 1);
    text_c(&F_S, 120, TY(106), "LFO LINK", TX_INK, 0);
    pen(COL_BONE);
    text_c(&F_S, 120, TY(128), "TURN A KNOB", TX_INK, 0);
}

/* a question: what over what, OCT- NO, OCT+ YES; 8 s, then no */
#define ASK_MS 8000u
static void ask_draw(void)
{
    if (!ui.ask) return;
    if (ui.now - ui.ask_t > ASK_MS) { ui.ask = 0; return; }
    const int y = 92, h = 64;
    rect(12, y, 216, h, 0);
    pen(COL_GOLD);
    rframe(12, y, 216, h, 2, 1);
    pen(COL_BONE);
    text_c(&F_S, 120, TY(y + 10), "REPLACE ?", TX_INK, 0);
    pen(COL_GOLD);
    text_c(&F_S, 120, TY(y + 27), ui.ask_b, TX_INK, 0);
    pen(COL_DIM);
    text_c(&F_S, 120, TY(y + 44), "OCT- NO   OCT+ YES", TX_INK, 0);
    pen(COL_BONE);
}

static void toast_draw(void)
{
    if (!ui.toast_t || ui.now - ui.toast_t >= 1500u) return;
    const int two = ui.toast2[0] != 0, h = two ? 52 : 34, y = 120 - h / 2;
    rect(12, y, 216, h, 0);                            /* (the mockups' width) */
    pen(ui.toast_gold ? COL_GOLD : COL_BONE);
    rframe(12, y, 216, h, 2, 1);
    pen(COL_BONE);                                     /* (the mockups' toasts: the first line bone, the second dim,
                                                        * gold on a refusal's) */
    text_c(&F_S, 120, TY(y + 12), ui.toast, TX_INK, 0);
    pen(ui.toast_gold ? COL_GOLD : COL_DIM);
    if (two) text_c(&F_S, 120, TY(y + 30), ui.toast2, TX_INK, 0);
    pen(COL_BONE);
}

/* ------------------------------------------------------------------------------------------ the pictures */
/* each page's picture between the rule and the caption (64 .. 176), after the mockups (tools/screens.py): big strokes
 * (2-3 px), no small type, nothing a knob's label or the caption already says; the values live where they move */
static int kv(int p) { return kit_shown(p); }   /* (a held step: its locks drawn) */
static int gv(int g) { return PAT(cur_pat)->glob[g]; }

static void tline(int x0, int y0, int x1, int y1, int w)        /* a stroke 2 or 3 px wide */
{
    line2(x0, y0, x1, y1);
    if (w > 2) line2(x0 + 1, y0 + 1, x1 + 1, y1 + 1);
}
static void arrow_r(int x0, int x1, int y)                      /* a thick arrow to the right */
{
    rect(x0, y - 1, x1 - x0 - 5, 3, 1);
    for (int j = 0; j < 7; j++) vline(x1 - 7 + j, y - 6 + j, 13 - 2 * j, 1);
}
static void arrow_l(int x0, int x1, int y)                      /* to the left: x0 the tip */
{
    rect(x0 + 5, y - 1, x1 - x0 - 5, 3, 1);
    for (int j = 0; j < 7; j++) vline(x0 + j, y - j, 2 * j + 1, 1);
}
static void tri_down(int cx, int cy, int r)                     /* a filled triangle, point down */
{
    for (int j = 0; j <= r; j++) hline(cx - r + j, cy - r / 2 + j, 2 * (r - j) + 1, 1);
}
static void zigzag(int x0, int y0, int w, int h, int n, int lw)  /* n triangle cycles */
{
    int px_ = x0, py_ = y0 + h;
    for (int i = 1; i <= 2 * n; i++) {
        const int x = x0 + i * w / (2 * n), y = (i & 1) ? y0 : y0 + h;
        tline(px_, py_, x, y, lw);
        px_ = x; py_ = y;
    }
}
/* a wave of the LFO's (w) across x0 .. x0 + wd, its middle at cy, +-h; the S+H's steps from a fixed draw */
static void wave_draw(int w, int x0, int wd, int cy, int h, int cycles)
{
    int lx = 0, ly = 0;
    uint32_t seed = 0x2545F491u, last = 0;
    int32_t r = 0;
    const uint32_t step = (0xFFFFFFFFu / (uint32_t)wd) * (uint32_t)cycles;
    for (int i = 0; i <= wd; i++) {
        const uint32_t ph = (uint32_t)i * step;
        if (i == 0 || ph < last) r = (int32_t)(noise_step(&seed) >> 16) - 32768;
        last = ph;
        const int y = cy - (lfo_wave(w, ph, r) * h) / 32767, x = x0 + i;
        if (i) tline(lx, ly, x, y, 2);
        lx = x; ly = y;
    }
}

static void pic_spiga1(void)
{
    const int tune = kv(P_SYN) - 64, actv = kv(P_SYN + 3);
    pen(COL_BONE);                                              /* the core: TUNE its cycles, ACTV taller and sharper */
    zigzag(10, 74 - actv / 16, 100, 26 + actv / 8, 5 + tune / 16, actv > 64 ? 3 : 2);
    const int tons = kv(P_SYN + 1) * 3;
    pen(tons > 0 ? COL_BONE : COL_DIM); zigzag(10, 120, 100, 12, 2, 2);
    pen(tons > 127 ? COL_BONE : COL_DIM); zigzag(10, 142, 100, 12, 1, 2);
    pen(COL_BONE);
    arrow_r(118, 158, 88);
    rframe(166, 66, 46, 46, 2, 1);
    tri_down(189, 92, 10);
    const int ti = kv(P_SYN + 2);
    pen(ti ? COL_GOLD : COL_DIM);                                /* TINT: the echoes back to the core, as thick as it is */
    const int w = 1 + ti / 32;
    rect(189 - w / 2, 112, w, 52, 1); rect(70, 165 - w, 121, w, 1); rect(70, 144, w, 24, 1);
    for (int j = 0; j < 6; j++) hline(66 + j, 144 - j, 11 - 2 * j, 1);
}
static void pic_spiga2(void)
{
    pen(COL_BONE);
    zigzag(10, 72, 100, 20, 4, 2);
    zigzag(10, 100, 100, 20, 2, 2);
    const int sub = kv(P_SYN + 5) * 60 / 127;
    frame(122, 70, 10, 64, 1); rect(124, 132 - sub, 6, sub, 1);
    const int tm = kv(P_SYN + 6);                                /* TMOD: the subs on the time, a wobbling arrow */
    pen(tm ? COL_GOLD : COL_DIM);
    for (int i = 0; i < 4; i++) tline(138 + i * 8, 100 - (i & 1) * tm / 16, 146 + i * 8, 100 - ((i + 1) & 1) * tm / 16, 2);
    pen(COL_BONE);
    arrow_r(168, 172, 100);
    rframe(172, 72, 46, 46, 2, 1);
    tri_down(195, 98, 10);
    const int ai = kv(P_SYN + 4);
    pen(ai ? COL_GOLD : COL_DIM);                                /* AINT: the echoes on its loudness, as thick as it is */
    const int w = 1 + ai / 32;
    rect(195 - w / 2, 118, w, 38, 1); rect(60, 156 - w, 137, w, 1);
    disc(50, 154, 11, 1);
    text_c(&F_S, 50, TY(150), "A", TX_PAPER, 0);
}
static void pic_modal1(void)
{
    const int str = kv(P_SYN) < 64, matr = kv(P_SYN + 1), brit = kv(P_SYN + 2), dcay = kv(P_SYN + 3);
    pen(COL_BONE);
    if (str) tline(10, 92, 230, 78 + matr / 8, 2);              /* TYPE: a string, or a bar on its two supports */
    else { rect(10, 84, 220, 8 + matr / 16, 1); pen(COL_DIM); tri_down(40, 104, 6); tri_down(200, 104, 6); }
    pen(COL_GOLD); disc(10 + matr * 220 / 127, 88, 4, 1);
    for (int k = 0; k < 8; k++) {
        const int h = (60 * (32 - (k * (127 - brit)) / 64)) / 32 * (40 + dcay) / 167;
        pen(k < 2 ? COL_GOLD : k < 5 ? COL_BONE : COL_DIM);
        if (h > 0) rect(16 + k * 27, 168 - h, 7, h, 1);
    }
}
static void pic_modal2(void)
{
    const int dust = (kv(P_SYN + 4) * 2) >> 7, tune = kv(P_SYN + 5) - 64, wet = kv(P_SYN + 6);
    uint32_t seed = 0x1234567u;
    pen(COL_BONE);
    for (int i = 0; i < (dust ? 26 : 6); i++) {
        const int x = 12 + (int)(noise_step(&seed) % 216u), y = 70 + (int)(noise_step(&seed) % 34u);
        rect(x, y, 3, 3, 1);
    }
    for (int i = 0; i < 4; i++) {                               /* TUNE: the strikes' place moved along */
        const int x = 30 + i * 54 + tune / 4;
        pen(i == 1 ? COL_GOLD : COL_DIM);
        rect(x, 108, 2, 14, 1);
        for (int j = 0; j < 4; j++) hline(x - 3 + j, 122 + j, 8 - 2 * j, 1);
    }
    pen(COL_BONE);
    wave_draw(0, 10, 220, 142, 2 + wet * 8 / 127, 6);           /* WET: the ringing, as much as is heard */
    frame(10, 158, 220, 12, 1);
    if (wet) { pen(COL_GOLD); rect(12, 160, 216 * wet / 127, 8, 1); }
}
static void pic_swarm1(void)
{
    const int sprd = kv(P_SYN), dens = kv(P_SYN + 1), gran = kv(P_SYN + 2), tune = kv(P_SYN + 3) - 64;
    const int n = 2 + dens * 6 / 127, len = 6 + gran * 22 / 127;
    uint32_t seed = 0xACE1u;
    for (int v = 0; v < n; v++) {                                /* DENS: how many; GRAN: how long; TUNE: higher or lower */
        const int x = 14 + v * 27, yo = (int)(noise_step(&seed) % 41u) - 20, y = 120 + yo * sprd / 127 - tune / 3;
        pen(v == 2 || v == 6 ? COL_GOLD : COL_BONE);
        tline(x, y + 14, x + len, y - 14, 3);
        tline(x + len, y - 14, x + len, y + 14, 2);
    }
}
static void pic_xfade(int aux, int fold)                       /* SWARM 2/2 and WSHP 2/2: two boxes and AUX's bar */
{
    pen(aux < 64 ? COL_BONE : COL_DIM);
    rframe(10, 70, 96, 66, 2, 1);
    if (fold) wave_draw(0, 18, 80, 103, 22, 2); else for (int i = 0; i < 3; i++) { tline(18 + i * 27, 126, 40 + i * 27, 80, 3); tline(40 + i * 27, 80, 40 + i * 27, 126, 2); }
    pen(aux >= 64 ? COL_BONE : COL_DIM);
    rframe(134, 70, 96, 66, 2, 1);
    if (fold) { wave_draw(0, 142, 80, 103, 22, 4); } else wave_draw(0, 142, 80, 103, 22, 2);
    pen(COL_BONE);
    frame(10, 150, 220, 14, 1);
    pen(COL_GOLD);
    rect(12, 152, 216 * aux / 127, 10, 1);
}
static void pic_wshp1(void)
{
    const int shp = kv(P_SYN), tune = kv(P_SYN + 3) - 64, cyc = 2 + tune / 32;
    pen(COL_DIM);
    wave_draw(shp < 43 ? 0 : shp < 86 ? 1 : 3, 8, 224, 120, 40, cyc > 0 ? cyc : 1);   /* SHAP: the wave folded */
    pen(COL_BONE);
    const int fold = 1 + kv(P_SYN + 1) / 32;
    int lx = 0, ly = 0;
    for (int i = 0; i <= 224; i++) {
        const uint32_t ph = (uint32_t)i * ((0xFFFFFFFFu / 224u) * (uint32_t)(cyc > 0 ? cyc : 1));
        const int32_t base = shp < 43 ? sinp(ph) : lfo_wave(shp < 86 ? 1 : 3, ph, 0);
        const int y = 120 - (fold16((base * (1 + fold)) / 2 + kv(P_SYN + 2) * 64) * 40) / 32767, x = 8 + i;
        if (i) tline(lx, ly, x, y, 2);
        lx = x; ly = y;
    }
}
static void infinity(int x, int y)
{
    ring(x - 6, y, 5); ring(x + 6, y, 5);
}
static void pic_time1(void)
{
    const int tm = kv(P_TIME), dc = kv(P_TDCY), gap = 18 + tm / 6, flt = kv(P_TFLT), ab = kv(P_ABSB);
    int x = 24, y = 78, r = 11, i = 0;
    while (x < 214 && r >= 3) {
        pen(i == 0 ? COL_BONE : i < 3 ? COL_BONE : COL_DIM);
        if (i == 0) disc(x, y, r, 1); else { ring(x, y, r); ring(x, y, r - 1); }
        x += gap; y += 9; i++;
        if (dc < 127 && (i * (140 - dc)) / 40 > i / 2) r -= 1 + (127 - dc) / 40;
    }
    if (dc == 127) { pen(COL_BONE); infinity(210, 150); }
    pen(COL_GOLD);
    rect(158, 66, 3, 30, 1); tline(158, 96, 150, 104, 2);
    pen(ab ? COL_GOLD : COL_DIM);                                /* ABSB: the loop's loud passes squashed, a soft clip */
    int lx = 10, ly = 160;
    for (int k = 0; k <= 40; k += 2) {
        const int32_t xin = (k - 20) * 1638 * (16 + ab / 4) / 16;
        const int yy = 160 - (sat_soft(xin) * 12) / 32767;
        if (k) tline(lx, ly, 10 + k, yy, 2);
        lx = 10 + k; ly = yy;
    }
    pen(COL_BONE);                                               /* FILT: the echoes' top, falling past it */
    const int c = 70 + flt * 70 / 127;
    lx = 64; ly = 152;
    for (int xx = 64; xx <= 150; xx += 2) {
        const int yy = xx < c ? 152 : 152 + (xx - c) * (xx - c) / 20;
        tline(lx, ly, xx, yy > 172 ? 172 : yy, 2);
        lx = xx; ly = yy > 172 ? 172 : yy;
    }
}
static void pic_time2(void)
{
    const int fine = (kv(P_FINE) - 64) / 4, base = kv(P_TBAS);
    pen(COL_BONE);                                               /* FINE: the echoes a little sooner or later */
    rfill(8, 70, 22, 40, 1); text_c(&F_L, 19, 76, "M", TX_PAPER, 0);
    arrow_r(38, 120 + fine, 80); arrow_r(38, 100 + fine, 100);
    pen(base ? COL_GOLD : COL_DIM);                              /* BASE: the loop's low end cut, a high-pass's rise */
    const int c = 132 + base * 60 / 127;
    tline(132, 112, c, 76 + 24 - base / 6, 2);
    tline(c, 100 - base / 6, 228, 100 - base / 6, 2);
    pen(COL_BONE);                                               /* SELF and SQZ: the loop, its squeeze, its own time */
    rframe(14, 124, 44, 40, 2, 1); tri_down(36, 144, 8);
    arrow_r(60, 92, 144);
    pen(kv(P_SQZ) ? COL_GOLD : COL_DIM);
    const int sq = kv(P_SQZ) / 10;
    rframe(94, 122, 44, 44, 2, 1); rfill(100 + sq / 2, 128 + sq / 2, 32 - sq, 32 - sq, 1);
    pen(COL_BONE);
    rect(138, 142, 40, 3, 1); rect(175, 142, 3, 30, 1); rect(30, 169, 148, 3, 1); rect(30, 160, 3, 12, 1);
    const int sf = kv(P_SELF);
    pen(sf ? COL_GOLD : COL_DIM);
    for (int i = 0; i < 4; i++) tline(186 + i * 10, 140 + (i & 1) * (2 + sf / 20), 194 + i * 10, 146 - (i & 1) * (2 + sf / 20), 2);
}
/* AGIT 1/2, LFO 3/4 (0.9.3, the owner's: on LFO, KTRK burnt, AUD here, the page alive): the ramp as it runs -- SPD its cycles, ANGL
 * where it peaks, a gold dot on it where AGIT is now (the wave lit gold past ~8 Hz, too fast to follow); MODE's lamp under
 * it flashing at each restart (RTG, ENV; its hint on the info row), ENV one rise and fall then a rest; AUD a level at
 * the right, filling with AGIT as it is heard; the four destinations below, their bars moving with it */
static void pic_agit1(void)
{
    const trk_t *T = &trk[ui.trk];
    const int cyc = 1 + kv(P_ASPD) * 4 / 127, md = amode_of(kv(P_AGAT), kv(P_ALOOP)), once = md > 2;
    const int r = CLAMP(32768 + (kv(P_ANGL) - 64) * 512, 1311, 64225);   /* the rise's share of 65536, as the sound's */
    const int w = 196 / (cyc + 1), x0 = 10, yb = 136, hh = 58;
    const int fast = T->aginc > 779000u;                         /* (~8 Hz: 8 * 2^32 / 44100) */
    pen(fast ? COL_GOLD : COL_BONE);
    for (int c = 0; c <= cyc; c++) {                             /* SPD: more cycles; ANGL: the peak's place */
        const int x = x0 + c * w, xp = x + r * w / 65536;
        if (once && c) { pen(COL_DIM); tline(x, yb, x0 + (cyc + 1) * w, yb, 3); break; }
        tline(x, yb, xp, yb - hh, 3);
        tline(xp, yb - hh, x + w, yb, 3);
    }
    static uint32_t lph; static uint8_t lap, ltrk;               /* (the dot's lap over the cycles drawn) */
    if (ltrk != ui.trk) { ltrk = (uint8_t)ui.trk; lap = 0; }
    if (T->agph < lph) lap++;
    lph = T->agph;
    const int run = !once || T->agrun;
    const uint32_t u16 = T->agph >> 16;
    int u = 0;                                                   /* where AGIT is, 0 .. 65535 */
    if (run) u = (int)(u16 < (uint32_t)r ? u16 * 65535u / (uint32_t)r : (65535u - u16) * 65535u / (uint32_t)(65536 - r));
    if (!fast) {
        const int c = once ? 0 : lap % (cyc + 1), x = run ? x0 + c * w + (int)(u16 * (uint32_t)w >> 16) : x0;
        pen(run ? COL_GOLD : COL_DIM);
        disc(x, yb - u * hh / 65535, 4, 1);
    }
    /* MODE: its name, the restart lamp, and around (a loop) or once (a line to a stop) */
    if (md) { pen(ui.now - ui.flash_t[ui.trk] < 120u ? COL_GOLD : COL_DIM); disc(x0 + 3, 145, 3, 1); }   /* (the hint on the
                                                                  * info row, LOOP or once the wave) */
    {   /* AUD: a level (its tick), AGIT filling to it as it is heard */
        const int au = kv(P_AAUD), h = au * hh / 127, f = h * u / 65535;
        pen(au ? COL_BONE : COL_DIM);
        frame(214, yb - hh - 2, 12, hh + 4, 1);
        if (au) { pen(COL_GOLD); hline(212, yb - h, 16, 1); if (f) rect(217, yb - f, 6, f, 1); }
        pen(au ? COL_BONE : COL_DIM);
        text_c(&F_S, 220, TY(141), "AUD", TX_INK, 0);
    }
    static const uint8_t P[4] = {P_AFLT, P_ATIM, P_AACT, P_APIT};
    const kn_t *D2 = K_AGIT2[PAT(cur_pat)->machine[ui.trk] % M_COUNT];   /* (AGIT 2/2's names: the third the machine's) */
    for (int i = 0; i < 4; i++) {
        const char *lb = D2[i].lab;
        const int x = 12 + i * 58, v = kv(P[i]) - 64, a = (v < 0 ? -v : v) * 42 / 64;
        if (v) {
            pen(COL_GOLD); rfill(x, 154, 42, 16, 1); text_c(&F_S, x + 21, TY(157), lb, TX_PAPER, 0);
            pen(v > 0 ? COL_BONE : COL_DIM); rect(x, 172, a, 3, 1);   /* (how much, and its sign) */
            const int l = a * u / 65535;
            if (l) { pen(COL_GOLD); rect(x, 172, l, 3, 1); }      /* (and how much now) */
        } else { pen(COL_DIM); rframe(x, 154, 42, 16, 1, 1); text_c(&F_S, x + 21, TY(157), lb, TX_INK, 0); }
    }
}
static void pic_agit2(void)
{
    static const uint8_t P[4] = {P_AFLT, P_ATIM, P_AACT, P_APIT};   /* (under their knobs) */
    for (int i = 0; i < 4; i++) {
        const int x = 22 + i * 58, v = kv(P[i]) - 64, h = v * 40 / 64;
        pen(v ? COL_BONE : COL_DIM);
        frame(x, 72, 22, 92, 1);
        hline(x, 118, 22, 1);
        if (v) { pen(i ? COL_GOLD : COL_BONE); if (h > 0) rect(x + 3, 118 - h, 16, h, 1); else rect(x + 3, 118, 16, -h, 1); }
    }
}
/* ARP: a chord of three as the arp plays it over a bar -- MODE the climb, RNG its octaves (the ladder's height),
 * SPD the notes in the bar, GATE each note's length in its place; HOLD (ARP twice) gold when the timbre's arp holds */
static void pic_arp(void)
{
    const uint8_t *g = PAT(cur_pat)->glob;
    const int t = ui.trk, mode = (g[G_AMD1 + t] * 6) >> 7, spd = (g[G_ASP1 + t] * 4) >> 7;
    const int rng = 1 + ((g[G_ARN1 + t] * 4) >> 7), gate = g[G_AGT1 + t];
    static const uint8_t ORD[3] = {0, 2, 1};                     /* the chord as played: root, top, middle (ORDR keeps it) */
    const int nh = 3, n = nh * rng, slot = 7 << spd, dy = 78 / n;
    int ai = 0;
    for (int c = 0; 10 + (c + 1) * slot <= 232; c++) {
        int i;
        switch (mode) {
        case 2: i = n - 1 - ai % n; ai = (ai + 1) % n; break;
        case 3: { const int per = n > 1 ? 2 * n - 2 : 1, q = ai % per; i = q < n ? q : per - q; ai = (q + 1) % per; break; }
        case 4: i = (int)((c * 7u + 3u + (unsigned)c * c * 5u) % (unsigned)n); break;
        default: i = ai % n; ai = (ai + 1) % n; break;
        }
        const int lvl = mode == 5 ? ORD[i % nh] + nh * (i / nh) : i;
        const int w = CLAMP((slot - 1) * (gate + 1) / 128, 2, slot - 1), y = 150 - (lvl + 1) * dy;
        pen(!mode ? COL_DIM : i < nh ? COL_BONE : COL_GOLD);     /* (the octaves above the chord in gold) */
        rect(10 + c * slot, y + (dy > 8 ? dy - 8 : 0), w, dy > 8 ? 6 : dy > 4 ? dy - 2 : 2, 1);   /* (a note a line, 6 px at most) */
    }
    pen(COL_DIM);
    hline(10, 153, 220, 1);
    if (sq.arp_hold[t]) { pen(COL_GOLD); rfill(10, 158, 52, 18, 1); text_c(&F_S, 36, TY(162), "HOLD", TX_PAPER, 0); }
    else { pen(COL_DIM); rframe(10, 158, 52, 18, 1, 1); text_c(&F_S, 36, TY(162), "HOLD", TX_INK, 0); }
}
static void pic_ahd(void)
{
    const int a = 6 + kv(P_ATK) * 50 / 127, h = kv(P_HOLD) * 50 / 127, dec = kv(P_DEC), vol = kv(P_VOL);
    const int x0 = 12, foot = 160, top = foot - 20 - vol * 64 / 127, xa = x0 + a, xh = xa + h;   /* VOL: how tall */
    pen(COL_BONE);
    tline(x0, foot, xa, top, 2);
    tline(xa, top, xh, top, 2);
    if (dec == 127) { tline(xh, top, 200, top, 2); infinity(214, top); }
    else { const int xd = xh + 20 + dec * 140 / 127; tline(xh, top, xd > 226 ? 226 : xd, foot, 2); }
    pen(COL_DIM);
    hline(x0, foot + 3, 216, 1);
    pen(COL_GOLD);
    disc(xh, top, 4, 1);
}
static void pic_lfo(void)
{
    const int w = (kv(P_LWAV) * WAVE_N) >> 7, dp = kv(P_LDPT) - 64, cyc = 1 + ((kv(P_LSPD) * DIV_N) >> 7) / 2;
    const int amp = 6 + (dp < 0 ? -dp : dp) * 30 / 64;
    pen(COL_DIM); hline(8, 112, 224, 1);
    pen(COL_BONE);
    wave_draw(w, 8, 224, 112, dp < 0 ? -amp : amp, cyc);        /* SPD the cycles, DPTH how tall (and its sign) */
    pen(COL_GOLD);
    const int i = (int)((((uint32_t)trk[ui.trk].lph >> 24) * 224u) >> 8) % 224;
    disc(8 + i * 2 % 224, 112 - (mon.lfo[ui.trk][0] * 30) / 32767, 5, 1);
    const int d = (kv(P_LDST) * MOD_N) >> 7;                    /* DEST: where it goes */
    pen(d ? COL_BONE : COL_DIM);
    text_c(&F_S, 120, TY(160), d ? dest_name(d) : "NONE", TX_INK, 0);
}
static void pic_snh(void)
{
    const int sl = kv(P_SSLW), dp = kv(P_SDPT) - 64, n = 3 + ((kv(P_SRAT) * DIV_N) >> 7) / 2;
    const int amp = 6 + (dp < 0 ? -dp : dp) * 30 / 64;
    uint32_t seed = 0xBEEFu;
    int ly = 110, lx = 10;
    const int w = 220 / n;
    pen(COL_BONE);
    for (int i = 0; i < n; i++) {                                /* RATE the steps, SLEW their slopes, DPTH their reach */
        const int y = 110 + ((int)(noise_step(&seed) % 61u) - 30) * amp / 30, x = 10 + i * w;
        tline(lx, ly, x + sl * w / 254, y, 2);
        tline(x + sl * w / 254, y, x + w, y, 2);
        lx = x + w; ly = y;
    }
    const int d = (kv(P_SDST) * MOD_N) >> 7;
    pen(d ? COL_BONE : COL_DIM);
    text_c(&F_S, 120, TY(160), d ? dest_name(d) : "NONE", TX_INK, 0);
}
static void pic_mix(void)
{
    /* XMOD (0.9.3): the four timbres at a square's corners, each one's knob under it; a line between two gold as both
     * send and take (thicker with the lesser of the two), dim where either is 0 */
    static const uint8_t X[M2K_TRACKS] = {60, 180, 60, 180}, Y[M2K_TRACKS] = {84, 84, 140, 140};
    for (int a = 0; a < M2K_TRACKS; a++)
        for (int b = a + 1; b < M2K_TRACKS; b++) {
            const int va = gv(G_XMA1 + a), vb = gv(G_XMA1 + b), m = va < vb ? va : vb;
            pen(m ? COL_GOLD : COL_DIM);
            tline(X[a], Y[a], X[b], Y[b], m ? 1 + m / 43 : 1);
        }
    for (int t = 0; t < M2K_TRACKS; t++) {
        char o[2] = {(char)('A' + t), 0};
        const int v = gv(G_XMA1 + t);
        pen(v ? COL_GOLD : COL_BONE);
        disc(X[t], Y[t], 13, 1);
        text_c(&F_S, X[t], TY(Y[t] - 4), o, TX_PAPER, 0);
        pen(COL_DIM); frame(X[t] - 20, Y[t] + 16, 40, 6, 1);
        pen(COL_BONE); if (v) rect(X[t] - 19, Y[t] + 17, 38 * v / 127, 4, 1);
    }
}
/* HOME 2/3 MIX (0.9.3: four timbres, MSTR burnt; from GLO, the owner's; a bar each timbre's ENV VOL, 0.9.3): the timbres' faders */
static void pic_gmix(void)
{
    static const char *const N[M2K_TRACKS] = {"A", "B", "C", "D"};
    for (int i = 0; i < M2K_TRACKS; i++) {
        const int x = 22 + i * 56, v = PAT(cur_pat)->kit[i][P_VOL], h = 84 * v / 127;   /* (the timbre's VOL) */
        pen(COL_DIM); frame(x, 70, 28, 86, 1);
        pen(COL_BONE);
        if (h) rect(x + 2, 155 - h, 24, h, 1);
        text_c(&F_S, x + 14, TY(162), N[i], TX_INK, 0);
    }
}
/* ENV 4/4 (last since 0.9.5, the owner's: AHD, then the filter): the timbre into the reverb, its TIME and its RES, each send a bar, the dry straight on through the LPG (a
 * gate that closes as LPG rises) */
static void pic_send(void)
{
    char o[4];
    pen(COL_GOLD);
    disc(26, 112, 13, 1);
    o[0] = (char)('A' + ui.trk); o[1] = 0;
    text_c(&F_S, 26, TY(108), o, TX_PAPER, 0);
    pen(COL_BONE);
    arrow_r(44, 228, 112);                                          /* the dry, whole */
    static const uint8_t P[3] = {P_RSND, P_DSND, P_CMIX};
    static const char *const N[3] = {"VERB", "TIME", "RES"};
    for (int i = 0; i < 3; i++) {
        const int y = i == 0 ? 66 : i == 1 ? 130 : 154, v = kv(P[i]);   /* (inside PIC_Y0..PIC_Y1) */
        pen(v ? COL_BONE : COL_DIM);
        tline(60, 112, 96, y + 9, 2);
        rframe(100, y, 70, 20, 2, 1);
        text_c(&F_S, 135, TY(y + 5), N[i], TX_INK, 0);
        frame(178, y + 4, 50, 12, 1);
        if (v) { pen(COL_GOLD); rect(180, y + 6, 46 * v / 127, 8, 1); }
    }
    const int lg = kv(P_LPG);                                        /* LPG: two jaws on the dry, closer as it rises */
    pen(lg ? COL_GOLD : COL_DIM);
    const int gap = 12 - lg * 10 / 127;
    rect(196, 96, 10, 16 - gap, 1); rect(196, 113 + gap, 10, 16 - gap, 1);
}

/* ENV 2/4 FILT: the low-pass's response, flat to the cutoff, its peak RES's, falling past it; DRIV a soft clip's curve
 * before it */
static void pic_filt(void)
{
    const int cut = 64 + kv(P_FCUT) * 164 / 127, res = kv(P_FRES), drv = kv(P_FDRV), base = 160;
    int lx = 64, ly = base - 40;
    pen(COL_DIM);
    hline(64, base, 168, 1);
    pen(COL_BONE);
    for (int x = 64; x <= 232; x += 2) {
        const int d = x - cut;
        int y = base - 40;
        if (d > -24 && d <= 0) y -= (res * (24 + d)) / 96;           /* the peak rising to the cutoff */
        if (d > 0) y = base - 40 - (res * (16 - (d < 16 ? d : 16))) / 64 + d * d / 24;
        if (y > base) y = base;
        tline(lx, ly, x, y, 2);
        lx = x; ly = y;
    }
    pen(drv ? COL_GOLD : COL_DIM);                                  /* DRIV: the input's curve, steeper and flatter-topped */
    frame(8, 84, 44, 60, 1);
    int px0 = 10, py0 = 114;
    for (int i = 0; i <= 40; i += 2) {
        const int32_t xin = (i - 20) * 1638 * (16 + drv / 4) / 16;   /* -32760 .. 32760, x1 .. x9 */
        const int y = 114 - (sat_soft(xin) * 26) / 32767;
        if (i) tline(px0, py0, 10 + i, y, 2);
        px0 = 10 + i; py0 = y;
    }
}
/* ENV 3/4 FILT: its own AD (ATK, DEC) as tall as ENV reaches; KTRK a slope under it */
static void pic_filt2(void)
{
    const int fe = envb_val(kv(P_FENV)), a = 4 + kv(P_FATK) * 70 / 127, d = 10 + kv(P_FDEC) * 120 / 127, kt = kv(P_FKTR);
    const int x0 = 12, foot = fe < 0 ? 72 : 150, top = fe < 0 ? foot + 10 - fe * 66 / 127 : foot - 10 - fe * 70 / 127;   /* (down:
                                                                          * hung from the top, its peak a dip) */
    pen(fe ? COL_BONE : COL_DIM);
    tline(x0, foot, x0 + a, top, 2);
    tline(x0 + a, top, x0 + a + d > 226 ? 226 : x0 + a + d, foot, 2);
    pen(COL_DIM);
    hline(x0, fe < 0 ? foot - 3 : foot + 3, 216, 1);
    pen(COL_GOLD);
    disc(x0 + a, top, 4, 1);
    pen(kt ? COL_BONE : COL_DIM);                                   /* KTRK: the cutoff up the keys */
    for (int k = 0; k < 6; k++) rect(150 + k * 13, 166, 10, 8, 0), frame(150 + k * 13, 166, 10, 8, 1);
    tline(150, 164, 226, 164 - kt * 24 / 127, 2);
}

/* SEL RES (0.9.3: one page): the timbre into its swinging line and out -- DEP how far the echo's wave swings, SPD how
 * many swings, FB its loop back (gold, its height how much, under the line when negative), LP the wet's top falling
 * past its corner; dim with RES SEND at 0 */
static void pic_chor1(void)
{
    const int dep = kv(P_CDEP), spd = kv(P_CSPD), fb = kv(P_CFB) - 64, lp = kv(P_CLP), on = kv(P_CMIX) != 0;
    const int cy = 100, h = 2 + dep * 22 / 127, cyc = 1 + spd * 6 / 127;
    pen(COL_BONE);
    rect(10, cy - 14, 6, 28, 1);                                    /* the dry */
    pen(COL_DIM);
    hline(16, cy, 14, 1);
    pen(on ? COL_GOLD : COL_DIM);
    wave_draw(0, 30, 196, cy, h, cyc);                              /* DEP, SPD: the swing */
    pen(on ? COL_BONE : COL_DIM);
    wave_draw(0, 30, 196, cy + 1, -h, cyc);
    if (fb) {                                                       /* FB: the loop back, under the wave */
        const int a = (fb < 0 ? -fb : fb) * 14 / 64 + 2, y = cy + 26 + (fb < 0 ? 4 : 0);
        pen(fb > 0 ? COL_GOLD : COL_DIM);
        rect(30, y, 196, 2, 1);
        rect(224, y - a, 2, a, 1); rect(30, y - a, 2, a, 1);
        arrow_l(32, 60, y);
    }
    pen(COL_BONE);                                                  /* LP: flat, then falling past its corner */
    const int c = 20 + lp * 190 / 127;
    int lx = 14, ly = 148;
    for (int x = 14; x <= 226; x += 2) {
        int y = x < c ? 148 : 148 + (x - c) * (x - c) / 40;
        if (y > 172) y = 172;
        tline(lx, ly, x, y, 2);
        lx = x; ly = y;
    }
}

/* FX VERB 1/2: the tail, a bar a pass: PRE its gap before it, DCAY its length, SIZE its height, DAMP the passes that
 * go dark */
static void pic_verb(void)
{
    const int v = gv(G_VERB), damp = gv(G_DAMP), size = gv(G_RSIZ), pre = gv(G_RPRE);
    const int x0 = 10 + pre * 60 / 127;
    pen(COL_GOLD);
    rect(4, 76, 4, 96, 1);                                          /* the send's hit */
    pen(COL_DIM);
    hline(8, 171, x0 - 8, 1);
    if (!v) { hline(x0, 171, 230 - x0, 1); pen(COL_BONE); return; }   /* off: no tail */
    const int len = 20 + v * (220 - x0) / 127, top = 40 + size * 56 / 127, dark = len * (127 - damp) / 127 + 6;
    for (int i = 0; i < len && x0 + i < 232; i += 3) {
        const int h = top * (len - i) / len;
        pen(i < dark ? COL_BONE : COL_DIM);
        if (h > 0) vline(x0 + i, 172 - h, h, 1);
    }
    pen(COL_BONE);
}
/* FX VERB 2/2 (FX 4/4, last since 0.9.5, the owner's: VERB, GLUE, VELNS, then this): DIFF the echoes smeared (from a few dots to a cloud), MOD their sway, WDTH the room's two sides apart */
static void pic_verb2(void)
{
    const int dif = gv(G_RDIF), mod = gv(G_RMOD), ad = gv(G_ADPC), dr = gv(G_DRIV);
    uint32_t seed = 0x5EEDu;
    const int n = 6 + dif * 40 / 127;
    pen(COL_BONE);
    for (int i = 0; i < n; i++) {
        const int x = 10 + (int)(noise_step(&seed) % 110u), y = 70 + (int)(noise_step(&seed) % 44u);
        rect(x, y, 3, 3, 1);
    }
    pen(mod ? COL_GOLD : COL_DIM);
    wave_draw(0, 132, 96, 92, 2 + mod * 18 / 127, 3);
    pen(ad ? COL_BONE : COL_DIM);
    const int st = 2 + ad / 6;
    int lx = 10, ly = 144;
    for (int x = 10; x <= 112; x += st) {
        const int y = 144 - (sinp((uint32_t)(x - 10) * (0xFFFFFFFFu / 102u * 2u)) * 22) / 32767;
        tline(lx, ly, x, ly, 2); tline(x, ly, x, y, 2);
        lx = x; ly = y;
    }
    pen(dr ? COL_GOLD : COL_DIM);
    lx = 128; ly = 144;
    for (int x = 128; x <= 228; x += 2) {
        const int32_t s = sinp((uint32_t)(x - 128) * (0xFFFFFFFFu / 100u * 2u)) * (16 + dr / 2) / 16;
        const int y = 144 - (sat_soft(s) * 22) / 32767;
        tline(lx, ly, x, y, 2);
        lx = x; ly = y;
    }
}
/* FX GLUE: the plate pressed by AMT (the gain taken now, dB), MIX a bar, and where it sits: before or after the reverb */
/* POS on GLUE's and VELNS's pages: the whole way, so where the filter is reads at a glance (the owner's: AFTER kept,
 * the filter then before it) -- BEFORE: it, the timbres' FILT, VERB; AFTER: FILT, VERB, it */
static void pos_row(const char *me, int pre, int on)
{
    const char *const L[3] = {pre ? me : "FILT", pre ? "FILT" : "VERB", pre ? "VERB" : me};
    const int mi = pre ? 0 : 2;
    for (int i = 0; i < 3; i++) {
        const int x = 6 + i * 82;
        if (i == mi) { pen(on ? COL_GOLD : COL_DIM); rfill(x, 146, 64, 22, 1); text_c(&F_S, x + 32, TY(151), L[i], TX_PAPER, 0); }
        else { pen(COL_BONE); rframe(x, 146, 64, 22, 2, 1); text_c(&F_S, x + 32, TY(151), L[i], TX_INK, 0); }
        pen(COL_BONE);
        if (i < 2) arrow_r(x + 66, x + 81, 157);
    }
}
static void pic_glue(void)
{
    const int on = gv(G_GAMT) != 0, amt = on ? gv(G_GAMT) : gv(G_GKEEP), mix = gv(G_GMIX), pre = gv(G_GPOS) >= 64;
    pen(on ? COL_BONE : COL_DIM);
    rframe(8, 68, 100, 64, 3, 1);
    const int sq = amt * 22 / 127;                                  /* AMT: the plate pressed down */
    rfill(18, 78 + sq, 80, 44 - sq, 1);
    if (on) {
        char o[8];
        s_int(o, -((PAT(cur_pat)->glob[G_GPOS] >= 64 ? glue_pre : glue).gr * 6 / 256));                         /* the gain taken now, dB (gr: log2 Q8) */
        pen(COL_GOLD);
        text_c(&F_L, 170, 80, o, TX_INK, 0);
        pen(COL_DIM);
        text_c(&F_S, 170, TY(114), "DB NOW", TX_INK, 0);
    }
    pen(COL_BONE);
    frame(120, 124, 110, 10, 1);
    if (mix) { pen(on ? COL_GOLD : COL_DIM); rect(122, 126, 106 * mix / 127, 6, 1); }
    pos_row("GLUE", pre, on);
}
/* FX VELNS (0.3): the source (A, B, A+B) and its tone (dark: smooth, open: jagged) times the mix, as deep as DPTH, its
 * peaks flattened and its body thickened by SAT; and where it sits: before the filter and the reverb (0.9.1) */
static void pic_velns(void)
{
    const int src = (gv(G_VSRC) * VSRC_N) >> 7, ton = gv(G_VTON), dp = gv(G_VDP1 + ui.trk), sat = gv(G_VSAT), cap = 20 - sat * 8 / 127;
    /* the source: A B C D, A+B, ALL (0.9.3) -- the timbres it takes lit */
    for (int i = 0; i < M2K_TRACKS; i++) {
        const int x = 8 + i * 23, on = src < M2K_TRACKS ? src == i : src == M2K_TRACKS + 1 || i < 2;
        const char nm[2] = {(char)('A' + i), 0};
        if (on) { pen(COL_GOLD); rfill(x, 68, 20, 18, 1); text_c(&F_S, x + 10, TY(72), nm, TX_PAPER, 0); }
        else { pen(COL_DIM); rframe(x, 68, 20, 18, 1, 1); text_c(&F_S, x + 10, TY(72), nm, TX_INK, 0); }
    }
    uint32_t seed = 99u;                                            /* the source as heard, its tone: from smooth to grit */
    pen(COL_GOLD);
    int lx = 104, ly = 77;
    for (int x = 104; x <= 228; x += 2) {
        const int jit = (int)(noise_step(&seed) % 13u) - 6;
        const int y = 77 - (sinp((uint32_t)(x - 104) * (0xFFFFFFFFu / 124u * 3u)) * 8) / 32767 + jit * ton / 127;
        tline(lx, ly, x, y, 2);
        lx = x; ly = y;
    }
    pen(COL_BONE);
    seed = 77u;                                                     /* the mix, carved by it as deep as DPTH */
    for (int i = 0; i < 110; i++) {
        const uint32_t ph = (uint32_t)i * ((0xFFFFFFFFu / 110u) * 3u);
        const int env = 20 - (((32767 - sinp(ph)) >> 1) * dp / 127) * 18 / 32767;
        int a = (int)(noise_step(&seed) % (uint32_t)(env > 1 ? env : 1));
        a = a * (64 + sat) / 64;                                    /* SAT: louder, its tops cut flat */
        if (a > cap) a = cap;
        vline(10 + i * 2, 118 - a, 2 * a + 1, 1);
    }
    pos_row("VELNS", 1, dp != 0 || sat != 0);
}
static void pic_gtime(void)
{
    char o[8];
    s_int(o, (int)seq_bpm());
    pen(COL_BONE);
    text_c(&F_L, 120, 74, o, TX_INK, 0);
    const int sw = gv(G_SWNG) * 8 / 127;
    for (int i = 0; i < 4; i++) {
        const int x = 24 + i * 52;
        pen(i ? COL_GOLD : COL_BONE);
        rfill(x, 132, 12, 28, 1); rfill(x + 14 + sw, 132, 12, 28, 1);
    }
}

/* GLO SET (0.9.3: SET and PLAY one page): the patterns used, the battery, the two cores' load, the version */
static void pic_gset(void)
{
    char o[16];
    int used = 0;
    for (int i = 0; i < M2K_PATTERNS; i++) used += pat_has_trigs(i) != 0;
    pen(COL_BONE);
    text(&F_S, 8, TY(70), "PATTERNS", TX_INK, 0);
    s_int(s_cpy(s_int(o, used), "/"), M2K_PATTERNS);
    text_r(&F_S, 232, TY(70), o, TX_INK, 0);
    frame(96, 70, 80, 10, 1);
    pen(COL_GOLD); rect(98, 72, 76 * used / M2K_PATTERNS, 6, 1);
    pen(COL_BONE);
    text(&F_S, 8, TY(92), "BATTERY", TX_INK, 0);
    frame(96, 90, 40, 14, 1); rect(136, 94, 3, 6, 1);
    /* scale (0.3: 0.2's 600 .. 900 left it empty, black, on the FM-1): ~520 empty .. ~595 full on the ch3
     * divider, full from 85 %, under a tenth blinking; the web has none (half) */
    const int bb = batt_pct(), bp = bb < 0 ? 50 : bb;
    const int lv = bp >= 85 ? 36 : bp * 36 / 85;
    if (bp >= 10 || ((ui.now >> 9) & 1)) rect(98, 92, lv, 10, 1);
    if (ui.ui_batt_raw > 0) { s_cpy(s_int(o, bp), "%"); text_r(&F_S, 232, TY(92), o, TX_INK, 0); }
    for (int c = 0; c < 2; c++) {                     /* (PLAY's: the cores' load, with CPU messages on) */
        const int y = 114 + c * 22, v = c ? cpu.c2 : cpu.c1;
        pen(COL_BONE);
        text(&F_S, 8, TY(y), c ? "CPU2" : "CPU1", TX_INK, 0);
        if (!cpu.on || v < 0) s_cpy(o, "-"); else s_cpy(s_int(o, v), "%");
        text_r(&F_S, 232, TY(y), o, TX_INK, 0);
        frame(96, y, 80, 10, 1);
        pen(c ? COL_BONE : COL_GOLD);
        if (cpu.on && v > 0) rect(98, y + 2, 76 * CLAMP(v, 0, 100) / 100, 6, 1);
    }
    pen(COL_BONE);
    text(&F_S, 8, TY(158), "RAGANA", TX_INK, 0);
    pen(COL_DIM);
    text_r(&F_S, 232, TY(158), M2K_VER[0] ? "V" M2K_VER : "V.XX", TX_INK, 0);
}

/* GLO MIDI (0.9.3: MIDI and IN one page): each timbre's channel (A's, the rest after it); the notes in from USB, TRS
 * or both */
static void pic_gmidi(void)
{
    char o[8];
    for (int t = 0; t < M2K_TRACKS; t++) {
        const int y = 78 + t * 25;
        pen(COL_BONE);
        disc(18, y, 10, 1);
        o[0] = (char)('A' + t); o[1] = 0;
        text_c(&F_S, 18, TY(y - 4), o, TX_PAPER, 0);
        pen(COL_GOLD);
        arrow_r(32, 52, y);
        s_int(s_cpy(o, "CH "), 1 + ((((store_.set[S_MCH] * 16) >> 7) + t) & 15));
        text(&F_S, 58, TY(y - 4), o, TX_INK, 0);
    }
    const int f = (store_.set[S_NTIN] * 4) >> 7;            /* BOTH USB TRS OFF */
    pen(f == 0 || f == 1 ? COL_BONE : COL_DIM);
    rframe(124, 72, 44, 22, 2, 1); text_c(&F_S, 146, TY(77), "USB", TX_INK, 0);
    if (f == 0 || f == 1) { pen(COL_GOLD); tline(168, 83, 200, 110, 2); }
    pen(f == 0 || f == 2 ? COL_BONE : COL_DIM);
    rframe(124, 132, 44, 22, 2, 1); text_c(&F_S, 146, TY(137), "TRS", TX_INK, 0);
    if (f == 0 || f == 2) { pen(COL_GOLD); tline(168, 143, 200, 116, 2); }
    pen(COL_BONE);
    rfill(200, 94, 34, 44, 1);
    text_c(&F_S, 217, TY(110), "R", TX_PAPER, 0);
}

static void picture(int page)
{
    const int m = PAT(cur_pat)->machine[ui.trk] % M_COUNT;
    switch (page) {
    case PG_TONE1: if (m == M_SPIGA) pic_spiga1(); else if (m == M_MODAL) pic_modal1(); else if (m == M_SWARM) pic_swarm1(); else pic_wshp1(); break;
    case PG_TONE2: if (m == M_SPIGA) pic_spiga2(); else if (m == M_MODAL) pic_modal2(); else pic_xfade(kv(P_SYN + 4), m == M_WSHP); break;
    case PG_AHD: pic_ahd(); break;
    case PG_SEND: pic_send(); break;
    case PG_FILT: pic_filt(); break;
    case PG_FILT2: pic_filt2(); break;
    case PG_CHOR1: pic_chor1(); break;
    case PG_VERB: pic_verb(); break;
    case PG_VERB2: pic_verb2(); break;
    case PG_TIME1: pic_time1(); break;
    case PG_TIME2: pic_time2(); break;
    case PG_AGIT1: pic_agit1(); break;
    case PG_AGIT2: pic_agit2(); break;
    case PG_ARP: pic_arp(); break;
    case PG_LFO: pic_lfo(); break;
    case PG_SNH: pic_snh(); break;
    case PG_MIX: pic_mix(); break;
    case PG_GLUE: pic_glue(); break;
    case PG_VELNS: pic_velns(); break;
    case PG_GTIME: pic_gtime(); break;
    case PG_GSET: pic_gset(); break;
    case PG_GMIX: pic_gmix(); break;
    case PG_GMIDI: pic_gmidi(); break;
    default: break;
    }
    pen(COL_BONE);
}

static void page_draw(void)
{
    const int page = ui.page;
    const kn_t *k = page_knobs(page);
    char nm[24], v[24];
    header();
    if (page == PG_PRESETS) { pen(COL_DIM); dots_h(4, RULE_Y, M2K_W - 8); pen(COL_BONE); }   /* (no knobs: PRESETS turns it) */
    else knob_row(k);
    picture(page);
    if (page == PG_HOME) home_lanes();
    if (page == PG_GRID) {
        grid_pads();

    }
    if (page == PG_PRESETS) presets_list();
    if (page == PG_NAME) name_page();
    int c = pg.cap[page];
    if (k[c].icon == K_NONE) c = 0;
    if (page == PG_PRESETS) {
        s_cpy(nm, "PRESET ");
        slot_text(nm + 7, ui.pre);
        caption(nm, snd[ui.pre].name[0] ? snd[ui.pre].name : "EMPTY", 0);
    } else if (page == PG_NAME && pg.edit < 0) {
        s_int(s_cpy(nm, "CHARACTER "), ui.ncur + 1);
        ui_text(3, v);
        caption(nm, v, 0);
    } else if (page == PG_GRID && !ui.nheld && pg.edit < 0 && pat_has_trigs(cur_pat)) {
        caption("HOLD STEP", "P-LOCK", 0);       /* (HOME's knobs without one: a knob turned, its caption) */
    } else if (((page == PG_GRID && !ui.nheld) || page == PG_HOME) && pg.edit < 0 && !pat_has_trigs(cur_pat)) {
        s_cpy(nm, "PATTERN ");                             /* (the mockups' empty pattern) */
        pat_label(nm + 8, cur_pat);
        caption(nm, "EMPTY", 0);
    } else if (page == PG_GRID && pg.edit < 0) {
        s_int(s_cpy(nm, "STEP "), ui.gsel + 1);
        note_name(v, gstep()->note);
        caption(nm, v, 0);
    } else if (page == PG_HOME && pg.edit < 0) {
        s_cpy(nm, "PATTERN");
        pat_label(v, cur_pat);
        if (sq.playing && sq.queued != cur_pat) { s_cpy(v + 3, " > "); pat_label(v + 6, sq.queued); }
        caption(nm, v, 0);
    } else {
        kn_name(&k[c], nm);
        kn_text(&k[c], v);
        /* tag before the value: a held step's lock on it, LOCK in reverse; recording, REC blinking */
        const int lk = k[c].where == W_KIT && ui.kmode == KM_GRID && ui.nheld && lock_find(ui.trk, ui.held[0], k[c].idx) >= 0;
        const int rec = !lk && k[c].where == W_KIT && sq.rec && sq.playing;
        if (k[c].fmt == F_AMODE && !lk && !rec)                 /* (MODE: its hint; with a tag, its short name to fit) */
            s_cpy(v, O_AMODE_L[amode_of(kit_shown(P_AGAT), kit_shown(P_ALOOP))]);
        caption(nm, v, kn_moved(&k[c]));
        if (lk || rec) {
            const char *tg = lk ? "LOCK" : "REC";
            const int tw = text_w(&F_S, tg, 0), x = M2K_W - 5 - text_w(&F_S, v, 0) - 8 - tw;
            pen(COL_BONE);
            if (lk || (ui.now >> 8 & 1)) { rfill(x - 3, CAP_Y - 2, tw + 6, 14, 1); text(&F_S, x, TY(CAP_Y), tg, TX_PAPER, 0); }
            else text(&F_S, x, TY(CAP_Y), tg, TX_INK, 0);
        }
    }
    if (page != PG_NAME) steps_row(ui.trk);
    footer(page);
    step_card();
    layer_draw();
    card_draw();
    toast_draw();
    ask_draw();
}

/* ---------------------------------------------------------------------------------------------- the controls */
/* the keys' places: the 16 lower ("white": F G A B C D E ..., from F3) and the 11 upper; -1 the other kind */
/* ------------------------------------------------------------------------------- the controls */
/* The controls: GRID's keys, the steps held, REC (live locks, step entry, Ready, FILL),
 * the verbs (REC copies, PLAY pastes, SEQ clears: on the pattern, the timbre's steps, the patterns picked, the sound, the
 * steps held), undo and redo, the layers (HOME, GLO, SEQ, EDIT; latched by a double tap), LFO's knobs that come back,
 * GLO's mutes, solos, fill and tap tempo, CTRL ALL, OCT- + a knob, the knobs' speed, SAVE tapped and held */
static int white_of(int k) { static const int8_t W[12] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6}; int w = W[k % 12]; return w < 0 ? -1 : w + 7 * (k / 12); }
static int black_of(int k) { static const int8_t B[12] = {-1, 0, -1, 1, -1, 2, -1, -1, 3, -1, 4, -1}; int b = B[k % 12]; return b < 0 ? -1 : b + 5 * (k / 12); }

#define TAP_MS 300                     /* a tap: shorter (a step's key, a layer's button) */
#define LAYER_MS 400                   /* a layer's button let go sooner with nothing done: its own press */
static const uint8_t COND_ORDER[25] = {C_ALWAYS, C_P90, C_P75, C_P60, C_P50, C_P40, C_P33, C_P25, C_P12, C_P10, C_1_2, C_2_2,
                                       C_1_3, C_2_3, C_3_3, C_1_4, C_2_4, C_3_4, C_4_4, C_1ST, C_N1ST, C_PRE, C_NPRE, C_FILL, C_NFILL};
static const char *const COND_ON[25] = {"100%", "90%", "75%", "60%", "50%", "40%", "33%", "25%", "12%", "10%", "1:2",
                                        "2:2", "1:3", "2:3", "3:3", "1:4", "2:4", "3:4", "4:4", "1ST", "!1ST", "PRE", "!PRE",
                                        "FILL", "!FIL"};
#define COND_NAME(c) COND_ON[cond_place(c)]
static int cond_place(int c) { for (int i = 0; i < 25; i++) if (COND_ORDER[i] == c) return i; return 0; }
static const char *cond_name(int c) { return COND_NAME(c); }
static int grid_on(void) { return ui.kmode == KM_GRID; }
static int view_len(void) { int a = seq_len(), b = tlen_of(ui.trk); return a > b ? a : b; }
static void held_sync(void) { ui.gheld = (int8_t)(ui.nheld ? ui.held[0] : -1); ui.gheld_t = ui.held_t; }
static char *s_tim(char *o, int t) { o[0] = (char)('A' + t); o[1] = 0; return o + 1; }

/* ---- undo: one level, the open pattern before the last undoable action; GLO + OCT- swaps it back, GLO + OCT+ again
 *. A paste or a clear done again within 3 s undoes it */
static struct { uint8_t ok, redo, noun, verb, trk; uint32_t t; char knob[20]; } undo;
static int s_len(const char *a) { int n = 0; while (a[n]) n++; return n; }
static void undo_mark(int noun, int verb)
{
    m_cpy(&undo_pat, PAT(cur_pat), sizeof undo_pat);
    undo.ok = 1; ui.undo_ok = 1; undo.redo = 0; undo.noun = (uint8_t)noun; undo.verb = (uint8_t)verb; undo.trk = ui.trk; undo.t = ui.now;
    undo.knob[0] = 0;
}
/* what the undo takes back, under UNDO (the mockup's "A: TIME DECAY"): the timbre, then the action or the knob */
static const char *const SEQ_TOOL[8];
static void undo_what(char *o)
{
    const int v = undo.verb;
    const char *w = 0;
    int tim = 0;
    switch (undo.noun) {
    case N_PAT:
        if (v == 21 && undo.knob[0]) { s_cpy(o, undo.knob); return; }
        w = v == V_PASTE ? "PATTERN PASTE" : v == V_CLEAR ? "PATTERN CLEAR" : v == 9 ? "RELOAD" : v == 22 ? "LFO LINK"
          : v == 23 ? "CTRL ALL" : 0;
        break;
    case N_TRK:
        tim = 1;
        w = v >= 10 && v < 18 ? SEQ_TOOL[v - 10] : v == 18 ? "P LOCKS" : v == V_PASTE ? "STEPS PASTE" : "STEPS CLEAR";
        break;
    case N_PICK: w = v == V_PASTE ? "PICKED PASTE" : "PICKED CLEAR"; break;
    case N_SND: tim = 1; w = v == V_PASTE ? "SOUND PASTE" : "SOUND INIT"; break;
    default: tim = 1; w = v == V_PASTE ? "STEPS PASTE" : v == V_CLEAR ? "STEP LOCKS" : "STEPS"; break;
    }
    if (!w) { pat_label(o, cur_pat); return; }
    if (tim) { o = s_tim(o, undo.trk); *o++ = ':'; *o++ = ' '; }
    s_cpy(o, w);
}
static void pattern_restore(const m2k_pattern_t *src)
{
    m_cpy(PAT(cur_pat), src, sizeof *src);
    lockmap_build();
    for (int t = 0; t < M2K_TRACKS; t++) m_cpy(trk[t].eff, PAT(cur_pat)->kit[t], P_COUNT);
}
static void undo_do(int redo)
{
    if (!undo.ok || !ui.undo_ok || undo.redo != redo) { toast(redo ? "NOTHING TO REDO" : "NOTHING TO UNDO", 0); return; }
    m_cpy(&pat_tmp, PAT(cur_pat), sizeof pat_tmp);
    pattern_restore(&undo_pat);
    m_cpy(&undo_pat, &pat_tmp, sizeof undo_pat);
    undo.redo = (uint8_t)!redo;
    char w[24];
    undo_what(w);
    toast(redo ? "REDO" : "UNDO", w);
}
static int undo_repeat(int noun, int verb)
{
    if (!undo.ok || undo.redo || undo.noun != noun || undo.verb != verb || undo.trk != ui.trk || ui.now - undo.t > 3000u) return 0;
    undo_do(0);
    return 1;
}

/* ---- the steps */
static void held_remove(int s)
{
    int j = 0;
    for (int i = 0; i < ui.nheld; i++)
        if (ui.held[i] != s) { ui.held[j] = ui.held[i]; ui.held_added[j] = ui.held_added[i]; j++; }
    ui.nheld = (uint8_t)j;
    held_sync();
}
static void step_remove(int t, int s)                /* a trig taken away: its condition, ratchet and locks with it */
{
    m2k_step_t *st = &PAT(cur_pat)->step[t][s];
    st->flags = 0; st->cond = 0; st->rtrg = 0;
    lock_clear_step(t, s);
}
static void trig_place(int t, int s)                 /* the last note played on the timbre */
{
    m2k_step_t *st = &PAT(cur_pat)->step[t][s];
    st->flags = ST_TRIG;
    st->note = ui.note[t];
}
/* a long note (a step held, then a later empty one pressed): a GATE lock of its length and HOLD 127 (the AHD holds
 * while the gate lasts), up to 8 steps; the same again gives the sound's own length back */
static int span_of(int t, int s)
{
    const m2k_pattern_t *p = PAT(cur_pat);
    const int g = lock_find(t, s, P_GATE), h = lock_find(t, s, P_HOLD);
    return g < 0 || h < 0 || p->lock[h].val != 127 ? 0 : (p->lock[g].val + 8) >> 4;
}
static int span_tap(int end)
{
    m2k_pattern_t *p = PAT(cur_pat);
    const int t = ui.trk, s = ui.held[0], n = end - s + 1;
    if (ui.nheld != 1 || end <= s || (p->step[t][end].flags & ST_TRIG) || ui.now - ui.held_t < TAP_MS) return 0;
    ui.held_edit = 1;
    if (n > SPAN_MAX) { toast("MAX LENGTH 8", "STEPS"); ui.toast_gold = 1; return 1; }   /* (the owner's words) */
    undo_mark(N_STEP, 20);
    if (span_of(t, s) == n) {
        p->lock[lock_find(t, s, P_GATE)].trk = 0xFF;
        p->lock[lock_find(t, s, P_HOLD)].trk = 0xFF;
        lockmap_build();
        toast("LENGTH", "THE SOUND'S OWN");
    } else if (!lock_set(t, s, P_GATE, n * 16 > 127 ? 127 : n * 16) || !lock_set(t, s, P_HOLD, 127)) toast("LOCKS FULL", "SOME LOCKS LOST");
    else { char o[12]; s_cpy(s_int(o, n), " STEPS"); toast("LENGTH", o); }
    return 1;
}
/* a page key in GRID: the page; tapped again, the view follows the playhead. Held: the pattern ends with that page, new
 * steps a copy of the pattern so far (page_length) */
static void page_key(int pgi)
{
    char a[16], o[24];
    s_int(s_cpy(a, "PAGE "), pgi + 1);
    if (pgi * 16 >= view_len()) { s_int(s_cpy(o, "PAST THE END, HOLD: "), (pgi + 1) * 16); toast(a, o); return; }
    if (pgi == ui.gpage && !ui.follow) { ui.follow = 1; toast(a, "FOLLOWS THE PLAY"); return; }
    ui.gpage = (uint8_t)pgi;
    ui.follow = 0;
    s_int(s_cpy(s_int(s_cpy(o, "STEPS "), pgi * 16 + 1), "-"), pgi * 16 + 16);
    toast(a, o);
}
static int page_length(int pgi)
{
    m2k_pattern_t *p = PAT(cur_pat);
    int old = seq_len(), len = (pgi + 1) * 16, lost = 0;
    if (len > old) {
        for (int t = 0; t < M2K_TRACKS; t++)
            for (int s = old; s < len && !p->glob[G_TLEN1 + t]; s++) { p->step[t][s] = p->step[t][s % old]; lock_clear_step(t, s); }
        for (int i = 0; i < M2K_LOCKS; i++) {
            m2k_lock_t l = p->lock[i];
            if (l.trk >= M2K_TRACKS || l.step >= old || p->glob[G_TLEN1 + l.trk]) continue;
            for (int s = l.step + old; s < len; s += old) lost |= !lock_set(l.trk, s, l.param, l.val);
        }
    }
    p->glob[G_LEN] = (uint8_t)len;
    ui.gpage = (uint8_t)pgi;
    ui.follow = 0;
    char o[20];
    s_cpy(s_int(s_cpy(o, "PATTERN "), len), " STEPS");
    toast(o, lost ? "LOCKS FULL: SOME LOST" : 0);
    return lost;
}
/* step entry: REC armed while stopped, the keys playing: each note the next step, EDIT a rest, PRESETS the cursor */
static int step_entry(void) { return sq.rec && !sq.playing && !grid_on() && !sq.ready; }
static void entry_show(const char *what)
{
    char o[16];
    s_int(s_cpy(o, "STEP "), ui.cursor + 1);
    toast(o, what);
    ui.gpage = (uint8_t)(ui.cursor / 16);
    ui.follow = 0;
}
static void entry_write(int note)
{
    if (ui.cursor >= tlen_of(ui.trk)) ui.cursor = 0;
    m2k_step_t *st = &PAT(cur_pat)->step[ui.trk][ui.cursor];
    st->flags = ST_TRIG; st->note = (uint8_t)note; st->cond = C_ALWAYS; st->rtrg = 0;
    lock_clear_step(ui.trk, ui.cursor);
    char n[8];
    note_name(n, note);
    entry_show(n);
    ui.cursor = (uint8_t)((ui.cursor + 1) % tlen_of(ui.trk));
}
/* the steps held: their condition and ratchet (OCT- / OCT+), their note (SELECT, heard) */
static void held_step_edit(int dcond, int drtrg)
{
    m2k_pattern_t *p = PAT(cur_pat);
    for (int i = 0; i < ui.nheld; i++) {
        m2k_step_t *st = &p->step[ui.trk][ui.held[i]];
        if (dcond) st->cond = COND_ORDER[CLAMP(cond_place(st->cond) + dcond, 0, 24)];
        if (drtrg) st->rtrg = (uint8_t)CLAMP((st->rtrg ? st->rtrg : 1) + drtrg, 1, 4);
    }
    ui.held_edit = 1;
    if (ui.nheld) {
        const m2k_step_t *st = &p->step[ui.trk][ui.held[0]];
        char o[8];
        if (dcond) toast("CONDITION", COND_NAME(st->cond));
        else { s_int(o, st->rtrg ? st->rtrg : 1); toast("RATCHET", o); }
    }
}
static void held_note(int d)
{
    m2k_pattern_t *p = PAT(cur_pat);
    for (int i = 0; i < ui.nheld; i++) {
        m2k_step_t *st = &p->step[ui.trk][ui.held[i]];
        st->note = (uint8_t)CLAMP(st->note + d, 12, 120);
        ui.note[ui.trk] = st->note;
    }
    ui.held_edit = 1;
    m_cpy(trk[ui.trk].eff, p->kit[ui.trk], P_COUNT);
    if (ui.nheld) {
        apply_locks(ui.trk, ui.held[0]);
        voice_on(ui.trk, p->step[ui.trk][ui.held[0]].note, 100, 0);
        trk[ui.trk].gate_left = gate_blocks(ui.trk);
    }
}

/* ---- the verbs: REC copies, PLAY pastes, SEQ clears (steps and locks only: no clear touches a timbre's sound, 0.6, the owner's); on what is held. GLO: the pattern (the
 * timbre's steps in GRID); HOME: the patterns picked; EDIT: the sound; SEQ: the timbre's steps; a step held: the steps */
static struct { uint8_t ok, machine, kit[P_COUNT]; } snd_clip;
static struct { uint8_t ok; m2k_step_t st[M2K_STEPS]; uint16_t nlk; m2k_lock_t lk[M2K_LOCKS]; } trk_clip POOL;
static struct { uint8_t ok, n, off[8]; m2k_step_t st[8]; uint8_t nlk; m2k_lock_t lk[64]; } step_clip;
static void track_clear(m2k_pattern_t *p, int t)
{
    for (int s = 0; s < M2K_STEPS; s++) { p->step[t][s].flags = 0; p->step[t][s].cond = 0; p->step[t][s].rtrg = 0; }
    for (int i = 0; i < M2K_LOCKS; i++) if (p->lock[i].trk == t) p->lock[i].trk = 0xFF;
}
static void pattern_clear(m2k_pattern_t *p)
{
    for (int t = 0; t < M2K_TRACKS; t++) track_clear(p, t);
}
static int picked(int n) { return (ui.pick[n >> 3] >> (n & 7)) & 1; }
static void verb(int noun, int v)
{
    m2k_pattern_t *p = PAT(cur_pat);
    const int t = ui.trk;
    char a[24], o[24];
    s_tim(a, t);
    if (v != V_COPY && undo_repeat(noun, v)) return;
    switch (noun) {
    case N_PAT:
        if (v == V_COPY) { m_cpy(&clip_pat, p, sizeof clip_pat); ui.clip_ok = 1; pat_label(a, cur_pat); toast(a, "COPIED"); return; }
        if (v == V_PASTE) {
            if (!ui.clip_ok) { toast("NOTHING COPIED", 0); ui.toast_gold = 1; return; }
            undo_mark(noun, v); pattern_restore(&clip_pat); pat_label(a, cur_pat); toast(a, "PASTED"); return;
        }
        undo_mark(noun, v); pattern_clear(p); pattern_restore(p); pat_label(a, cur_pat); toast(a, "STEPS CLEARED");
        return;
    case N_TRK:
        if (v == V_COPY) {
            m_cpy(trk_clip.st, p->step[t], sizeof trk_clip.st);
            trk_clip.nlk = 0;
            for (int i = 0; i < M2K_LOCKS; i++) if (p->lock[i].trk == t) trk_clip.lk[trk_clip.nlk++] = p->lock[i];
            trk_clip.ok = 1;
            toast(s_cpy(a + 1, " STEPS") - 7, "COPIED");
            return;
        }
        if (v == V_PASTE) {
            if (!trk_clip.ok) { toast("NOTHING COPIED", 0); ui.toast_gold = 1; return; }
            undo_mark(noun, v);
            track_clear(p, t);
            m_cpy(p->step[t], trk_clip.st, sizeof trk_clip.st);
            int lost = 0;
            for (int i = 0; i < trk_clip.nlk; i++) lost |= !lock_set(t, trk_clip.lk[i].step, trk_clip.lk[i].param, trk_clip.lk[i].val);
            lockmap_build();
            toast(s_cpy(a + 1, " STEPS") - 7, lost ? "PASTED, LOCKS FULL" : "PASTED");
            return;
        }
        undo_mark(noun, v); track_clear(p, t); lockmap_build();
        toast(s_cpy(a + 1, " STEPS CLEARED") - 15, "SOUND KEPT");
        return;
    case N_PICK: {
        int n = 0;
        for (int i = 0; i < M2K_PATTERNS; i++) n += picked(i);
        if (v == V_COPY) { m_cpy(&clip_pat, p, sizeof clip_pat); ui.clip_ok = 1; pat_label(a, cur_pat); toast(a, "COPIED"); return; }
        if (v == V_PASTE && !ui.clip_ok) { toast("NOTHING COPIED", 0); ui.toast_gold = 1; return; }
        undo_mark(N_PAT, v);
        for (int i = 0; i < M2K_PATTERNS; i++) {         /* none picked: the open one (pick_target, 0.9.2) */
            if (n ? !picked(i) : i != cur_pat) continue;
            m2k_pattern_t *q = PAT(i);
            if (v == V_PASTE) m_cpy(q, &clip_pat, sizeof *q);
            else pattern_clear(q);
        }
        p = PAT(cur_pat);
        pattern_restore(p);
        if (n) s_cpy(s_int(o, n), n == 1 ? " PATTERN" : " PATTERNS"); else pat_label(o, cur_pat);
        toast(v == V_PASTE ? "PASTED ON" : "CLEARED", o);
        return;
    }
    case N_SND:
        if (v == V_COPY) { snd_clip.machine = p->machine[t]; m_cpy(snd_clip.kit, p->kit[t], P_COUNT); snd_clip.ok = 1; toast(s_cpy(a + 1, " SOUND") - 7, "COPIED"); return; }
        undo_mark(noun, v);
        if (v == V_PASTE) {
            if (!snd_clip.ok) { toast("NOTHING COPIED", 0); ui.toast_gold = 1; return; }
            p->machine[t] = snd_clip.machine; m_cpy(p->kit[t], snd_clip.kit, P_COUNT);
            toast(s_cpy(a + 1, " SOUND") - 7, "PASTED");
        } else { kit_init(p, t, p->machine[t]); toast(s_cpy(a + 1, " SOUND") - 7, "INIT"); }
        m_cpy(trk[t].eff, p->kit[t], P_COUNT);
        track_home(t, mach_home(p->machine[t]));
        return;
    default:                                         /* N_STEP: the steps held */
        if (v == V_COPY) {
            step_clip.n = ui.nheld; step_clip.nlk = 0;
            for (int i = 0; i < ui.nheld; i++) {
                const int s = ui.held[i];
                step_clip.off[i] = (uint8_t)(s - ui.held[0]);
                step_clip.st[i] = p->step[t][s];
                for (int k = 0; k < M2K_LOCKS && step_clip.nlk < 64; k++)
                    if (p->lock[k].trk == t && p->lock[k].step == s) { step_clip.lk[step_clip.nlk] = p->lock[k]; step_clip.lk[step_clip.nlk++].step = (uint8_t)(s - ui.held[0]); }
            }
            step_clip.ok = 1;
            ui.held_edit = 1;
            toast("STEPS", "COPIED");
            return;
        }
        undo_mark(noun, v);
        ui.held_edit = 1;
        if (v == V_PASTE) {
            if (!step_clip.ok) { toast("NOTHING COPIED", 0); ui.toast_gold = 1; return; }
            const int base = ui.held[0], len = tlen_of(t);
            for (int i = 0; i < step_clip.n; i++) { const int s = base + step_clip.off[i]; if (s < len) { lock_clear_step(t, s); p->step[t][s] = step_clip.st[i]; } }
            for (int i = 0; i < step_clip.nlk; i++) { const int s = base + step_clip.lk[i].step; if (s < len) lock_set(t, s, step_clip.lk[i].param, step_clip.lk[i].val); }
            lockmap_build();
            toast("STEPS", "PASTED");
            return;
        }
        for (int i = 0; i < ui.nheld; i++) lock_clear_step(t, ui.held[i]);
        lockmap_build();
        toast("STEPS", "LOCKS CLEARED");
        return;
    }
}

/* SEQ held: the white keys' tools on the timbre's steps over its length, its locks moving with them -- RAGANA's set
 * for a mono synth's line (the owner's, 2026-12-02), by kind: NOTES 1-4, RHYTHM 5-6, LENGTH 7-8; 9 the locks, 10 the
 * panic -- ten at most (the owner) */
static const char *const SEQ_TOOL[8] = {"RND NOTES", "INVERT", "OCT +", "OCT -", "RND RHYTHM", "REVERSE", "LEN X2", "HALF"};
static void seq_tool(int i)
{
    m2k_pattern_t *p = PAT(cur_pat);
    const int t = ui.trk, len = i >= 6 ? seq_len() : tlen_of(t);
    m2k_step_t *st = p->step[t];
    char o[24];
    int pivot = -1;
    for (int s2 = 0; s2 < len && pivot < 0; s2++) if (st[s2].flags & ST_TRIG) pivot = st[s2].note;
    if (pivot < 0) pivot = ui.note[t];
    undo_mark(N_TRK, 10 + i);
    switch (i) {
    case 0:                                          /* RND NOTES: each trig a note within an octave of the line's first */
        for (int s2 = 0; s2 < len; s2++) if (st[s2].flags & ST_TRIG) st[s2].note = (uint8_t)CLAMP(pivot + (int)(rnd32() % 25u) - 12, 12, 120);
        break;
    case 1:                                          /* INVERT: the line mirrored round its first note */
        for (int s2 = 0; s2 < len; s2++) if (st[s2].flags & ST_TRIG) st[s2].note = (uint8_t)CLAMP(2 * pivot - st[s2].note, 12, 120);
        break;
    case 2: case 3:                                  /* OCT +, OCT -: the line an octave up or down */
        for (int s2 = 0; s2 < len; s2++) if (st[s2].flags & ST_TRIG) st[s2].note = (uint8_t)CLAMP(st[s2].note + (i == 2 ? 12 : -12), 12, 120);
        break;
    case 4: {                                        /* RND RHYTHM: new trigs, a third of the steps, on the line's notes in turn */
        uint8_t notes[M2K_STEPS];
        int n = 0;
        for (int s2 = 0; s2 < len; s2++) if (st[s2].flags & ST_TRIG) notes[n++] = st[s2].note;
        if (!n) notes[n++] = (uint8_t)pivot;
        for (int s2 = 0, k = 0; s2 < len; s2++) {
            const int on = rnd32() % 3u == 0;
            st[s2].flags = (uint8_t)(on ? ST_TRIG : 0);
            st[s2].cond = 0; st[s2].rtrg = 0;
            if (on) st[s2].note = notes[k++ % n];
        }
        break;
    }
    case 5:                                          /* REVERSE */
        for (int s2 = 0; s2 < len / 2; s2++) { m2k_step_t x = st[s2]; st[s2] = st[len - 1 - s2]; st[len - 1 - s2] = x; }
        for (int k = 0; k < M2K_LOCKS; k++) if (p->lock[k].trk == t && p->lock[k].step < len) p->lock[k].step = (uint8_t)(len - 1 - p->lock[k].step);
        break;
    case 6:                                          /* LEN X2: the pattern twice as long, the new bars a copy */
        if (len > 32 || len % 16) { toast("LEN X2", "TO 64 STEPS AT MOST"); return; }
        page_length(len * 2 / 16 - 1);
        return;
    default:                                         /* HALF: the pattern half as long (the steps after it kept) */
        if (len < 2) return;
        p->glob[G_LEN] = (uint8_t)(len / 2);
        if (ui.gpage * 16 >= view_len()) ui.gpage = 0;
        s_int(s_cpy(o, "LENGTH "), len / 2);
        toast("SEQ", o);
        return;
    }
    lockmap_build();
    s_cpy(s_tim(o, t), " ");
    s_cpy(o + 2, SEQ_TOOL[i]);
    toast("SEQ", o);
}

static void clear_locks(void)                        /* SEQ + white 9: the timbre's locks, its steps kept */
{
    m2k_pattern_t *p = PAT(cur_pat);
    int n = 0;
    char o[24];
    for (int i = 0; i < M2K_LOCKS; i++) n += p->lock[i].trk == ui.trk;
    s_tim(o, ui.trk);
    if (!n) { s_cpy(o + 1, ": NO P LOCKS"); toast(o, 0); return; }
    undo_mark(N_TRK, 18);
    for (int i = 0; i < M2K_LOCKS; i++) if (p->lock[i].trk == ui.trk) p->lock[i].trk = 0xFF;
    lockmap_build();
    s_cpy(o + 1, ": P LOCKS CLEARED");
    toast(o, 0);
}
/* SEQ + white 16 (0.9.1; panic, 0.3's fade: the owner's, "to perform with"): the sequencer stops and every timbre,
 * its echoes, CHOR and filter with it, fades out over 1.5 s (post_block), then is cut; a note played meanwhile is heard.
 * Pressed again, or with nothing left but the reverb, the reverb's tail fades over 1.5 s too */
static int panic_live(void)
{
    if (sq.playing) return 1;
    for (int t = 0; t < M2K_TRACKS; t++)
        if (!trk[t].pfade && ((trk[t].sounding && !trk[t].park) || (!trk[t].dsleep && !trk[t].dcut) || trk[t].ptail)) return 1;
    return 0;
}
static void panic(void)
{
    const int live = panic_live();
    if (sq.playing) seq_play(0);
    for (int t = 0; t < M2K_TRACKS; t++) {
        sq.nheld[t] = sq.nkeys[t] = 0;
        sq.arp_hold[t] = 0;                /* (an arp held: let go with it) */
        trk[t].gate = 0;
        trk[t].hush = 0;                   /* (the stop's quick fall undone: the fade takes the note out) */
        if (!trk[t].pfade && (trk[t].sounding || !trk[t].dsleep || trk[t].ptail)) trk[t].pfade = PANIC_N;
    }
    for (int k = 0; k < M2K_KEYS; k++) ui.keys[k] = 0;
    ui.toast_gold = 1;
    if (live) { toast("FADING OUT", "AGAIN: THE REVERB TOO"); ui.toast_gold = 1; return; }
    rv_hush = 1;
    toast("ALL FADING OUT", 0);
    ui.toast_gold = 1;
}

/* GLO + white 8, the tap tempo: two taps or more, two seconds apart at most */
static void tap_tempo(void)
{
    if (ui.ntap && ui.now - ui.tap_t[(ui.ntap - 1) & 3] > 2000u) ui.ntap = 0;
    ui.tap_t[ui.ntap & 3] = ui.now;
    ui.ntap++;
    if (ui.ntap < 2) { toast("TAP", "AGAIN, ON THE BEAT"); return; }
    const int n = ui.ntap > 4 ? 3 : ui.ntap - 1;
    const uint32_t span = ui.now - ui.tap_t[(ui.ntap - 1 - n) & 3];
    const int bpm = span ? (int)(60000u * (uint32_t)n / span) : 120;
    PAT(cur_pat)->glob[G_TMPO] = (uint8_t)CLAMP(bpm - 30, 0, 225);
    char o[12];
    s_cpy(s_int(o, bpm), " BPM");
    toast("TAP", o);
}
static void mute_flip(int t)
{
    mute_to(t, !mute_will(t));
    char o[4];
    s_tim(o, t);
    if ((sq.mq_m >> t) & 1) toast(mute_will(t) ? "MUTE AT THE BAR" : "UNMUTE AT THE BAR", o);
    else toast(mute_will(t) ? "MUTED" : "UNMUTED", o);
}

/* ALGORITHM (machine_to): a sound still its machine's INIT takes the new machine's whole INIT; one shaped
 * keeps its sound and only the eight of TONE start from the new machine's. Its keys and new trigs go to its home note */
static void machine_to(int m)
{
    m2k_pattern_t *p = PAT(cur_pat);
    const int t = ui.trk;
    m = (m % M_COUNT + M_COUNT) % M_COUNT;
    if (m == p->machine[t]) return;
    kit_init(&pat_tmp, t, p->machine[t]);
    int fresh = 1;
    for (int i = 0; i < P_COUNT; i++) fresh &= p->kit[t][i] == pat_tmp.kit[t][i];
    kit_init(&pat_tmp, t, m);
    const int n = fresh ? P_COUNT : 8;
    m_cpy(p->kit[t], pat_tmp.kit[t], (uint32_t)n);
    p->machine[t] = (uint8_t)m;
    m_cpy(trk[t].eff, p->kit[t], (uint32_t)n);
    track_home(t, mach_home(m));
    char o[8];
    s_cpy(s_tim(o, t), " MACHINE");
    toast(o, M_NAME[m]);
}

/* EDIT + SAVE (sound_keep): the timbre's sound into the first empty preset, named after the pattern and
 * the timbre, in the category it sounds like */
static void sound_keep(void)
{
    int slot = -1;
    for (int i = 0; i < M2K_SOUNDS && slot < 0; i++) if (!snd[i].name[0]) slot = i;
    if (slot < 0) { toast("PRESETS FULL", "EDIT 3/3: SAVE OVER ONE"); ui.toast_gold = 1; return; }
    if (sq.playing) { toast("STOP TO SAVE", 0); ui.toast_gold = 1; return; }
    sound_save(slot, PAT(cur_pat), ui.trk, 0, -1);
    dirty = 1;
    char o[16];
    s_cpy(o, "SAVED ");
    slot_text(o + 6, slot);
    toast(o, snd[slot].name);
}

/* PRESETS: the timbre's own sound kept while the slots are tried; OCT- gives it back, OCT+ keeps the one shown */
static void preset_back_take(void)
{
    if (ui.pre_back) return;
    ui.pre_back = 1;
    ui.pre_machine = PAT(cur_pat)->machine[ui.trk];
    m_cpy(ui.pre_kit, PAT(cur_pat)->kit[ui.trk], P_COUNT);
}
static void preset_back(int keep)
{
    if (!ui.pre_back) return;
    ui.pre_back = 0;
    if (keep) { toast("PRESET", "KEPT"); return; }
    m2k_pattern_t *p = PAT(cur_pat);
    p->machine[ui.trk] = ui.pre_machine;
    m_cpy(p->kit[ui.trk], ui.pre_kit, P_COUNT);
    m_cpy(trk[ui.trk].eff, ui.pre_kit, P_COUNT);
    toast("YOUR SOUND", "BACK");
}

/* PRESETS: the slot selected, its sound into the timbre at once (an empty one: nothing) */
static void preset_to(int n)
{
    ui.pre = (uint8_t)n;
    ui.page = PG_PRESETS;
    const m2k_sound_t *sd = &snd[n];
    if (!sd->name[0]) return;
    preset_back_take();
    m2k_pattern_t *p = PAT(cur_pat);
    p->machine[ui.trk] = sd->machine < M_COUNT ? sd->machine : M_SPIGA;
    m_cpy(p->kit[ui.trk], sd->kit, P_COUNT);
    m_cpy(trk[ui.trk].eff, sd->kit, P_COUNT);
    track_home(ui.trk, snd_root[n]);
}
/* EDIT 3/3, SAVE: the preset's slot (the one last chosen if empty, else the first empty), its name and category (or the
 * timbre's, guessed) to start from; SAVE there keeps it */
static void name_open(void)
{
    int slot = ui.pre;
    for (int i = 0; i < M2K_SOUNDS && snd[slot].name[0]; i++) if (!snd[i].name[0]) slot = i;
    ui.nslot = (uint8_t)slot;
    ui.ncur = 0;
    m_set(ui.nbuf, ' ', 10);
    ui.nbuf[10] = 0;
    const char *src = snd[ui.nslot].name;
    char gen[SND_NAME];
    if (!src[0]) { sound_name(gen, PAT(cur_pat), ui.trk); src = gen; }
    for (int i = 0; i < 10 && src[i]; i++) { const char c = src[i]; ui.nbuf[i] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }
    for (int i = 0; i < 10; i++) if (!nchar_at(ui.nbuf[i]) && ui.nbuf[i] != ' ') ui.nbuf[i] = ' ';
    int lo, hi;
    track_notes(PAT(cur_pat), ui.trk, &lo, &hi);
    ui.ncat = snd[ui.nslot].name[0] && snd_cat[ui.nslot] ? snd_cat[ui.nslot] :
              (uint8_t)sound_guess(PAT(cur_pat)->machine[ui.trk], PAT(cur_pat)->kit[ui.trk], lo, hi);
    if (!ui.ncat) ui.ncat = CAT_DRON;
    ui.pre_back = 0;                                 /* (the sound shown is the one named) */
}
static void name_save(void)
{
    sound_save(ui.nslot, PAT(cur_pat), ui.trk, ui.ncat, -1);
    char *d = snd[ui.nslot].name;
    int n = 10;
    while (n > 0 && ui.nbuf[n - 1] == ' ') n--;
    m_set(d, 0, SND_NAME);
    m_cpy(d, ui.nbuf, (uint32_t)n);
    if (!n) s_cpy(d, "UNTITLED");
    dirty = 1;
    char o[16];
    s_cpy(o, "SAVED ");
    slot_text(o + 6, ui.nslot);
    toast(o, d);
    ui.pre = ui.nslot;
}

/* ---- the layers: HOME, GLO, SEQ, EDIT while held (or latched by a double tap: its button again, or a page's, lets
 * go); LFO held: the knobs come back when let go (OCT+ meanwhile keeps them) */
static int layer_of(void) { return ui.layer != 0xFF ? ui.layer : ui.latch ? ui.latch - 1 : 0xFF; }
static void keys_off(void)
{
    for (int k = 0; k < M2K_KEYS; k++) if (ui.keys[k] && ui.kact[k] == KA_NOTE) { live_off_t(ui.trk, ui.karg[k]); ui.keys[k] = 0; ui.kact[k] = KA_NONE; }
}
/* a latched layer let go (its button again, or a page's): said */
static void latch_off(void)
{
    if (!ui.latch) return;
    const int l = ui.latch - 1;
    ui.latch = 0;
    toast(l == B_HOME ? "HOME LET GO" : l == B_GLO ? "GLO LET GO" : "SEQ LET GO", 0);
}

static void layer_press(int b)                       /* a layer's button tapped, nothing done with it */
{
    if (b == B_HOME) section(SEC_HOME);
    else if (b == B_GLO) section(SEC_GLO);
    else if (b == B_EDIT) {
        if (step_entry()) {                          /* step entry: a rest, and on */
            if (ui.cursor >= tlen_of(ui.trk)) ui.cursor = 0;
            step_remove(ui.trk, ui.cursor);
            ui.cursor = (uint8_t)((ui.cursor + 1) % tlen_of(ui.trk));
            entry_show("REST");
            return;
        }
        section(SEC_TONE);
    } else {                                         /* SEQ: GRID in or out */
        keys_off();
        ui.kmode = ui.kmode == KM_GRID ? KM_KEYS : KM_GRID;
        ui.nheld = 0; held_sync();
        if (ui.gpage * 16 >= view_len()) ui.gpage = 0;
        if (ui.kmode == KM_GRID) { ui.page = PG_GRID; pg.edit = -1; toast("GRID: OCT-/+ PAGES", "HOLD P1-P4: LENGTH"); }
        else { if (ui.page == PG_GRID) section(SEC_HOME); toast("KEYS", "PLAY THE TIMBRE"); }
    }
}
static void mom_release(void)                         /* LFO let go: the knobs back, unless kept */
{
    if (!ui.mom_on) return;
    ui.mom_on = 0;
    if (ui.mom_keep) return;
    m2k_pattern_t *p = PAT(cur_pat);
    for (int t = 0; t < M2K_TRACKS; t++) { m_cpy(p->kit[t], ui.mom_kit[t], P_COUNT); m_cpy(trk[t].eff, p->kit[t], P_COUNT); }
    m_cpy(p->glob, ui.mom_glob, G_COUNT);
}

/* ---- the keys */
static void key_release(int k)
{
    const int a = ui.kact[k], arg = ui.karg[k];
    ui.kact[k] = KA_NONE;
    switch (a) {
    case KA_NOTE: live_off_t(ui.ktrk_of[k], arg); break;
    case KA_PKEY: if (ui.pkey == arg + 1) ui.pkey = 0; break;
    case KA_FILL: sq.fill = 0; break;                  /* (GLO + 15 let go: the held fill ends; a latch stays) */
    case KA_STEP: {
        int added = 1, was = 0;
        for (int i = 0; i < ui.nheld; i++) if (ui.held[i] == arg) { added = ui.held_added[i]; was = 1; }
        held_remove(arg);
        if (was && !added && !ui.held_edit && ui.now - ui.kt0[k] < TAP_MS) step_remove(ui.trk, arg);
        if (was && added == 2 && !ui.held_edit && ui.now - ui.kt0[k] < TAP_MS) trig_place(ui.trk, arg);   /* (a lock step
                                                                         * tapped: a note on it, its locks kept) */
        break;
    }
    default: break;
    }
}

void m2k_key(int k, int down)
{
    if (k < 0 || k >= M2K_KEYS) return;
    if (down && splash_on()) { ui.boot_t0 = ui.now - SPLASH_MS; ui.skip_keys |= 1u << k; return; }   /* (: a
                                                                            * press ends the splash, and is its alone) */
    if (!down && ((ui.skip_keys >> k) & 1u)) { ui.skip_keys &= ~(1u << k); return; }
    ui.keys[k] = (uint8_t)down;
    ui.card_used = 1;
    if (!down) {
        if (layer_of() != 0xFF) ui.layer_used = 1;
        key_release(k);
        return;
    }
    ui.kact[k] = KA_NONE;
    ui.kt0[k] = ui.now;
    m2k_pattern_t *p = PAT(cur_pat);
    const int w = white_of(k), b = black_of(k), lay = layer_of();
    if (lay == B_GLO && w >= 0) {                      /* GLO + white: 1-4 mute A B C D, 15 fill, 16 tap (0.5, the owner's:
                                                        * together; the solos and UNMUTE ALL burnt; 0.9.1: C's mute on 3, 0.9.3: D's on 4;
                                                        * 0.9.3: FILL and TAP off 4 5, apart on 15 16) */
        ui.layer_used = 1;
        if (w < M2K_TRACKS) mute_flip(w);
        else if (w == GLO_FILL_W) {                             /* FILL while held; tapped twice, latched, twice again, let go */
            if (ui.now - ui.fill_tap < 400u) {
                sq.fill_latch = (uint8_t)!sq.fill_latch;
                sq.fill = 0;
                ui.fill_tap = 0;
                toast("FILL", sq.fill_latch ? "LATCHED" : "LET GO");
                return;
            }
            ui.fill_tap = ui.now ? ui.now : 1;
            sq.fill = 1;
            ui.kact[k] = KA_FILL;
        }
        else if (w == GLO_TAP_W) tap_tempo();
        return;
    }
    if (lay == B_SEQ) {                                /* SEQ: the tools on white 1-8, 9 clear the timbre's steps (0.6), 10 the locks, 16 the
                                                        * panic (0.9.1, the owner's: the last key, apart from the tools, so
                                                        * it is told at a glance; 0.5's on 11); 1-10 destructive: the same key again
                                                        * (within 3 s, nothing else done) takes it back */
        ui.layer_used = 1;
        if (w >= 0 && w < 8) { if (!undo_repeat(N_TRK, 10 + w)) seq_tool(w); }
        else if (w == 8) verb(N_TRK, V_CLEAR);           /* (verb: its repeat undoes it; the sound kept) */
        else if (w == 9) { if (!undo_repeat(N_TRK, 18)) clear_locks(); }
        else if (w == 15) panic();
        return;
    }
    if (lay == B_HOME) {                               /* HOME: the bank's 16 patterns picked and opened, black 1-4 the bank */
        ui.layer_used = 1;
        if (b >= 0 && b < M2K_BANKS) {
            char a[8] = {'B', 'A', 'N', 'K', ' ', (char)('A' + b), 0};
            ui.pbank = (uint8_t)b;
            toast(a, "WHITE KEYS PICK ITS 16");
            return;
        }
        if (w >= 0 && w < 16 && ui.pbank * 16 + w < M2K_PATTERNS) {
            const int n = ui.pbank * 16 + w;
            if (sq.playing && sq.queued == n && n != cur_pat) {   /* again before the bar: now */
                char a[16];
                sq.jump = 1;
                s_cpy(a + 3, " NOW"); pat_label(a, n); a[3] = ' ';
                toast(a, 0);
                return;
            }
            ui.pick[n >> 3] |= (uint8_t)(1u << (n & 7));
            select_pattern(n);
        }
        return;
    }
    if (!grid_on()) {                                  /* KEYS: the timbre in view, mono (the last key held sounds) */
        const int note = CLAMP(53 + k + 12 * ui.oct[ui.trk], 0, 127);
        sq.ktrk = ui.trk;
        live_on_t(ui.trk, note, 100);
        ui.kact[k] = KA_NOTE; ui.karg[k] = (uint8_t)note; ui.ktrk_of[k] = ui.trk;
        ui.note[ui.trk] = (uint8_t)note;
        if (step_entry()) entry_write(note);
        return;
    }
    if (b >= 0 && ui.nheld) return;                    /* steps held: the upper keys nothing (their trig type and
                                                        * conditions burnt, the owner's: they did nothing on the FM-1) */
    if (b >= 0) {
        if (b >= 6 && b < 10) {                        /* P1-P4: a tap the page, held the pattern's length */
            page_key(b - 6);
            ui.pkey = (uint8_t)(b - 5); ui.pkey_k = (uint8_t)k; ui.pkey_t0 = ui.now | 1u; ui.pfired = 0;
            ui.kact[k] = KA_PKEY; ui.karg[k] = (uint8_t)(b - 6);
            return;
        }
        if (b < M2K_TRACKS) track_to(b);               /* A, B: the timbre */
        return;
    }
    const int s = ui.gpage * 16 + w;
    if (w < 0 || w >= 16 || ui.nheld >= 8 || s >= tlen_of(ui.trk)) return;
    if (span_tap(s)) return;
    m2k_step_t *st = &p->step[ui.trk][s];
    int added = 0;
    if (!(st->flags & ST_TRIG)) {
        if (has_locks(ui.trk, s)) added = 2;           /* (a lock step held: looked at; tapped: a note on it) */
        else { trig_place(ui.trk, s); added = 1; }
    }
    if (!ui.nheld) { ui.held_edit = 0; ui.held_t = ui.now; }
    ui.held[ui.nheld] = (uint8_t)s;
    ui.held_added[ui.nheld] = (uint8_t)added;
    ui.nheld++;
    ui.gsel = (uint8_t)s;
    held_sync();
    ui.kact[k] = KA_STEP; ui.karg[k] = (uint8_t)s;
}

/* a section's button: its page last shown, again its next */
static void section(int s)
{
    const int in = PG[ui.page].sec == s;
    int pgn = in ? ui.page + 1 : pg.last[s];
    if (pgn < SEC[s].first || pgn >= SEC[s].first + SEC[s].n) pgn = SEC[s].first;
    if (ui.page == PG_PRESETS || ui.page == PG_NAME) ui.pre_back = 0;   /* (a preset tried and left: it stays) */
    ui.page = (uint8_t)pgn;
    pg.last[s] = (uint8_t)pgn;
    pg.edit = -1;
    if (pgn == PG_NAME) name_open();
}

/* ---- the buttons */
void m2k_button(int b, int down)
{
    if (b < 0 || b >= B_COUNT) return;
    if (down && splash_on()) { ui.boot_t0 = ui.now - SPLASH_MS; ui.skip_btns |= (uint16_t)(1u << b); return; }
    if (!down && ((ui.skip_btns >> b) & 1u)) { ui.skip_btns &= (uint16_t)~(1u << b); return; }
    if (ui.ask && down) {                              /* a question open: OCT+ YES, OCT- NO, anything else NO and its own */
        const int yes = b == B_OCTU && ui.now - ui.ask_t <= ASK_MS;
        ui.ask = 0;
        if (yes) name_save();
        else if (b == B_OCTD) toast("NOT SAVED", 0);
        if (b == B_OCTU || b == B_OCTD) return;
    }
    const int was = ui.btn[b];
    if (!down && ui.card == b + 1) {                   /* its card was read: nothing more */
        const int shown = card_up();
        ui.card = 0;
        if (shown) {
            ui.btn[b] = 0;
            if (b == B_OCTD) ui.octd = 0;
            if (b == B_OCTU) ui.octu = 0;
            return;
        }
    }
    if (down) {                                        /* a card for a button held alone */
        int other = ui.latch || layer_of() != 0xFF;
        for (int i = 0; i < B_COUNT; i++) if (i != b && ui.btn[i]) other = 1;
        for (int k = 0; k < M2K_KEYS; k++) if (ui.keys[k]) other = 1;
        ui.card_used = 1;
        if (!other && card_of(b)) { ui.card = (uint8_t)(b + 1); ui.card_t0 = ui.now; ui.card_used = 0; }
    }
    ui.btn[b] = (uint8_t)!!down;
    const int is_layer = b == B_HOME || b == B_GLO || b == B_SEQ || b == B_EDIT;

    /* a layer's button: down, the layer; up with nothing done in it, its own press (a double tap of HOME, GLO or SEQ
     * latches it; its button again, or a page's, lets go) */
    /* SEQ with a step held (its locks away) or with REC held (the timbre's steps away): that, not SEQ's layer -- its press
     * opened the layer first, so neither ever ran, and its release left GRID (0.5, the combinations checked) */
    if (b == B_SEQ && ((grid_on() && ui.nheld) || ui.btn[B_REC])) {
        if (!down) return;                             /* (its release: nothing more) */
        ui.btn[b] = 1;
        if (grid_on() && ui.nheld) { verb(N_STEP, V_CLEAR); return; }
        ui.rec_used = 1;
        sq.fill = 0;
        verb(N_TRK, V_CLEAR);
        return;
    }
    if (is_layer) {
        if (down) {
            if (ui.latch) {                             /* latched: its own button lets go; another's is a page */
                const int l = ui.latch - 1;
                latch_off();
                if (l == b) return;
            }
            if (ui.layer == 0xFF) {
                ui.layer = (uint8_t)b; ui.layer_used = 0; ui.layer_t = ui.now;
                if (b != B_EDIT) keys_off();
                if (b == B_HOME) { ui.pbank = (uint8_t)(cur_pat / 16); m_set(ui.pick, 0, sizeof ui.pick); }
                return;
            }
        } else if (b == ui.layer) {
            const int used = ui.layer_used, hd = (int)(ui.now - ui.layer_t);
            ui.layer = 0xFF;
            if (used || hd >= LAYER_MS) return;
            if (b != B_EDIT && ui.dtap_b == b + 1 && ui.now - ui.dtap_t < TAP_MS) {   /* the second tap: latched */
                ui.dtap_b = 0;                          /* the first tap undone, the layer kept */
                if (ui.kmode != ui.dt_kmode) { keys_off(); ui.kmode = ui.dt_kmode; ui.nheld = 0; held_sync(); }
                ui.page = ui.dt_page; ui.gpage = ui.dt_gpage;
                pg.last[b == B_HOME ? SEC_HOME : b == B_GLO ? SEC_GLO : SEC_SEQ] = ui.dt_last;
                pg.edit = -1;
                ui.latch = (uint8_t)(b + 1);
                toast(b == B_HOME ? "HOME LATCHED" : b == B_GLO ? "GLO LATCHED" : "SEQ LATCHED",
                      b == B_HOME ? "TAP HOME: LET GO" : b == B_GLO ? "TAP GLO: LET GO" : "TAP SEQ: LET GO");
                return;
            }
            ui.dtap_b = (uint8_t)(b + 1); ui.dtap_t = ui.now;
            ui.dt_page = ui.page; ui.dt_kmode = ui.kmode; ui.dt_gpage = ui.gpage;
            ui.dt_last = pg.last[b == B_HOME ? SEC_HOME : b == B_GLO ? SEC_GLO : SEC_SEQ];
            layer_press(b);
            return;
        }
    }
    if (!down) {
        if (b == B_LFO) {                              /* a tap: the page; held: its knobs come back */
            const uint32_t hd = ui.now - ui.lfo_t0;
            const int used = ui.lfo_used;
            mom_release();
            if (!used && hd < LAYER_MS) { if (ui.link) ui.link = 0; else section(SEC_LFO); }
            return;
        }
        if (b == B_REC) {                              /* a tap arms recording; held, FILL */
            if (!ui.rec_used && ui.now - ui.rec_t0 < TAP_MS) {
                sq.rec ^= 1;
                if (!sq.rec) sq.ready = 0;
                if (sq.rec && !sq.playing) {
                    ui.cursor = (uint8_t)(ui.gpage * 16 < tlen_of(ui.trk) ? ui.gpage * 16 : 0);
                    if (grid_on()) toast("REC", "SEQ: KEYS WRITE STEPS");
                    else toast("STEP ENTRY", "KEYS WRITE, EDIT RESTS");
                } else toast(sq.rec ? "REC" : "REC OFF", 0);
            }
            sq.fill = 0;
            return;
        }
        if (b == B_SAVE) {
            if (ui.save_fired) return;                 /* the hold saved everything */
            if (sq.playing) { toast("STOP TO SAVE", 0); ui.toast_gold = 1; return; }
            if (ui.page == PG_NAME) {                  /* into an empty slot at once; over a sound, asked */
                if (snd[ui.nslot].name[0]) {
                    slot_text(ui.ask_b, ui.nslot);
                    char *e = ui.ask_b + 2;
                    *e++ = ' ';
                    int n = 0;
                    while (n < 12 && snd[ui.nslot].name[n]) { e[n] = snd[ui.nslot].name[n]; n++; }
                    e[n] = 0;
                    ui.ask = 1; ui.ask_t = ui.now;
                } else name_save();
                return;
            }
            char a[8];
            pat_label(a, cur_pat);
            if (pattern_save()) { toast("SAVED", a); dirty = 1; }
            else { toast("PATTERNS FULL", "PATTERN NOT SAVED"); ui.toast_gold = 1; }
            return;
        }
        if (b == B_OCTD) {                             /* OCT- on its release, unless a knob turned meanwhile */
            const int used = ui.octd_used, armed = ui.octd;   /* (unarmed: its press went to a combo, GLO + OCT- undo) */
            ui.octd = 0;
            if (used || !was || !armed) return;
            if (ui.page == PG_PRESETS && ui.pre_back) { preset_back(0); return; }
            if (grid_on() && ui.nheld) held_step_edit(0, -1);
            else if (grid_on()) { ui.gpage = (uint8_t)CLAMP(ui.gpage - 1, 0, (view_len() - 1) / 16); ui.follow = 0; }
            else { ui.oct[ui.trk] = (int8_t)CLAMP(ui.oct[ui.trk] - 1, -3, 3); char o[8]; s_int(s_cpy(o, "OCT "), oct_shown(ui.trk)); toast(o, 0); }
            return;
        }
        if (b == B_OCTU) {                             /* OCT+ in GRID on its release, unless a knob turned (CTRL ALL) */
            const int used = ui.octu_used;
            ui.octu = 0;
            if (used || !was || !grid_on() || ui.nheld) return;
            ui.gpage = (uint8_t)CLAMP(ui.gpage + 1, 0, (view_len() - 1) / 16);
            ui.follow = 0;
        }
        return;
    }

    const int lay = layer_of();
    if (lay != 0xFF) ui.layer_used = 1;
    if (lay == B_GLO) {                                /* GLO + a button: the verbs, undo, redo, reload, the link */
        const int noun = grid_on() ? N_TRK : N_PAT;
        switch (b) {
        case B_REC: verb(noun, V_COPY); return;
        case B_PLAY: verb(noun, V_PASTE); return;
        case B_SEQ: verb(noun, V_CLEAR); return;
        case B_SAVE: {                                 /* RELOAD: the pattern as last saved (its release saves nothing:
                                                        * 0.5, the owner's -- it said SAVED after RELOAD) */
            ui.save_fired = 1; ui.save_t0 = 0;
            undo_mark(N_PAT, 9);
            char a[8];
            pat_label(a, cur_pat);
            if (pattern_reload()) { pattern_restore(PAT(cur_pat)); toast("RELOAD", a); }
            else { toast("RELOAD", "NOTHING SAVED YET"); ui.toast_gold = 1; }
            return;
        }
        case B_OCTD: undo_do(0); return;
        case B_OCTU: undo_do(1); return;
        case B_LFO:
            if (ui.link) { ui.link = 0; toast("LINK", "LET GO"); }
            else { ui.link = 1; ui.link_t = ui.now; }   /* (the mockup's LINK: the knobs it can take framed, no toast) */
            return;
        default: break;
        }
    }
    if ((lay == B_HOME || lay == B_EDIT) && (b == B_SEQ || b == B_REC || b == B_PLAY || b == B_SAVE)) {
        const int noun = lay == B_HOME ? N_PICK : N_SND;
        if (b == B_SAVE) { ui.save_fired = 1; ui.save_t0 = 0; if (noun == N_SND) sound_keep(); return; }   /* (its release
                                                        * saves nothing more) */
        verb(noun, b == B_REC ? V_COPY : b == B_PLAY ? V_PASTE : V_CLEAR);
        return;
    }
    if (lay == B_SEQ && (b == B_REC || b == B_PLAY)) { verb(N_TRK, b == B_REC ? V_COPY : V_PASTE); return; }
    if (grid_on() && ui.nheld && (b == B_REC || b == B_PLAY || b == B_SEQ)) {   /* a step held: copy, paste, its locks away */
        verb(N_STEP, b == B_REC ? V_COPY : b == B_PLAY ? V_PASTE : V_CLEAR);
        return;
    }
    if (b == B_SEQ && ui.btn[B_REC]) {                /* REC held + SEQ: the timbre's steps away (again: back) */
        ui.rec_used = 1;
        sq.fill = 0;
        verb(N_TRK, V_CLEAR);
        ui.layer = 0xFF;
        return;
    }
    if (ui.latch && b != B_PLAY && b != B_REC && b != B_OCTD && b != B_OCTU && b != B_SAVE && b != B_LFO) latch_off();
    switch (b) {
    case B_LFO:
        ui.lfo_t0 = ui.now; ui.lfo_used = 0; ui.mom_on = 1; ui.mom_keep = 0;
        for (int t = 0; t < M2K_TRACKS; t++) m_cpy(ui.mom_kit[t], PAT(cur_pat)->kit[t], P_COUNT);
        m_cpy(ui.mom_glob, PAT(cur_pat)->glob, G_COUNT);
        return;
    case B_REC: ui.rec_t0 = ui.now; ui.rec_used = 0; return;
    case B_SAVE: ui.save_t0 = ui.now | 1u; ui.save_fired = 0; return;
    case B_OCTD: ui.octd = 1; ui.octd_used = 0; return;
    case B_OCTU:
        if (ui.mom_on) { ui.mom_keep = 1; ui.lfo_used = 1; toast("KEEP", "LET GO OF LFO"); return; }
        if (ui.page == PG_PRESETS && ui.pre_back) { preset_back(1); return; }
        if (grid_on() && ui.nheld) { held_step_edit(0, 1); return; }
        if (grid_on()) { ui.octu = 1; ui.octu_used = 0; ui.ctl_mark = 0; return; }
        ui.oct[ui.trk] = (int8_t)CLAMP(ui.oct[ui.trk] + 1, -3, 3);
        { char o[8], *e = s_cpy(o, "OCT "); if (oct_shown(ui.trk) > 0) *e++ = '+'; s_int(e, oct_shown(ui.trk)); toast(o, 0); }
        return;
    case B_PLAY:
        if (!sq.playing && sq.rec && !grid_on() && !sq.ready && !clk_from()) { sq.ready = 1; toast("READY", "FIRST NOTE STARTS IT"); }
        else seq_play(!sq.playing);
        return;
    default: break;
    }
    if (b == B_ARP) {                                  /* twice: the arp's HOLD, the notes outlast the keys */
        if (ui.arp_tap && ui.now - ui.arp_tap < TAP_MS) {
            ui.arp_tap = 0;
            if (ui.arp_pg) { ui.page = (uint8_t)(ui.arp_pg - 1); pg.last[SEC_ARP] = ui.page; }   /* (the page the first left) */
            arp_hold_set(ui.trk, !sq.arp_hold[ui.trk]);   /* (the timbre in view's alone) */
            char ht[16] = {(char)('A' + ui.trk), ':', ' ', 0};
            s_cpy(ht + 3, sq.arp_hold[ui.trk] ? "ARP HOLD" : "HOLD OFF");
            toast(ht, sq.arp_hold[ui.trk] ? "ARP TWICE: LET GO" : 0);
            return;
        }
        ui.arp_tap = ui.now | 1u;
        ui.arp_pg = (uint8_t)(PG[ui.page].sec == SEC_ARP ? ui.page + 1 : 0);
    }
    for (int s = 0; s < SEC_N; s++) if (SEC[s].btn == b) { section(s); return; }
}

static void track_to(int t)
{
    if (t < 0 || t >= M2K_TRACKS || t == ui.trk) return;
    keys_off();
    ui.trk = (uint8_t)t;
    sq.ktrk = (uint8_t)t;
    ui.nheld = 0;
    held_sync();
    ui.pre_back = 0;
}

/* a pattern: at once when stopped, at the end of the bar when playing */
static void select_pattern(int n)
{
    n = (n % M2K_PATTERNS + M2K_PATTERNS) % M2K_PATTERNS;
    char a[8];
    pat_label(a, n);
    if (!pat_can_open(n)) { toast("PATTERNS FULL", "CLEAR ONE FIRST"); ui.toast_gold = 1; return; }
    if (sq.playing) { sq.queued = (uint8_t)n; toast(a, n == cur_pat ? "" : "QUEUED"); return; }
    const int other = n != cur_pat;
    cur_pat = n;
    sq.queued = (uint8_t)n;
    if (ui.gpage * 16 >= view_len()) ui.gpage = 0;
    ui.follow = 1;
    lockmap_build();
    for (int t = 0; t < M2K_TRACKS; t++) m_cpy(trk[t].eff, PAT(n)->kit[t], P_COUNT);
    if (other) { keys_home(); undo.ok = 0; }
    toast(a, 0);
}

void m2k_pattern(int n) { select_pattern(n); }
void m2k_track(int t) { track_to(t); }
void m2k_mute(int t) { if (t >= 0 && t < M2K_TRACKS) mute_flip(t); }
void m2k_tempo(int d)
{
    uint8_t *g = &PAT(cur_pat)->glob[G_TMPO];
    *g = (uint8_t)CLAMP(*g + d, 0, 255 - 30);
    char o[12];
    s_cpy(s_int(o, (int)seq_bpm()), " BPM");
    toast("TEMPO", o);
}

/* ---- the knobs */
/* a knob spun counts more: slowly every click is one, fast up to six, on the wide ranges */
static int knob_speed(int e, int d, int span)
{
    const uint32_t dt = ui.now - ui.kn_t[e];
    ui.kn_t[e] = ui.now;
    if (span < 64 || !dt || dt > 120) return d;
    const uint32_t q = dt / (uint32_t)(d < 0 ? -d : d);
    return q <= 12 ? d * 6 : q <= 24 ? d * 4 : q <= 48 ? d * 2 : d;
}
/* a knob's start (OCT- + the knob): the machine's INIT for the timbre's, a new pattern's for the pattern's */
static void kn_home(const kn_t *k)
{
    m2k_pattern_t *p = PAT(cur_pat);
    if (k->where == W_KIT) {
        kit_init(&pat_tmp, ui.trk, p->machine[ui.trk]);
        p->kit[ui.trk][k->idx] = pat_tmp.kit[ui.trk][k->idx];
        trk[ui.trk].eff[k->idx] = p->kit[ui.trk][k->idx];
    } else if (k->where == W_TVOL) {
        kit_init(&pat_tmp, k->idx, p->machine[k->idx]);
        p->kit[k->idx][P_VOL] = pat_tmp.kit[k->idx][P_VOL];
        trk[k->idx].eff[P_VOL] = p->kit[k->idx][P_VOL];
    } else if (k->where == W_GLOB || k->where == W_GTRK) {
        const int g = k->idx + (k->where == W_GTRK ? ui.trk : 0);
        pat_init(&pat_tmp, "X");
        if (g == G_GKEEP || g == G_GAMT) { uint8_t *q = p->glob; if (q[G_GAMT]) q[G_GAMT] = 50; else q[G_GKEEP] = 50; }
        else p->glob[g] = pat_tmp.glob[g];
    } else return;
    toast(k->lab, "BACK TO ITS START");
}
/* the value a knob turned writes as a lock: from the lock there, else what is heard (recording) or the kit's */
static int lock_value(const kn_t *k, int v0, int d)
{
    const int n = k->fmt == F_DEST ? MOD_N : k->n;
    if (k->fmt == F_OPT || k->fmt == F_DEST) return kn_enc(CLAMP(((v0 * n) >> 7) + (d > 0 ? 1 : -1), 0, n - 1), n);
    if (k->fmt == F_ENVB) return envb_store(CLAMP(envb_knob(v0) + d, 0, 254));
    return CLAMP(v0 + d, 0, 127);
}
/* the knob def a timbre has at knob i of the page in view (TONE's: its own machine's) */
static const kn_t *knob_for(int t, int i)
{
    if (ui.page == PG_TONE1 || ui.page == PG_TONE2) return &K_TONE[PAT(cur_pat)->machine[t] % M_COUNT][ui.page - PG_TONE1][i];
    return &page_knobs(ui.page)[i];
}
/* CTRL ALL (GRID, OCT+ held, a knob turned): the parameter on both timbres by the same clicks, each from its own
 * value; recording, a lock on each one's step. PROB too, never locked */
static void ctrl_all(int i, int d)
{
    m2k_pattern_t *p = PAT(cur_pat);
    const int rec = sq.rec && sq.playing;
    if (!ui.ctl_mark) { undo_mark(N_PAT, 23); ui.ctl_mark = 1; }
    for (int t = 0; t < M2K_TRACKS; t++) {
        const kn_t *k = knob_for(t, i);
        if (k->icon == K_NONE) continue;
        if (k->where == W_GTRK && k->fmt == F_PROB) { p->glob[k->idx + t] = (uint8_t)CLAMP(p->glob[k->idx + t] - d, 0, 15); continue; }
        if (k->where != W_KIT) continue;
        if (rec) { const int s = track_pos(t), li = lock_find(t, s, k->idx); lock_set(t, s, k->idx, lock_value(k, li >= 0 ? p->lock[li].val : trk[t].eff[k->idx], d)); }
        else { p->kit[t][k->idx] = (uint8_t)lock_value(k, p->kit[t][k->idx], d); trk[t].eff[k->idx] = p->kit[t][k->idx]; }
    }
    toast("CTRL ALL", knob_for(ui.trk, i)->name ? knob_for(ui.trk, i)->name : knob_for(ui.trk, i)->lab);
}
/* AGIT's MODE turned: both its bytes, as a knob's one -- the sound's, a held step's locks (OCT- held: away), REC's */
static void amode_knob(int d)
{
    m2k_pattern_t *p = PAT(cur_pat);
    const int t = ui.trk, held = grid_on() && ui.nheld;
    static const uint8_t ID[2] = {P_AGAT, P_ALOOP};
    if (ui.octd) {
        ui.octd_used = 1;
        if (!held) return;
        undo_mark(N_STEP, 20);
        for (int j = 0; j < ui.nheld; j++) for (int b = 0; b < 2; b++) {
            const int li = lock_find(t, ui.held[j], ID[b]);
            if (li >= 0) p->lock[li].trk = 0xFF;
        }
        lockmap_build();
        for (int b = 0; b < 2; b++) trk[t].eff[ID[b]] = p->kit[t][ID[b]];
        ui.held_edit = 1;
        toast("MODE", "LOCK REMOVED");
        return;
    }
    int v[2];
    amode_bytes(CLAMP(amode_of(kit_shown(P_AGAT), kit_shown(P_ALOOP)) + (d > 0 ? 1 : -1), 0, 4), &v[0], &v[1]);
    const int s = held ? -1 : sq.rec && sq.playing && !ui.mom_on ? track_pos(t) : -2;
    int lost = 0;
    for (int b = 0; b < 2; b++) {
        if (held) for (int j = 0; j < ui.nheld; j++) lost |= !lock_set(t, ui.held[j], ID[b], v[b]);
        else if (s >= 0) lost |= !lock_set(t, s, ID[b], v[b]);
        else if (s == -2) p->kit[t][ID[b]] = (uint8_t)v[b];
        trk[t].eff[ID[b]] = (uint8_t)v[b];
    }
    if (held) ui.held_edit = 1;
    if (lost) { toast("LOCKS FULL", "SOME LOCKS LOST"); ui.toast_gold = 1; }
}
static void knob(int i, int d)
{
    const kn_t *k = &page_knobs(ui.page)[i];
    m2k_pattern_t *p = PAT(cur_pat);
    if (k->icon == K_NONE) return;
    pg.edit = (int8_t)i; pg.edit_t = ui.now; pg.cap[ui.page] = (uint8_t)i;
    if (ui.mom_on) ui.lfo_used = 1;
    if (ui.link) {                                     /* LINK: the LFO's DEST is this knob's, with some depth */
        const int di = k->where == W_KIT ? idx_of(MOD_DEST, MOD_N, k->idx) : -1;
        ui.link = 0;
        if (di <= 0) { toast("NOT LINKABLE", k->lab); ui.toast_gold = 1; return; }
        undo_mark(N_PAT, 22);
        uint8_t *kit = p->kit[ui.trk];
        kit[P_LDST] = kn_enc(di, MOD_N);
        if (kit[P_LDPT] == 64) kit[P_LDPT] = 96;
        trk[ui.trk].eff[P_LDST] = kit[P_LDST];
        trk[ui.trk].eff[P_LDPT] = kit[P_LDPT];
        char o[16];
        s_cpy(s_cpy(o, "LFO > "), k->lab);
        toast(o, 0);
        return;
    }
    if (k->fmt == F_AMODE) { amode_knob(d); return; }
    if (ui.octu && grid_on() && !ui.nheld) { ui.octu_used = 1; ctrl_all(i, d); return; }
    if (ui.octd) {                                     /* OCT- held: the lock away (steps held), else the knob's start */
        ui.octd_used = 1;
        if (grid_on() && ui.nheld && k->where == W_KIT) {
            undo_mark(N_STEP, 20);
            for (int j = 0; j < ui.nheld; j++) { const int li = lock_find(ui.trk, ui.held[j], k->idx); if (li >= 0) p->lock[li].trk = 0xFF; }
            lockmap_build();
            trk[ui.trk].eff[k->idx] = p->kit[ui.trk][k->idx];
            ui.held_edit = 1;
            toast(k->lab, "LOCK REMOVED");
        } else {                                       /* the knob's start: "A: TIME DECAY" for the undo */
            undo_mark(N_PAT, 21);
            char *e = undo.knob, nm[24];
            if (k->where == W_KIT) { e = s_tim(e, ui.trk); *e++ = ':'; *e++ = ' '; }
            kn_name(k, nm);
            if (s_len(PG[ui.page].crumb) + 1 + s_len(nm) + (e - undo.knob) < (int)sizeof undo.knob) { e = s_cpy(e, PG[ui.page].crumb); *e++ = ' '; }
            if (s_len(nm) + (e - undo.knob) < (int)sizeof undo.knob) s_cpy(e, nm); else s_cpy(e, k->lab);
            kn_home(k);
        }
        return;
    }
    if (grid_on() && ui.nheld && k->where == W_KIT) {   /* steps held: a lock on each */
        const int li = lock_find(ui.trk, ui.held[0], k->idx);
        const int nv = lock_value(k, li >= 0 ? p->lock[li].val : p->kit[ui.trk][k->idx], d);
        int lost = 0;
        for (int j = 0; j < ui.nheld; j++) lost |= !lock_set(ui.trk, ui.held[j], k->idx, nv);
        trk[ui.trk].eff[k->idx] = (uint8_t)nv;
        ui.held_edit = 1;
        if (lost) { toast("LOCKS FULL", "SOME LOCKS LOST"); ui.toast_gold = 1; }
        return;
    }
    if (sq.rec && sq.playing && k->where == W_KIT && !ui.mom_on) {   /* recording: a lock on the timbre's step now, with a
                                                                  * trig or without: automation, never the sound's own */
        const int s = track_pos(ui.trk), li = lock_find(ui.trk, s, k->idx);
        const int nv = lock_value(k, li >= 0 ? p->lock[li].val : trk[ui.trk].eff[k->idx], d);
        if (s >= 0 && !lock_set(ui.trk, s, k->idx, nv)) { toast("LOCKS FULL", "SOME LOCKS LOST"); ui.toast_gold = 1; }
        trk[ui.trk].eff[k->idx] = (uint8_t)nv;
        return;
    }
    kn_turn(k, d);
}

void m2k_encoder(int e, int d)
{
    if (e < 0 || e >= E_COUNT || !d) return;
    if (e != E_MASTER && splash_on()) { ui.boot_t0 = ui.now - SPLASH_MS; return; }
    if (e != E_MASTER) ui.card_used = 1;
    m2k_pattern_t *p = PAT(cur_pat);
    const int lay = layer_of(), held_steps = grid_on() && ui.nheld;
    switch (e) {
    case E_SELECT:
        if (held_steps) { held_note(d); break; }
        if (lay == B_GLO) { ui.layer_used = 1; m2k_tempo(d); break; }   /* GLO + SELECT: the tempo */
        track_to(CLAMP(ui.trk + (d > 0 ? 1 : -1), 0, M2K_TRACKS - 1));
        break;
    case E_ALGO:
        if (lay == B_SEQ) { ui.layer_used = 1; break; }   /* SEQ held: nothing (the accent's amount burnt, the owner's) */
        if (held_steps) {                              /* steps held: a slide or none (the accent burnt, the owner's) */
            for (int i = 0; i < ui.nheld; i++) {
                m2k_step_t *st = &p->step[ui.trk][ui.held[i]];
                st->flags = (uint8_t)(d > 0 ? (st->flags | ST_SLD) & ~ST_ACC : st->flags & ~(ST_SLD | ST_ACC));
            }
            ui.held_edit = 1;
            toast("STEP", p->step[ui.trk][ui.held[0]].flags & ST_SLD ? "SLIDE" : "PLAIN");
            break;
        }
        machine_to(p->machine[ui.trk] + (d > 0 ? 1 : -1));
        break;
    case E_PRESET:
        if (held_steps) { held_step_edit(d > 0 ? 1 : -1, 0); break; }
        if (step_entry()) {                            /* step entry: the cursor */
            const int tl = tlen_of(ui.trk);
            ui.cursor = (uint8_t)((ui.cursor + tl + (d > 0 ? 1 : -1)) % tl);
            entry_show(d > 0 ? "NEXT" : "BACK");
            break;
        }
        if (ui.page != PG_PRESETS) { ui.page = PG_PRESETS; pg.edit = -1; break; }   /* PRESETS: the page, then the slots */
        preset_to(CLAMP(ui.pre + (d > 0 ? 1 : -1), 0, M2K_SOUNDS - 1));
        break;
    case E_MASTER:
        master_vol = (uint8_t)CLAMP(master_vol + d, 0, 127);
        break;
    default:
        if (e >= E_K1 && e <= E_K4) {
            const kn_t *k = &page_knobs(ui.page)[e - E_K1];
            knob(e - E_K1, knob_speed(e, d, k->fmt == F_OPT || k->fmt == F_DEST || k->fmt == F_AMODE ? 0 : kn_top(k)));
        }
        break;
    }
}

/* ---------------------------------------------------------------------------------------------- the frame */
const uint8_t *m2k_frame(uint32_t ms)
{
    if (ui.boot_t0 == 0xFFFFFFFFu) ui.boot_t0 = ms;
    ui.now = ms;
    for (int t = 0; t < M2K_TRACKS; t++) if (mon.trig[t] != ui.seen_trig[t]) { ui.seen_trig[t] = mon.trig[t]; ui.flash_t[t] = ms; }
    if (sq.full) { sq.full = 0; toast("PATTERNS FULL", 0); ui.toast_gold = 1; }
    if (cpu.full || cpu.shed) {                        /* the sound ran short, or the guard took a step: said when GLO >
                                                        * PLAY's CPU is ON, at most every 5 s, a rest at once */
        const int rest = cpu.shed && cpu.what == GR_REST;
        if (!cpu.full_t || ms - cpu.full_t >= 5000u || (rest && cpu.said != GR_REST)) {
            char o[24], *e = o;
            if (cpu.shed && cpu.faded >= 0) { e = s_tim(e, cpu.faded); s_cpy(e, rest ? " RESTS" : cpu.what == GR_VOICE ? " VOICE CUT" : " TAIL CUT"); }
            else s_cpy(e, "SOUND DROPPED");
            cpu.full_t = ms | 1u;
            cpu.said = cpu.shed ? cpu.what : 0;
            if (store_.set[S_CPUM] >= 64) { toast("CPU FULL", o); ui.toast_gold = 1; }
        }
        cpu.full = cpu.shed = 0;
    }
    if (ui.toast_t && ui.now - ui.toast_t >= 1500u) ui.toast_gold = 0;
    if (pg.edit >= 0 && ui.now - pg.edit_t >= 3000u) pg.edit = -1;
    /* the holds: REC held, FILL; a page key, the length; SAVE, everything; EDIT, PRESETS
     * with the timbre's own sound kept; the link, 10 s */
    if (ui.btn[B_REC] && !ui.rec_used && sq.playing && ms - ui.rec_t0 >= TAP_MS) { sq.fill = 1; ui.rec_used = 1; }
    if (ui.pkey && !ui.pfired && ms - (ui.pkey_t0 & ~1u) >= 600u && grid_on() && ui.keys[ui.pkey_k]) { ui.pfired = 1; page_length(ui.pkey - 1); }
    if (ui.save_t0 && ui.btn[B_SAVE] && !ui.save_fired && ms - (ui.save_t0 & ~1u) >= 700u) {
        ui.save_fired = 1;
        ui.save_t0 = 0;
        if (sq.playing) { toast("STOP TO SAVE", 0); ui.toast_gold = 1; }
        else if (project_save(0)) { toast("ALL DATA SAVED", 0); dirty = 1; }
        else { toast("PATTERNS FULL", "NOT SAVED"); ui.toast_gold = 1; }
    }
    if (ui.link && ms - ui.link_t > 10000u) ui.link = 0;
    if (ui.follow && sq.playing && grid_on()) ui.gpage = (uint8_t)view_page(ui.trk);
    cls();
    if (splash_on()) {
        splash_draw(ui.now - ui.boot_t0);
        return fb;
    }
    page_draw();
    return fb;
}

const uint8_t *m2k_tint(void) { return fb_t; }

/* the sections (SEC_*) the locks of the held steps are on, a bit each: a timbre's pages' knobs (a parameter on none,
 * GATE: none) */
#define LED_DIM 50                     /* a dim key (48..55: the FM-1 lights it a tenth of the time) */
#define LED_DIM2 58                    /* (56..63: a fifth) */
static unsigned held_lock_secs(void)
{
    uint8_t sec[P_COUNT];
    m_set(sec, 0xFF, sizeof sec);
    for (int g = 0; g < PG_N; g++) {
        const kn_t *k = page_knobs(g);
        if (!PG[g].timbre || !k) continue;
        for (int i = 0; i < 4; i++) if (k[i].where == W_KIT && k[i].idx < P_COUNT && sec[k[i].idx] == 0xFF) sec[k[i].idx] = PG[g].sec;
    }
    const m2k_pattern_t *p = PAT(cur_pat);
    unsigned m = 0;
    for (int i = 0; i < M2K_LOCKS; i++) {
        const m2k_lock_t *l = &p->lock[i];
        if (l->trk != ui.trk || l->param >= P_COUNT || sec[l->param] == 0xFF) continue;
        for (int h = 0; h < ui.nheld; h++) if (l->step == ui.held[h]) { m |= 1u << sec[l->param]; break; }
    }
    return m;
}

const uint8_t *m2k_leds(void)
{
    const int blink = (ui.now >> 8) & 1, fast = (ui.now >> 7) & 1;
    m_set(ui.leds, 0, sizeof ui.leds);
    for (int k = 0; k < M2K_KEYS; k++) if (ui.keys[k]) ui.leds[k] = 255;
    if (sq.playing) ui.leds[M2K_KEYS + B_PLAY] = 255;
    else if (sq.ready) ui.leds[M2K_KEYS + B_PLAY] = blink ? 255 : 0;
    if (SEC[PG[ui.page].sec].btn < B_COUNT) ui.leds[M2K_KEYS + SEC[PG[ui.page].sec].btn] = 255;
    if (sq.rec) ui.leds[M2K_KEYS + B_REC] = 255;
    if (ui.link) ui.leds[M2K_KEYS + B_LFO] = blink ? 255 : 0;
    if (!grid_on()) {                                  /* KEYS: the octave, as its toast says it (0.9.1, the owner's): OCT+
                                                        * or OCT- dim at +-1, blinking dim at +-2 and past, unlit at 0 */
        const int o = oct_shown(ui.trk), a = o < 0 ? -o : o;
        if (a) ui.leds[M2K_KEYS + (o > 0 ? B_OCTU : B_OCTD)] = a == 1 || blink ? LED_DIM2 : 0;
    } else if (!ui.nheld && ui.gpage) {                /* GRID: its page the octave's way (0.9.1, the owner's): page 1
                                                        * unlit, 2 OCT+ dim, 3 and 4 blinking dim */
        ui.leds[M2K_KEYS + B_OCTU] = ui.gpage == 1 || blink ? LED_DIM2 : 0;
    }
    if (grid_on() && ui.nheld) {                       /* steps held: the sections their locks are on blink */
        const unsigned sm = held_lock_secs();
        for (int s = 0; s < SEC_N; s++) if ((sm >> s & 1) && SEC[s].btn < B_COUNT) ui.leds[M2K_KEYS + SEC[s].btn] = blink ? 255 : 0;
    }
    if (ui.latch) ui.leds[M2K_KEYS + ui.latch - 1] = blink ? 255 : 0;
    if (grid_on() && ui.page != PG_GRID) ui.leds[M2K_KEYS + B_SEQ] = (ui.now & 1023) < 640 ? 255 : 0;   /* GRID on: SEQ
                                                         * blinks slowly off its page (0.3, the owner's) */
    if (grid_on() && layer_of() == 0xFF) {             /* GRID: the page's trigs (locks alone dim), the playhead, the keys */
        const m2k_pattern_t *p = PAT(cur_pat);
        const int now = sq.playing ? track_pos(ui.trk) : -1, len = tlen_of(ui.trk);
        /* a step held with a LENGTH of its own (its GATE lock): the steps its note goes over blink at a fifth (0.3, the
         * owner's), while it is held */
        int s0 = -1, s1 = -1;
        if (ui.nheld) {
            const int li = lock_find(ui.trk, ui.held[0], P_GATE);
            if (li >= 0) { s0 = ui.held[0] + 1; s1 = ui.held[0] + (p->lock[li].val + 15) / 16 - 1; }
        }
        const int bv = store_.set[S_BEAT] >= 64 ? 44 : 0;   /* (GLO SET's LEDS ON: 40..47, lit 7 % on the FM-1) */
        for (int k = 0; k < M2K_KEYS; k++) {
            const int w = white_of(k), b = black_of(k), st = ui.gpage * 16 + w;
            if (w >= 0 && w < 16) {                    /* a lock step dim, a trig half, the playhead full, a
                                                        * step held blinking; past the length dark. An empty beat (1 5 9
                                                        * 13, to find a step by eye) at 7 %, steady, with GLO SET's LEDS on
                                                        * (0.9.6, the owner's: 0.9.4's breathing burnt) */
                int v = 0;
                if (st < len) {
                    const int beat = !(w & 3), lk = has_locks(ui.trk, st), tg = p->step[ui.trk][st].flags & ST_TRIG;
                    if (lk) v = LED_DIM;
                    if (tg) v = 110;
                    if (beat && !lk && !tg) v = bv;
                    if (st == now) v = 255;
                    if (st >= s0 && st <= s1 && st != now) v = blink ? LED_DIM2 : 0;
                    for (int i = 0; i < ui.nheld; i++) if (ui.held[i] == st) v = fast ? 255 : 0;
                }
                ui.leds[k] = (uint8_t)v;
            }
            if (b >= 0 && b < M2K_TRACKS) ui.leds[k] = b == ui.trk ? 255 : ui.now - ui.flash_t[b] < 80 ? 160 : 24;   /* (a trig: a flash) */
            if (b >= 6 && b < 10) ui.leds[k] = b - 6 == ui.gpage ? 255 : now >= 0 && now / 16 == b - 6 ? 90 : LED_DIM2;   /* (the page playing) */
        }
    }
    if (layer_of() == B_HOME) {                        /* HOME: patterns with notes dim, the open one blinking, picked lit */
        for (int k = 0; k < M2K_KEYS; k++) {
            const int w = white_of(k), b = black_of(k);
            if (w >= 0 && w < 16) {
                const int n = ui.pbank * 16 + w;
                ui.leds[k] = n == cur_pat ? ((ui.now & 1023) < 900 ? 255 : 0) : sq.playing && sq.queued == n ? (blink ? 255 : 0)
                           : picked(n) ? 200 : pat_has_trigs(n) ? LED_DIM2 : 0;   /* */
            }
            if (b >= 0 && b < M2K_BANKS) ui.leds[k] = b == ui.pbank ? 255 : b == cur_pat / 16 ? 90 : LED_DIM2;
        }
    }
    if (layer_of() == B_GLO)                          /* GLO: its keys dim (1-4, 15 16), a timbre muted (or to be) full */
        for (int k = 0; k < M2K_KEYS; k++) {
            const int w = white_of(k), used = (w >= 0 && w < M2K_TRACKS) || w == GLO_FILL_W || w == GLO_TAP_W;
            ui.leds[k] = w >= 0 && w < M2K_TRACKS && mute_will(w) ? 255 : w == GLO_FILL_W && sq.fill_latch ? (blink ? 255 : 0)
                       : w == GLO_FILL_W && sq.fill ? 255 : used ? LED_DIM2 : 0;   /* (FILL latched: 15 blinking) */
        }
    if (layer_of() == B_SEQ) for (int k = 0; k < M2K_KEYS; k++) {   /* SEQ: its tools lit, PANIC (16) blinking dim */
        const int w = white_of(k);
        ui.leds[k] = w >= 0 && w < 10 ? 255 : w == 15 && blink ? LED_DIM2 : 0;
    }
    return ui.leds;
}
