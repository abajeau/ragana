/* SPDX-License-Identifier: GPL-3.0-only */
/* RAGANA (on MONO2K's core): four timbres (0.9.3; three in 0.9.1, two before), a 64-step sequencer with parameter locks, and a lofi bus, for the M-VAVE FM-1.
 * This core has no platform code: the FM-1 build calls it from the audio ISR and the main loop, the browser
 * build from an AudioWorklet, the host build from tests. Integer only (the AC791N has no FPU and no libgcc). */
#ifndef M2K_INCLUDED
#define M2K_INCLUDED

#include <stdint.h>

#define M2K_SR        44100
#define M2K_SUB       16          /* control-rate block: envelopes, LFOs, params, triggers */
/* the tracks: RAGANA's four timbres, A, B, C and D (0.9.1, the owner's: C added -- the CPU guard cuts at worst; 0.9.3: D,
 * the hot code in RAM beside it) */
#define M2K_TRACKS    4           /* (0.9.3, the owner's: a fourth timbre, D) */
#define M2K_TMASK     ((1u << M2K_TRACKS) - 1u)   /* a bit per track (the mutes, the solos) */
#define M2K_STEPS     64
#ifndef M2K_PATTERNS
#define M2K_PATTERNS  64          /* per project: 4 banks of 16 (the FM-1's first build: 16, bank A, for its RAM) */
#endif
#define M2K_BANKS     (M2K_PATTERNS / 16)
#define M2K_SOUNDS    96          /* the presets: 01..96, a timbre's sound each, empty at the factory (the owner's) */
#ifndef M2K_PROJECTS
#define M2K_PROJECTS  4           /* (the FM-1's first build: 1) */
#endif
#define M2K_LOCKS     384         /* parameter locks per pattern (track, step, param, value) */
#define M2K_W         240
#define M2K_H         240
#define M2K_FB_BYTES  (M2K_W * M2K_H / 8)

/* big buffers go to the FM-1's pool RAM (Felucca's linker script); elsewhere they are plain statics (a host test of
 * the FM-1's build sets it empty) */
#ifndef POOL
#ifdef M2K_FW
#define POOL __attribute__((section(".pool")))
#else
#define POOL
#endif
#endif

/* the FM-1's controls, in the order of the platform's input layer */
enum { B_FX, B_SEL, B_ENV, B_LFO, B_EDIT, B_GLO, B_HOME, B_SAVE, B_ARP, B_SEQ, B_PLAY, B_REC, B_OCTD, B_OCTU, B_COUNT };
enum { E_SELECT, E_ALGO, E_PRESET, E_K1, E_K2, E_K3, E_K4, E_MASTER, E_COUNT };
#define M2K_KEYS 27               /* F3..G5: 16 lower ("white") and 11 upper ("black") keys */

/* a timbre's parameters, 0..127 each (bipolar ones centre on 64), as the pages lay them out */
enum {
    P_SYN = 0,                    /* 0..7: the machine's own, TONE 1/2 and 2/2 (SPIGA: TUNE TONS TINT ACTV, AINT SUB TMOD) */
    P_ATK = 8, P_HOLD, P_DEC, P_VOL,             /* AHD: DEC 127 none, the note stays */
    P_TIME = 12, P_TDCY, P_TFLT, P_ABSB,         /* TIME 1/3: time, decay (past unity, saturating), filter, absorb */
    P_DSND = 16, P_FINE, P_DMODE, P_TBAS,        /* the send to TIME (ENV 2/2); TIME 2/3: fine time, MONO / PING, the
                                                  * loop's base (HP) */
    P_SELF = 20, P_SQZ,                          /* TIME 3/3: the time moved by the echoes, the loop's squeeze */
    P_ASPD = 22, P_ANGL, P_AGAT, P_AFLT,         /* AGIT 1/2: speed, angle, MODE (with LOOP), 2/2 to the filter */
    P_ATIM = 26, P_ADCY, P_AACT, P_APIT,         /* AGIT 2/2: to the time, (DCY burnt), OSC, the pitch */
    P_AAUD = 30, P_AKTR,                         /* AGIT 1/2 (0.9.3): heard as a voice; KTRK burnt (its byte kept) */
    P_LSPD = 32, P_LWAV, P_LDST, P_LDPT,         /* LFO: a division, a wave, a destination (MOD_DEST), a depth */
    P_SRAT = 36, P_SSLW, P_SDST, P_SDPT,         /* S+H: a division, the slew, a destination, a depth */
    P_LEVL = 40, P_PORT, P_PTCH, P_GATE, P_RSND, /* the level (off the pages), the glide (ENV 2/2), the pitch, a step's
                                                  * gate, the send to the reverb (ENV 2/2) */
    P_FCUT = 45, P_FRES, P_FENV, P_FKTR,         /* ENV 3/3 FILT: the timbre's low-pass, its cutoff, resonance, the AHD's
                                                  * reach on it (both ways, 0.9.3: 0..127 up as ever, 128..254 down
                                                  * 1..127 -- every sound saved before keeps its own), its key tracking */
    P_ALOOP = 49,                                /* AGIT 3/3: LOOP (from 64 on, it cycles; off, a rise and a fall each
                                                  * NOTE or STEP: an envelope, Strega's function generator's way) */
    P_FDRV = 50,                                 /* FILT 1/2: the filter's drive (0.3: the filter after TIME) */
    P_FATK = 51, P_FDEC,                         /* FILT 2/2: the filter's own AD envelope (ENV its reach on CUT) */
    P_LPG = 53,                                  /* ENV 4/4 SEND: LPG FOLLOW, the low-pass gate after TIME (0 off; up, the AHD closes it
                                                  * sooner, the echoes with it) */
    P_CDEL = 54, P_CDEP, P_CSPD, P_CMIX,         /* CHOR 1/2: MONO2K's FX-CHORUS machine as the timbre's own effect,
                                                  * after TIME, before the filter: delay, depth, speed, mix (0: none) */
    P_CFB = 58, P_CWID, P_CLP,                   /* CHOR 2/2: its feedback (64 none), width, the wet's low-pass */
    P_COUNT = 61
};

/* global (pattern) parameters */
enum {
    G_TMPO, G_SWNG, G_LEN, G_ACNT,          /* tempo is 30 + v BPM (seq_bpm); accent amount */
    G_GPOS, G_ADPC, G_GMIX, G_GAMT,          /* GLUE's place (from 64 PRE, before the reverb), the crunch, GLUE's mix, its
                                              * amount (0 off) */
    G_VERB, G_DAMP, G_GKEEP, G_DRIV,         /* the reverb; GLUE's amount kept while it is off; the drive */
    G_SPD1,                                  /* + t: track t's speed, 1/8x .. 2x */
    G_TLEN1 = G_SPD1 + M2K_TRACKS,           /* + t: track t's own length, 1..64 steps; 0 the pattern's */
    G_TPRB1 = G_TLEN1 + M2K_TRACKS,          /* + t: track t's chance, PROB's step 0..15 (100 % .. 0 %): 0 every trig */
    G_VTON = G_TPRB1 + M2K_TRACKS,           /* (0.9.3: BAL, the pans and XMOD's MIX burnt -- the pans fixed, TRK_PAN)
                                              * VELNS (0.3): its modulator's tone, its source (A B C D A+B ALL) and its
                                              * saturation (0.9.1: VELNS always before the filter, POS burnt); its
                                              * depth each timbre's own (G_VDP1, 0.9.2) */
    G_VSRC, G_VSAT,
    G_RSIZ, G_RPRE, G_RDIF, G_RMOD, G_RWID,  /* the reverb's room (0.3): its size, pre-delay, diffusion, swing, width */
    G_XMA1,                                  /* + t: XMOD's A B C D (0.9.3, the owner's: a send and a return in one): how
                                              * far timbre t moves the others and is moved by them; all 0, none */
    G_LVL1 = G_XMA1 + M2K_TRACKS,            /* + t: timbre t's fader, burnt (0.9.3: MIX turns ENV's VOL; held 127,
                                              * an old one folded into VOL as read) */
    G_AMD1 = G_LVL1 + M2K_TRACKS,            /* + t: timbre t's arp (0.9.2, the owner's: back on ARP's page):
                                              * its MODE (OFF UP DOWN U/D RND ORDR, (v * 6) >> 7), */
    G_ASP1 = G_AMD1 + M2K_TRACKS,            /* + t: its SPD (1/32 1/16 1/8 1/4 of a beat's quarter, (v * 4) >> 7), */
    G_ARN1 = G_ASP1 + M2K_TRACKS,            /* + t: its RNG (1..4 octaves, (v * 4) >> 7), */
    G_AGT1 = G_ARN1 + M2K_TRACKS,            /* + t: its GATE (a note's share of the arp's step, (v + 1) / 128) */
    G_VDP1 = G_AGT1 + M2K_TRACKS,            /* + t: timbre t's VELNS DPTH (0.9.2, the owner's: the depth per timbre, the
                                              * rest of VELNS the pattern's; SAT comes in with it, none at DPTH 0) */
    G_COUNT = G_VDP1 + M2K_TRACKS
};
_Static_assert(G_COUNT <= 64, "a global's knob code is 0x80 | g, under the settings' 0xC0");
/* the timbres' pans, fixed (0.9.1: their knobs burnt; 0.9.3 out of the pattern): A a little left, B right, C the
 * middle, D left */
#define TRK_PAN_INIT {52, 76, 64, 40}
#define VSRC_N (M2K_TRACKS + 2)                /* VELNS SRC's choices: a timbre, A+B, ALL */
#define SPD_1X 82                            /* a speed's value at 1x (the fifth of seven) */

/* RAGANA's machines (until they are written, each plays the placeholder: m2k_dsp.c). New ones go last */
enum { M_SPIGA, M_MODAL, M_SWARM, M_WSHP, M_COUNT };

typedef struct {
    uint8_t note;                 /* MIDI note */
    uint8_t flags;                /* bit0 trig, bit1 accent, bit2 slide */
    uint8_t cond;                 /* trig condition: C_* */
    uint8_t rtrg;                 /* ratchet: hits in the step, 0 or 1 = one */
} m2k_step_t;

/* trig conditions, after the modern Elektron sequencers: chances, every A of B loops, first, previous, fill */
enum {
    C_ALWAYS, C_P75, C_P50, C_P33, C_P25, C_P12,
    C_1_2, C_2_2, C_1_3, C_2_3, C_3_3, C_1_4, C_2_4, C_3_4, C_4_4,
    C_1ST, C_N1ST, C_PRE, C_NPRE, C_FILL, C_NFILL,
    C_P90, C_P60, C_P40, C_P10,              /* format 18's: after the rest, so a saved condition keeps its number */
    C_COUNT
};
#define ST_TRIG 1u
#define ST_ACC  2u
#define ST_SLD  4u
/* the trig tracks (the Monomachine's AMP, FILTER and LFO, manual p.58): a trig restarts the ones it does not mask; all
 * three masked is a trigless trig, its note and its locks alone. Clear in every older pattern, so they play ALL */
#define ST_NOAMP 8u
#define ST_NOFLT 16u
#define ST_NOLFO 32u
#define ST_TTYPE (ST_NOAMP | ST_NOFLT | ST_NOLFO)

typedef struct { uint8_t trk, step, param, val; } m2k_lock_t;   /* trk 0xFF: free */

typedef struct {
    char name[8];
    uint8_t machine[M2K_TRACKS];
    uint8_t kit[M2K_TRACKS][P_COUNT];
    uint8_t glob[G_COUNT];
    uint8_t mute;                 /* bit per track */
    uint8_t pad[3];
    m2k_step_t step[M2K_TRACKS][M2K_STEPS];
    m2k_lock_t lock[M2K_LOCKS];
} m2k_pattern_t;
/* the masks of tracks (the mutes, the solos, the second core's share) are bytes; a lock's track is a byte, 0xFF free */
_Static_assert(M2K_TRACKS <= 8, "a byte a mask of the tracks");

/* settings: the instrument's, not a pattern's; saved with the store. 0..127 */
/* S_SCREEN: below 64 light (ink on paper), from 64 dark (the negative). GLO > MIDI: S_MCH track 1's channel (the
 * others on the ones after it; (v * 16) >> 7), S_SYNI where the clock in comes from (OFF USB TRS BOTH, m2k_seq.c's
 * syin_choice: an old OFF stays OFF, an old ON is BOTH), S_SYNO the clock out, S_NOTO the notes out (from 64 on).
 * GLO > IN: S_NTIN where notes and CCs come from (BOTH USB TRS OFF, (v * 4) >> 7: an old store's 0 is BOTH), S_THRU
 * the TRS jack's MIDI out over USB (from 64 on). GLO > PLAY: S_MUTQ when a mute made while playing comes: at the next
 * bar below 64 (the default, an old store's 0), at once from 64. S_MOTN unused (RAGANA burnt the motion; the slot kept for the store's layout). S_REST (GLO > PLAY, the
 * FM-1's CPU guard): which track rests when one must, (v * 8) >> 7: AUTO (the default, an old store's 0), T1..T6
 * that one first, NONE never */
enum { S_SCREEN, S_MCH, S_SYNI, S_SYNO, S_NOTO, S_NTIN, S_THRU, S_MUTQ, S_MOTN, S_REST,
       S_CPUM,                                /* the fork: CPU FULL said on the screen (GLO > PLAY's CPU; 0, off, by default) */
       S_LEDS, S_CCIN,                        /* LEDS burnt (0.9.6: the keys always lit; its byte kept) and GLO > IN CC
                                               * (BOTH USB TRS OFF) */
       S_MATT,                                /* GLO MIX's MSTR (0.9.1): the master's trim before the MASTER knob, stored
                                               * 96 off its knob's value (an old store's 0 is the knob's 96: 0 dB) */
       S_BEAT,                                /* GLO SET's LEDS (0.9.6, in the burnt on/off's place): GRID's empty beats
                                               * 1 5 9 13 lit 7 %, steady, from 64: OFF (an old store's 0), ON (0.9.7: 3 % burnt, it flickered) */
       S_COUNT = 16 };
/* where a message came in (m2k_midi_from): the FM-1's USB or its TRS jack */
enum { M2K_USB, M2K_TRS };

/* the API */
void m2k_init(uint32_t seed);
void m2k_render(int16_t *lr, int frames);           /* interleaved stereo, frames a multiple of M2K_SUB */
void m2k_key(int k, int down);
void m2k_button(int b, int down);
void m2k_encoder(int e, int delta);
void m2k_midi(int status, int d1, int d2);          /* as from USB (the browser's, the host's) */
void m2k_midi_from(int src, int status, int d1, int d2);   /* src M2K_USB or M2K_TRS: GLO > MIDI and IN pick by it */
const uint8_t *m2k_frame(uint32_t ms);              /* draws the screen: 240 x 240, 1 bit, MSB first, 1 = ink */
const uint8_t *m2k_tint(void);                      /* the frame's second plane, laid out as it: a pixel's (ink, tint) is
                                                     * (0, 0) black, (1, 0) bone, (1, 1) gold, (0, 1) dim */
const uint8_t *m2k_leds(void);                      /* 27 key LEDs then 14 button LEDs, 0..255 */
/* the store: everything the instrument keeps (settings, working patterns, projects) as one blob */
uint8_t *m2k_store_buf(int *max);                   /* the buffer the blob is packed into, or written to before unpack */
int m2k_store_pack(void);                           /* packs it; returns its length */
int m2k_store_unpack(int len);                      /* reads a blob written into the buffer; 0: refused whole, state kept */
int m2k_store_pack_as(int patterns, int projects);  /* packs it for an instrument keeping fewer (the FM-1: 16, 1) */
int m2k_proj_export(int slot);                      /* a project as a file, into the buffer; returns its length */
int m2k_proj_import(int slot, int len);             /* a project file from the buffer into a slot */
/* the FM-1 keeps the store in its flash, not in a buffer: the platform's stream, written and read front to back from
 * offset 0 (m2k_store_pack and m2k_store_unpack use it in place of the buffer when M2K_FW is set) */
int m2k_fw_store_put(uint32_t off, const uint8_t *p, uint32_t n);   /* 0: written */
int m2k_fw_store_get(uint32_t off, uint8_t *p, uint32_t n);         /* 0: read */
void m2k_project(int slot, int save);               /* load (0) or save (1) a project */
const char *m2k_project_name(int slot);
int m2k_project_current(void);
int m2k_dirty(void);                                /* 1 when SAVE asked for the store to be written */
/* MIDI out (GLO > MIDI: the clock, start and stop; each track's notes): the next message due once the sound has
 * been played up to sample PLAYED (m2k_samples counts the samples rendered since init): its length, 0 for none */
int m2k_midi_out(uint8_t msg[3], uint32_t played);
uint32_t m2k_samples(void);
int m2k_playing(void);
/* a second core (the FM-1's): the platform sets these and the render runs some tracks there, block by block.
 * m2k_par_begin(job) starts job on it (0: it could not, the core does it in place), m2k_par_end waits for it */
extern int (*m2k_par_begin)(void (*job)(void));
extern void (*m2k_par_end)(void);                              /* 1 while the sequencer plays (the FM-1 writes its flash when it stops) */
/* the platform's meter (the FM-1's, every half second): the first core's share of real time rendering the sound (its
 * waits for the second included), the second core's (-1: none), and the times the sound ran short since power-on (the
 * audio interrupt found the ring empty). GLO > PLAY shows them (a dash where none came: the browser, the host); a short
 * one more says CPU FULL, at most every few seconds */
void m2k_cpu(int core1_pct, int core2_pct, int shorts);
/* the platform's CPU guard (the FM-1's), called before each render with the render's load (its time followed over ~8
 * renders, % of its real time), the blocks rendered ahead of the audio interrupt (AHEAD of RING) and the times the
 * interrupt found them gone since power-on (SHORTS). When the sound is about to run short and the render is the
 * cause, it lightens the sound one step at a time, the least heard first: a ringing tail faded out, a voice of a
 * POLY chord faded, then a track rested (S_REST's; its trigs silent until there is room), and CPU FULL says what it
 * did; while the screen could be the cause it asks the screen to give way first (m2k_guard_gap: the least ms between
 * frames meanwhile, 0 none).
 * Returns the track it faded, or -1. Elsewhere never called: the sound as ever */
int m2k_guard(int load_pct, int ahead, int ring, int shorts);
int m2k_guard_gap(void);
/* the platform's clock (the FM-1's ticks; unset elsewhere): the render times each track, the bus and its own part where
 * they run, and shares the tracks between the cores by what they took (the host's and the browser's split stays the
 * estimates': the same every time); its ticks a millisecond, for the tracks' loads on GLO > PLAY */
extern uint32_t (*m2k_clock)(void);
extern uint32_t m2k_clock_per_ms;
void m2k_setting(int i, int v);                     /* e.g. the web page's theme sets S_SCREEN */
void m2k_pattern(int n);                            /* select a pattern, as PRESETS does */
void m2k_track(int t);                              /* select a track, as SELECT does (the web's track cells) */
void m2k_mute(int t);                               /* mute or unmute a track of the pattern */
void m2k_tempo(int d);                              /* the tempo up or down by d BPM */
void m2k_battery(int raw);                          /* the FM-1 pushes its battery ADC (ch3, 0..1023, smoothed); GLO's header shows it */

#endif
