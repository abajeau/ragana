/* SPDX-License-Identifier: GPL-3.0-only */
/* RAGANA's projects (MONO2K's, the modern Elektron way): every pattern carries its own sounds. A project is 4 banks (A-D)
 * of 16 patterns. The working patterns live unpacked in RAM (PAT(i); on the FM-1 two at a time, the others packed in
 * the working image); the saved projects are packed images: each pattern as a blob of its sounds, its trigs only and
 * its locks only, so a typical one is 0.5-1 KB, and a blank (INIT) one nothing.
 *   SAVE          the current pattern's reload point (into the open project's image)
 *   GLO + SAVE    reload: the current pattern back to that point
 *   hold SAVE     the whole project
 * The images live in RAM; the store (them, the working patterns, the settings) is one stream, into a buffer on the
 * computer (host, browser) and into the flash on the FM-1 (m2k_fw_store_put / _get), never whole in its RAM. */

#ifndef M2K_IMG_DATA
#define M2K_IMG_DATA (160u * 1024u)        /* a project's packed patterns (the FM-1's first build: 28 KB, 16 of them) */
#endif
#define IMG_DATA M2K_IMG_DATA
/* the most a pattern packs to: its head (2 + 8 + the machines + the globals + the mutes), every kit, its trig mask,
 * every step a trig, every lock */
#define BLOB_MAX (2 + 8 + M2K_TRACKS + G_COUNT + 1 + M2K_TRACKS * P_COUNT + M2K_TRACKS * M2K_STEPS / 8 + \
                  M2K_TRACKS * M2K_STEPS * 4 + 2 + M2K_LOCKS * 4)
#define BLOB_ANY BLOB_MAX

typedef struct {
    char name[8];
    uint32_t used;
    uint16_t len[M2K_PATTERNS];
    uint8_t data[IMG_DATA];
} m2k_img_t;

static m2k_img_t proj[M2K_PROJECTS] POOL;
static m2k_img_t work_img POOL;              /* scratch: packing a whole project, the store */
static uint8_t blob[BLOB_MAX];
static int cur_proj;

/* -------------------------------------------------------------------------------------- one pattern, packed */

/* RAGANA's pattern, its one format: 'R' 1, the name, the machines, the globals, the mutes, the kits, the trig mask, each
 * trig (note, flags, condition, ratchets), the locks (their count, then track, step, parameter, value) */
#define PAT_FMT 9                     /* (2: the timbre's filter; 3: AGIT's LOOP, 50 a kit; 4: 0.3's chain, 61 a kit,
                                       * the reverb's room; 5: VELNS's SAT for its POS; 6: three timbres; 7: the arps; 8:
                                       * VELNS's DPTH a timbre's; 9: four timbres, BAL / the pans / XMOD's MIX burnt.
                                       * From 9 on the one before is read too (the owner's, 0.9.3: saves survive) */
#define PAT_FMT8 8                    /* 0.9.2's: three timbres, 55 globals (pat_glob8) */
/* a kit's value as it may be stored: FILT ENV both ways up to 254 (m2k.h's P_FENV), the rest 0..127 */
static inline uint8_t kit_val(int k, int v) { return (uint8_t)(v > (k == P_FENV ? 254 : 127) ? (k == P_FENV ? 254 : 127) : v); }
static int pat_pack(const m2k_pattern_t *p, uint8_t *o)
{
    int n = 0;
    o[n++] = 'R';
    o[n++] = PAT_FMT;
    m_cpy(o + n, p->name, 8); n += 8;
    m_cpy(o + n, p->machine, M2K_TRACKS); n += M2K_TRACKS;
    m_cpy(o + n, p->glob, G_COUNT); n += G_COUNT;
    o[n++] = p->mute;
    for (int t = 0; t < M2K_TRACKS; t++) { m_cpy(o + n, p->kit[t], P_COUNT); n += P_COUNT; }
    uint8_t *mask = o + n;
    m_set(mask, 0, M2K_TRACKS * M2K_STEPS / 8);
    n += M2K_TRACKS * M2K_STEPS / 8;
    for (int t = 0; t < M2K_TRACKS; t++)
        for (int s = 0; s < M2K_STEPS; s++) {
            const m2k_step_t *st = &p->step[t][s];
            if (!(st->flags & ST_TRIG)) continue;
            int b = t * M2K_STEPS + s;
            mask[b >> 3] |= (uint8_t)(1u << (b & 7));
            o[n++] = st->note; o[n++] = st->flags; o[n++] = st->cond; o[n++] = st->rtrg;
        }
    int nl = 0, at = n;
    n += 2;
    for (int i = 0; i < M2K_LOCKS; i++) {
        const m2k_lock_t *l = &p->lock[i];
        if (l->trk >= M2K_TRACKS) continue;
        o[n++] = l->trk; o[n++] = l->step; o[n++] = l->param; o[n++] = l->val;
        nl++;
    }
    o[at] = (uint8_t)(nl & 0xFF);
    o[at + 1] = (uint8_t)(nl >> 8);
    return n;
}

/* a blob's shape by its format: its timbres and its globals (0: not one this build reads) */
static int pat_shape(const uint8_t *o, int len, int *nt, int *ng)
{
    if (len < 2 || o[0] != 'R') return 0;
    if (o[1] == PAT_FMT) { *nt = M2K_TRACKS; *ng = G_COUNT; return 1; }
    if (o[1] == PAT_FMT8) { *nt = 3; *ng = 55; return 1; }
    return 0;
}
/* format 8's globals (three timbres) into this build's: each where it is now; D as a new pattern has it; BAL and the
 * pans dropped; XMOD's MIX and A B C into the knobs that send and return (the square root of MIX x its own: the same
 * depth where they were all one, none where MIX was 0); VELNS's SRC to its place among six (A B C, A+B, ALL) */
static void pat_glob8(m2k_pattern_t *p, const uint8_t *o)
{
    enum { O_SPD = 12, O_TLEN = 15, O_TPRB = 18, O_XMOD = 25, O_VTON = 26, O_RSIZ = 29, O_XMA = 34, O_LVL = 37, O_AMD = 40,
           O_ASP = 43, O_ARN = 46, O_AGT = 49, O_VDP = 52 };
    uint8_t *g = p->glob;
    m_cpy(g, o, 12);                                       /* TMPO .. DRIV */
    static const struct { uint8_t to, from; } ARR[] = {{G_SPD1, O_SPD}, {G_TLEN1, O_TLEN}, {G_TPRB1, O_TPRB}, {G_LVL1, O_LVL},
        {G_AMD1, O_AMD}, {G_ASP1, O_ASP}, {G_ARN1, O_ARN}, {G_AGT1, O_AGT}, {G_VDP1, O_VDP}};
    for (unsigned a = 0; a < sizeof ARR / sizeof *ARR; a++) for (int t = 0; t < 3; t++) g[ARR[a].to + t] = o[ARR[a].from + t];
    g[G_VTON] = o[O_VTON]; g[G_VSAT] = o[O_VTON + 2];
    const int src = (o[O_VTON + 1] * 5) >> 7;              /* (A B C A+B ALL of five) */
    g[G_VSRC] = (uint8_t)(((src < 3 ? src : src + 1) * 128 + 64) / VSRC_N);
    m_cpy(g + G_RSIZ, o + O_RSIZ, 5);
    for (int t = 0; t < 3; t++) { const int v = (int)isqrt32((uint32_t)(o[O_XMOD] * o[O_XMA + t])); g[G_XMA1 + t] = (uint8_t)(v > 127 ? 127 : v); }
}

/* the mixer's fader burnt (0.9.3, the owner's: HOME MIX turns ENV's VOL itself): an older pattern's fader below whole
 * folded into its timbre's VOL and VOL's locks, the fader then whole. Both laws are squares (T_VOL, T_VOLK 1.758 times
 * it), so VOL x fader / 127 is the level heard as it was (the sends follow VOL as they followed the fader) */
static void pat_lvl_fold(m2k_pattern_t *p)
{
    for (int t = 0; t < M2K_TRACKS; t++) {
        const int g = p->glob[G_LVL1 + t];
        if (g >= 127) continue;
        p->kit[t][P_VOL] = (uint8_t)((p->kit[t][P_VOL] * g + 63) / 127);
        for (int i = 0; i < M2K_LOCKS; i++)
            if (p->lock[i].trk == t && p->lock[i].param == P_VOL) p->lock[i].val = (uint8_t)((p->lock[i].val * g + 63) / 127);
        p->glob[G_LVL1 + t] = 127;
    }
}

/* a pattern read back: this build's format or the one before (0.9.2's: three timbres, D new); anything else, cut short
 * or out of range is refused (0) */
static int pat_unpack(m2k_pattern_t *p, const uint8_t *o, int len)
{
    int nt, ng;
    if (!pat_shape(o, len, &nt, &ng)) return 0;
    const int head = 2 + 8 + nt + ng + 1 + nt * P_COUNT + nt * M2K_STEPS / 8 + 2;
    if (len < head) return 0;
    int n = 2;
    m_set(p, 0, sizeof *p);
    if (nt < M2K_TRACKS) pat_init(p, "");                  /* (an older pattern: what it lacks as a new one has it) */
    m_cpy(p->name, o + n, 8); n += 8;
    p->name[7] = 0;
    m_cpy(p->machine, o + n, nt); n += nt;
    if (ng == G_COUNT) m_cpy(p->glob, o + n, G_COUNT); else pat_glob8(p, o + n);
    n += ng;
    p->mute = (uint8_t)(o[n++] & ((1u << nt) - 1u));
    for (int t = 0; t < nt; t++) {
        if (p->machine[t] >= M_COUNT) p->machine[t] = M_SPIGA;
        for (int k = 0; k < P_COUNT; k++) p->kit[t][k] = kit_val(k, o[n + k]);
        n += P_COUNT;
    }
    for (int g = 0; g < G_COUNT; g++) if (p->glob[g] > 127 && g != G_TMPO) p->glob[g] = 127;
    const uint8_t *mask = o + n;
    n += nt * M2K_STEPS / 8;
    for (int t = 0; t < M2K_TRACKS; t++)
        for (int s = 0; s < M2K_STEPS; s++) {
            m2k_step_t *st = &p->step[t][s];
            st->note = 60;
            int b = t * M2K_STEPS + s;
            if (t >= nt || !((mask[b >> 3] >> (b & 7)) & 1)) continue;
            if (n + 4 > len) return 0;
            st->note = o[n] & 127; st->flags = o[n + 1]; st->cond = o[n + 2] < C_COUNT ? o[n + 2] : C_ALWAYS;
            st->rtrg = o[n + 3] > 4 ? 4 : o[n + 3];
            n += 4;
        }
    if (n + 2 > len) return 0;
    int nl = o[n] | (o[n + 1] << 8);
    n += 2;
    for (int i = 0; i < M2K_LOCKS; i++) p->lock[i].trk = 0xFF;
    for (int i = 0; i < nl && i < M2K_LOCKS; i++) {
        if (n + 4 > len) return 0;
        m2k_lock_t *l = &p->lock[i];
        *l = (m2k_lock_t){o[n], o[n + 1], o[n + 2], 0};
        if (l->trk >= nt || l->step >= M2K_STEPS || l->param >= P_COUNT) l->trk = 0xFF;
        else l->val = kit_val(l->param, o[n + 3]);
        n += 4;
    }
    pat_lvl_fold(p);
    return 1;
}

/* ------------------------------------------------------------------------------------------------ an image */

static uint32_t img_off(const m2k_img_t *im, int i)
{
    uint32_t o = 0;
    for (int k = 0; k < i; k++) o += im->len[k];
    return o;
}

static int img_put(m2k_img_t *im, int i, const uint8_t *b, int n)
{
    uint32_t off = img_off(im, i), old = im->len[i];
    if (im->used - old + (uint32_t)n > IMG_DATA) return 0;
    uint32_t tail = im->used - off - old;
    /* move the tail to its new place; regions overlap: copy in the safe direction */
    uint8_t *src = im->data + off + old, *dst = im->data + off + (uint32_t)n;
    if (dst < src) for (uint32_t k = 0; k < tail; k++) dst[k] = src[k];
    else for (uint32_t k = tail; k > 0; k--) dst[k - 1] = src[k - 1];
    m_cpy(im->data + off, b, (uint32_t)n);
    im->len[i] = (uint16_t)n;
    im->used = im->used - old + (uint32_t)n;
    return 1;
}

static const uint8_t *img_get(const m2k_img_t *im, int i, int *n)
{
    *n = im->len[i];
    return im->data + img_off(im, i);
}

static void img_clear(m2k_img_t *im, const char *name)
{
    m_set(im->name, 0, sizeof im->name);
    for (int i = 0; i < 7 && name[i]; i++) im->name[i] = name[i];
    im->used = 0;
    m_set(im->len, 0, sizeof im->len);
}

static m2k_pattern_t pat_tmp POOL;           /* scratch: the factory's blank, an old demo read back */
static void pattern_init_blank(m2k_pattern_t *p);

/* a blank pattern (INIT) packed: in an image it takes no bytes (its length 0), as an empty slot reads */
static uint8_t blank_blob[1024] POOL;             /* (a blank packs to about 500 bytes) */
static int blank_n;

static void blank_set(void)                         /* the blank, packed (-1: too large to keep; none then) */
{
    pattern_init_blank(&pat_tmp);
    int n = pat_pack(&pat_tmp, blob);
    if (n > (int)sizeof blank_blob) { blank_n = -1; return; }
    m_cpy(blank_blob, blob, (uint32_t)n);
    blank_n = n;
}

static int pat_pack_img(const m2k_pattern_t *p)     /* into blob; a blank is 0 */
{
    if (!blank_n) blank_set();
    int n = pat_pack(p, blob);
    if (n != blank_n) return n;
    for (int k = 0; k < n; k++) if (blob[k] != blank_blob[k]) return n;
    return 0;
}

static int img_put_pat(m2k_img_t *im, int i, const m2k_pattern_t *p) { int n = pat_pack_img(p); return img_put(im, i, blob, n); }

#if PAT_CACHE
/* the cache: two patterns unpacked (pat_idx), the rest packed in the working image. A slot is taken for another
 * pattern only from one not playing (written back first); the image keeps room for both held to be written back and
 * the playing one to grow to the most a pattern packs to (pat_can_open, pat_room), so writing back always fits. Should
 * it not (a store from elsewhere filled the image), what is held stays held: nothing is dropped unwritten */
static int pat_flush(int v) { return pat_idx[v] < 0 || img_put_pat(&work_img, pat_idx[v], &store_.p[v]); }   /* 0: no room */
static void pat_drop(void) { pat_idx[0] = pat_idx[1] = -1; }       /* the working image replaced: nothing held */

static m2k_pattern_t *pat_load(int i)
{
    int v = pat_idx[0] == cur_pat ? 1 : pat_idx[1] == cur_pat ? 0 : pat_idx[1] == (int)sq.queued ? 0 : 1, n;
    m2k_pattern_t *p = &store_.p[v];
    if (!pat_flush(v)) p = &pat_tmp;               /* the slot's pattern does not fit back: kept; i read, not held */
    else pat_idx[v] = (int16_t)i;
    const uint8_t *b = img_get(&work_img, i, &n);
    if (!n || !pat_unpack(p, b, n)) pattern_init_blank(p);
    return p;
}

/* the working image's bytes once what is held is written back, each held pattern as it packs now (or as it stands,
 * if more), all but pattern j's (-1: none left out) */
static uint32_t work_used(int j)
{
    uint32_t used = work_img.used - (j >= 0 ? work_img.len[j] : 0u);
    for (int v = 0; v < 2; v++) {
        int h = pat_idx[v];
        if (h < 0 || h == j) continue;
        uint32_t now = (uint32_t)pat_pack_img(&store_.p[v]);
        if (now > work_img.len[h]) used += now - work_img.len[h];
    }
    return used;
}

/* may pattern j play next: the others as they pack now (both held among them), and room for j to grow to the largest a
 * pattern packs to */
static int pat_can_open(int j) { return j == cur_pat || work_used(j) + BLOB_MAX <= IMG_DATA; }
#else
static int pat_can_open(int j) { (void)j; return 1; }
#endif

/* a pattern's name without unpacking it (the screen's lists): the slot's when it is held, else its blob's */
static const char *pat_name(int i)
{
#if PAT_CACHE
    static char nm[8];
    if (pat_idx[0] == i || pat_idx[1] == i) return PAT(i)->name;
    int n;
    const uint8_t *b = img_get(&work_img, i, &n);
    if (n < 10) return "INIT";
    m_cpy(nm, b + 2, 8);
    nm[7] = 0;
    return nm;
#else
    return PAT(i)->name;
#endif
}

/* the fork: has pattern i a trig, on any track -- without unpacking it (HOME's keys): the slot's steps when it is held,
 * else its blob's trig mask (pat_pack_v). Patterns' names are kept in the store, no longer shown */
static int pat_has_trigs(int i)
{
#if PAT_CACHE
    if (pat_idx[0] != i && pat_idx[1] != i) {
        int n;
        const uint8_t *b = img_get(&work_img, i, &n);
        int nt, ng;
        if (n < 10 || !pat_shape(b, n, &nt, &ng)) return 0;
        /* the trig mask after the head: name, machines, globals, mutes, kits (pat_pack) */
        const int at = 2 + 8 + nt + ng + 1 + nt * P_COUNT, w = nt * M2K_STEPS / 8;
        for (int k = 0; k < w && at + k < n; k++) if (b[at + k]) return 1;
        return 0;
    }
#endif
    const m2k_pattern_t *p = PAT(i);
    for (int t = 0; t < M2K_TRACKS; t++)
        for (int st = 0; st < M2K_STEPS; st++) if (p->step[t][st].flags & ST_TRIG) return 1;
    return 0;
}

/* may add more bytes go into the working image, the playing pattern's room kept (a paste into many) */
static int pat_room(int add)
{
#if PAT_CACHE
    return work_used(cur_pat) + (uint32_t)add + BLOB_MAX <= IMG_DATA;
#else
    (void)add;
    return 1;
#endif
}

/* every working pattern into the scratch image (on the FM-1 the working image itself: the two held written back);
 * 0 when they do not fit */
static int img_pack_work(const char *name)
{
#if PAT_CACHE
    int a = pat_flush(0), b = pat_flush(1);
    if (!a) a = pat_flush(0);                      /* (the second may have made room) */
    if (!a || !b) return 0;
    m_set(work_img.name, 0, sizeof work_img.name);
    for (int i = 0; i < 7 && name[i]; i++) work_img.name[i] = name[i];
    return 1;
#else
    img_clear(&work_img, name);
    for (int i = 0; i < M2K_PATTERNS; i++)
        if (!img_put_pat(&work_img, i, PAT(i))) return 0;
    return 1;
#endif
}

/* every working pattern into an image; 0 when they do not fit (the image is then left as it was) */
static int img_pack_all(m2k_img_t *dst, const char *name)
{
    if (!img_pack_work(name)) return 0;
    m_cpy(dst, &work_img, (uint32_t)(sizeof *dst - IMG_DATA + work_img.used));
    return 1;
}

/* the sound library: 128 slots (S001..S128, M2K_SOUNDS in m2k.h), each a track's machine and its parameters, a
 * category and the note it was made at, kept with the store. An empty slot (no name) is INIT: loading it starts the
 * track's machine afresh. The factory fills the first 96 with its own, twelve a category (m2k_lib.c), the rest INIT.
 * The store keeps a sound as it always has (SND_REC: its name, machine and a kit of 71), and the ADSR's three of every
 * slot in a section of their own ('A') only when a sound uses them: a library without them stores byte for byte as
 * before, and an older build reads it, those three left out */
#define SND_NAME 12                                /* a preset's name: 10 characters (NAME's cells), its end, a spare */
typedef struct { char name[SND_NAME]; uint8_t machine, kit[P_COUNT]; } m2k_sound_t;
#define SND_REC (SND_NAME + 1 + P_COUNT)                      /* a sound's record in the store's 'S': its name, machine and whole kit */
_Static_assert(__builtin_offsetof(m2k_sound_t, kit) == SND_NAME + 1, "a sound's record is its first SND_REC bytes");
static m2k_sound_t snd[M2K_SOUNDS] POOL;
/* the presets' categories (NAME's CAT: the owner's eight) */
enum { CAT_ALL, CAT_DRON, CAT_PAD, CAT_BASS, CAT_LEAD, CAT_PERC, CAT_NOIS, CAT_FX, CAT_KEYS, CAT_COUNT };
static const char *const CAT_N[CAT_COUNT] = {"ALL", "DRON", "PAD", "BASS", "LEAD", "PERC", "NOIS", "FX", "KEYS"};
static uint8_t snd_cat[M2K_SOUNDS];                /* CAT_*; 0 none */
static uint8_t snd_root[M2K_SOUNDS];               /* the note each was made at: loaded, its track's keys go there */

/* a track's notes: the lowest and highest of its trigs (lo > hi with none) */
static void track_notes(const m2k_pattern_t *p, int t, int *lo, int *hi)
{
    *lo = 127; *hi = 0;
    for (int s = 0; s < M2K_STEPS; s++)
        if (p->step[t][s].flags & ST_TRIG) { int n = p->step[t][s].note; *lo = n < *lo ? n : *lo; *hi = n > *hi ? n : *hi; }
}

/* a track's root: the note its trigs sit on most within the pattern's length (the lowest of equals), so a drum tuned
 * to the key by its note keeps it and a line its home note; -1 without trigs */
static int pat_root(const m2k_pattern_t *p, int t)
{
    uint8_t cnt[128];
    m_set(cnt, 0, sizeof cnt);
    int best = -1, len = CLAMP(p->glob[G_LEN], 1, 64);
    for (int st = 0; st < len; st++) {
        if (!(p->step[t][st].flags & ST_TRIG)) continue;
        int n = p->step[t][st].note & 127;
        if (cnt[n] < 255) cnt[n]++;
        if (best < 0 || cnt[n] > cnt[best] || (cnt[n] == cnt[best] && n < best)) best = n;
    }
    return best;
}

/* a sound's category when none is given: by its envelope and the notes it plays (lo > hi: none known) */
static int sound_guess(int m, const uint8_t *k, int lo, int hi)
{
    (void)m;
    int mid = lo > hi ? 60 : (lo + hi) / 2;
    return k[P_DEC] == 127 ? CAT_DRON : k[P_DEC] <= 30 ? CAT_PERC : mid < 48 ? CAT_BASS : k[P_ATK] >= 14 ? CAT_PAD : CAT_LEAD;
}

/* the fork: "B03T2", the pattern's slot and the track (its name, no longer shown, was the author's "MAMMO3") */
static void sound_name(char *o, const m2k_pattern_t *p, int t)
{
#if PAT_CACHE
    const int i = p == &store_.p[0] ? pat_idx[0] : p == &store_.p[1] ? pat_idx[1] : cur_pat;
#else
    const int i = (int)(p - pat);
#endif
    const int n = (i & 15) + 1;
    o[0] = (char)('A' + (i >> 4));
    o[1] = (char)('0' + n / 10);
    o[2] = (char)('0' + n % 10);
    o[3] = 'T';
    o[4] = (char)('1' + t);
    o[5] = 0;
}

/* a track's sound into a slot, made at note root (-1: its trigs' root, or its machine's home note without trigs) */
static void sound_save(int slot, const m2k_pattern_t *p, int t, int cat, int root)    /* cat 0: guessed */
{
    m2k_sound_t *d = &snd[slot % M2K_SOUNDS];
    m_set(d, 0, sizeof *d);
    sound_name(d->name, p, t);
    d->machine = p->machine[t];
    m_cpy(d->kit, p->kit[t], P_COUNT);
    int lo, hi;
    track_notes(p, t, &lo, &hi);
    snd_cat[slot % M2K_SOUNDS] = (uint8_t)(cat ? cat : sound_guess(d->machine, d->kit, lo, hi));
    if (root < 0) root = pat_root(p, t);
    snd_root[slot % M2K_SOUNDS] = (uint8_t)(root < 0 ? mach_home(d->machine) : root & 127);
}

/* a sound's note from a store before the notes were kept, by its category: a kick at C2, a bass at C3, the rest C4 */
static int root_guess(int cat) { return cat == CAT_BASS || cat == CAT_DRON ? 48 : 60; }

static void lib_factory(void);                  /* (m2k_lib.c) */
static void sounds_factory(void) { lib_factory(); }

/* the blank pattern (INIT): both timbres SPIGA's INIT */
static void pattern_init_blank(m2k_pattern_t *p)
{
    pat_init(p, "INIT");
    for (int t = 0; t < M2K_TRACKS; t++) kit_init(p, t, M_SPIGA);
    p->glob[G_TMPO] = 120 - 30;
    p->glob[G_VERB] = 31;
    p->glob[G_DAMP] = 86;
}

/* the working patterns from an image: empty or broken slots become blank patterns (on the FM-1 the image becomes the
 * working one, each pattern unpacked as it is wanted) */
static void img_unpack_all(const m2k_img_t *im)
{
#if PAT_CACHE
    if (im != &work_img) m_cpy(&work_img, im, (uint32_t)(sizeof *im - IMG_DATA + im->used));
    pat_drop();
#else
    for (int i = 0; i < M2K_PATTERNS; i++) {
        int n;
        const uint8_t *b = img_get(im, i, &n);
        if (!n || !pat_unpack(PAT(i), b, n)) pattern_init_blank(PAT(i));
    }
#endif
}

/* ---------------------------------------------------------------------------------------------- the actions */

static void work_reset_current(void)
{
    lockmap_build();
    for (int t = 0; t < M2K_TRACKS; t++) m_cpy(trk[t].eff, PAT(cur_pat)->kit[t], P_COUNT);
}

static int pattern_save(void) { return img_put_pat(&proj[cur_proj], cur_pat, PAT(cur_pat)); }

static int pattern_reload(void)
{
    int n;
    const uint8_t *b = img_get(&proj[cur_proj], cur_pat, &n);
    if (n) { if (!pat_unpack(PAT(cur_pat), b, n)) return 0; }
    else pattern_init_blank(PAT(cur_pat));
    work_reset_current();
    return 1;
}

static int project_save(int slot)
{
    char name[8];
    m_cpy(name, proj[slot].name, 8);
    if (!name[0]) { name[0] = 'P'; name[1] = (char)('1' + slot); name[2] = 0; }
    if (!img_pack_all(&proj[slot], name)) return 0;
    cur_proj = slot;
    return 1;
}

static void seq_play(int on);
static void undo_forget(void);                   /* (m2k_ui.c) the undo's copy is of patterns about to go */

static void project_load(int slot)
{
    seq_play(0);
    undo_forget();
    img_unpack_all(&proj[slot]);
    cur_proj = slot;
    cur_pat = 0;
    sq.queued = 0;
    work_reset_current();
    keys_home();
}

/* the settings are the store's too: one turned is saved once it has stood a while (a knob turned is many detents) */
static uint32_t set_at;                          /* the sample of the last change */
static uint8_t set_wait;                         /* 1: one waits to be saved */

/* the factory: every pattern blank (INIT), no demo (the owner), the sounds' slots empty */
static void projects_factory(void)
{
    blank_set();                                 /* the blank, packed: what an image keeps as nothing */
#if PAT_CACHE
    pat_drop();
    img_clear(&work_img, "WORK");                /* every pattern blank (INIT) */
#endif
    for (int i = 0; i < M2K_PATTERNS; i++) pattern_init_blank(PAT(i));
    sounds_factory();
    img_pack_all(&proj[0], "P1");
    set_wait = 0;
    for (int k = 1; k < M2K_PROJECTS; k++) {     /* the blank projects: every pattern INIT */
        char nm[8] = {'P', (char)('1' + k), 0};
        img_clear(&proj[k], nm);
    }
    cur_proj = 0;
}

/* ---------------------------------------------------------------------------------------------- the store */
/* everything the instrument keeps, as one blob for the platform to save: the settings, the working patterns,
 * the projects. "RGN1", version, open project; then images as (name, used, len[], data). */

#define STORE_MAX (16 + S_COUNT + (M2K_PROJECTS + 1) * (12 + 2 * M2K_PATTERNS + IMG_DATA) + 6 + SND_REC * M2K_SOUNDS + \
                   2 * M2K_SOUNDS)
#ifndef M2K_FW
static uint8_t store_buf[STORE_MAX] POOL;
#endif

/* the stream: st_put writes at st_at and moves on, st_get reads so (0 past the end, or when the flash fails) */
static uint32_t st_at;
static int st_bad;

static void st_put(const void *p, uint32_t n)
{
#ifdef M2K_FW
    if (!st_bad && m2k_fw_store_put(st_at, (const uint8_t *)p, n)) st_bad = 1;
#else
    if (st_at + n <= STORE_MAX) m_cpy(store_buf + st_at, p, n);
    else st_bad = 1;
#endif
    st_at += n;
}

static int st_get(void *p, uint32_t n, uint32_t len)
{
    if (st_at + n > len) return 0;
#ifdef M2K_FW
    if (m2k_fw_store_get(st_at, (uint8_t *)p, n)) return 0;
#else
    m_cpy(p, store_buf + st_at, n);
#endif
    st_at += n;
    return 1;
}

/* an image as the stream has it: its name, its length, the lengths of its first n patterns (n may differ from this
 * build's: the FM-1 keeps 16 a project, the browser 64), their data */
static void ser_img(const m2k_img_t *im, int n)
{
    uint8_t h[12], l[2];
    uint32_t used = 0;
    for (int i = 0; i < n && i < M2K_PATTERNS; i++) used += im->len[i];
    m_cpy(h, im->name, 8);
    for (int k = 0; k < 4; k++) h[8 + k] = (uint8_t)(used >> (8 * k));
    st_put(h, 12);
    for (int i = 0; i < n; i++) {
        uint16_t v = i < M2K_PATTERNS ? im->len[i] : 0;
        l[0] = (uint8_t)v; l[1] = (uint8_t)(v >> 8);
        st_put(l, 2);
    }
    st_put(im->data, used);
}

/* an image from the stream, of n patterns: the first this build keeps (those past it skipped, those short of it blank);
 * through the scratch image (an image refused is left as it was), or straight into im. im 0: skipped whole */
static int deser_img(m2k_img_t *im, uint32_t len, int direct, int n)
{
    m2k_img_t *t = direct && im ? im : &work_img;
    uint8_t h[12], l[2];
    uint32_t used, keep = 0, sum = 0;
    if (!st_get(h, 12, len)) return 0;
    used = (uint32_t)h[8] | ((uint32_t)h[9] << 8) | ((uint32_t)h[10] << 16) | ((uint32_t)h[11] << 24);
    if (!im) {                                          /* not kept: past it */
        if (st_at + 2u * (uint32_t)n + used > len) return 0;
        st_at += 2u * (uint32_t)n + used;
        return 1;
    }
    m_cpy(t->name, h, 8);
    t->name[7] = 0;
    m_set(t->len, 0, sizeof t->len);
    for (int i = 0; i < n; i++) {
        if (!st_get(l, 2, len)) return 0;
        uint16_t v = (uint16_t)(l[0] | (l[1] << 8));
        sum += v;
        if (i < M2K_PATTERNS) { t->len[i] = v; keep += v; }
    }
    if (sum != used || keep > IMG_DATA || !st_get(t->data, keep, len)) return 0;
    if (st_at + (used - keep) > len) return 0;
    st_at += used - keep;
    t->used = keep;
    if (!direct) m_cpy(im, t, (uint32_t)(sizeof *im - IMG_DATA + t->used));
    return 1;
}

/* an image in the stream checked and passed over, nothing taken: its lengths add up to its length, and when it is
 * kept, the patterns this build keeps fit an image, each no more than a pattern packs to */
static int img_check(uint32_t len, int n, int kept)
{
    uint8_t h[12], l[2];
    uint32_t used, keep = 0, sum = 0;
    if (!st_get(h, 12, len)) return 0;
    used = (uint32_t)h[8] | ((uint32_t)h[9] << 8) | ((uint32_t)h[10] << 16) | ((uint32_t)h[11] << 24);
    for (int i = 0; i < n; i++) {
        if (!st_get(l, 2, len)) return 0;
        uint32_t v = (uint32_t)(l[0] | (l[1] << 8));
        sum += v;
        if (i < M2K_PATTERNS) { keep += v; if (kept && v > BLOB_ANY) return 0; }
    }
    if (sum != used || (kept && keep > IMG_DATA) || st_at + used > len) return 0;
    st_at += used;
    return 1;
}

/* the sound library after the images: 'S', its count, the slots (SND_REC each); 'C', its count, the categories; 'R',
 * its count, the notes they were made at */
static int snd_check(uint32_t len)
{
    uint8_t sh[2];
    if (!st_get(sh, 2, len) || sh[0] != 'S' || st_at + sh[1] * (uint32_t)SND_REC > len) return 0;
    st_at += sh[1] * (uint32_t)SND_REC;
    if (!st_get(sh, 2, len) || sh[0] != 'C' || st_at + sh[1] > len) return 0;
    st_at += sh[1];
    return st_get(sh, 2, len) && sh[0] == 'R' && st_at + sh[1] <= len;
}
#ifndef M2K_FW
uint8_t *m2k_store_buf(int *max)
{
    *max = STORE_MAX;
    return store_buf;
}
#endif

/* the store, RAGANA's version 1: "RGN1" 1, the open project and pattern, 0, how many patterns a project and how many
 * projects it holds; the settings; the working patterns; the projects; the sound library ('S', its count, each slot;
 * 'C' and 'R' so for their categories and notes). MONO2K's and stores are refused: the factory then */
static int store_pack_nk(int n, int k)
{
    uint8_t h[10] = {'R', 'G', 'N', '1', 4, (uint8_t)cur_proj, (uint8_t)cur_pat, 0, (uint8_t)n, (uint8_t)k};
    if (cur_proj >= k) h[5] = 0;
    if (cur_pat >= n) h[6] = 0;
    st_at = 0;
    st_bad = 0;
    st_put(h, 10);
    st_put(store_.set, S_COUNT);
    if (!img_pack_work("WORK")) return 0;
    ser_img(&work_img, n);
    for (int i = 0; i < k; i++) ser_img(&proj[i == 0 && cur_proj >= k ? cur_proj : i < M2K_PROJECTS ? i : 0], n);
    uint8_t sh[2] = {'S', M2K_SOUNDS};
    st_put(sh, 2);
    for (int i = 0; i < M2K_SOUNDS; i++) st_put(&snd[i], SND_REC);
    sh[0] = 'C';
    st_put(sh, 2);
    st_put(snd_cat, sizeof snd_cat);
    sh[0] = 'R';
    st_put(sh, 2);
    st_put(snd_root, sizeof snd_root);
    return st_bad ? 0 : (int)st_at;
}
int m2k_store_pack(void) { return store_pack_nk(M2K_PATTERNS, M2K_PROJECTS); }

int m2k_store_pack_as(int patterns, int projects)
{
    if (patterns < 1 || patterns > M2K_PATTERNS || projects < 1 || projects > M2K_PROJECTS) return 0;
    return store_pack_nk(patterns, projects);
}

int m2k_store_unpack(int len)
{
    uint8_t o[10], set[S_COUNT];
    uint32_t n = (uint32_t)len;
    st_at = 0;
    if (!st_get(o, 10, n) || o[0] != 'R' || o[1] != 'G' || o[2] != 'N' || o[3] != '1' || o[4] != 4) return 0;   /* (4: kits of 61) */
    int np = o[8], nk = o[9];
    if (np < 1 || np > 64 || nk < 1 || nk > 16) return 0;
    if (!st_get(set, S_COUNT, n)) return 0;
    /* the whole stream first, nothing taken: a store cut short or damaged leaves the instrument as it was */
    uint32_t body = st_at;
    for (int i = 0; i <= nk; i++) if (!img_check(n, np, i <= M2K_PROJECTS)) return 0;
    if (!snd_check(n)) return 0;
    st_at = body;
    /* then taken whole. (A read failing now is the flash's: the factory, rather than half of each) */
    undo_forget();
#if PAT_CACHE
    pat_drop();                                             /* the working image is about to be replaced */
#endif
    if (!deser_img(&work_img, n, 1, np)) { projects_factory(); return 0; }
    for (int i = 0; i < nk; i++)
        if (!deser_img(i < M2K_PROJECTS ? &proj[i] : 0, n, 1, np)) { projects_factory(); return 0; }
    for (int i = nk; i < M2K_PROJECTS; i++) {               /* projects the store has not: blank ones */
        char nm[8] = {'P', (char)('1' + i), 0};
        img_clear(&proj[i], nm);
    }
    uint8_t sh[2];
    if (st_get(sh, 2, n) && sh[0] == 'S') {                 /* the sound library: the slots this build keeps */
        m_set(snd, 0, sizeof snd);
        m_set(snd_cat, 0, sizeof snd_cat);
        m_set(snd_root, 0, sizeof snd_root);
        for (int i = 0; i < sh[1]; i++) {
            m2k_sound_t tmp;
            m_set(&tmp, 0, sizeof tmp);
            if (!st_get(&tmp, SND_REC, n)) break;
            if (i >= M2K_SOUNDS) continue;
            snd[i] = tmp;
            snd[i].name[SND_NAME - 1] = 0;
            if (snd[i].machine >= M_COUNT) snd[i].name[0] = 0;
            for (int k = 0; k < P_COUNT; k++) snd[i].kit[k] = kit_val(k, snd[i].kit[k]);   /* (FILT ENV down kept) */
        }
        if (st_get(sh, 2, n) && sh[0] == 'C') {
            for (int i = 0; i < sh[1]; i++) { uint8_t c; if (!st_get(&c, 1, n)) break; if (i < M2K_SOUNDS) snd_cat[i] = c < CAT_COUNT ? c : 0; }
            if (st_get(sh, 2, n) && sh[0] == 'R')
                for (int i = 0; i < sh[1]; i++) { uint8_t r; if (!st_get(&r, 1, n)) break; if (i < M2K_SOUNDS) snd_root[i] = r & 127; }
        }
    }
    img_unpack_all(&work_img);
    for (int i = 0; i < S_COUNT; i++) store_.set[i] = set[i] > 127 ? 127 : set[i];
    set_wait = 0;                                           /* (a setting turned before: replaced) */
    cur_proj = o[5] < M2K_PROJECTS ? o[5] : 0;
    cur_pat = o[6] < M2K_PATTERNS ? o[6] : 0;
    sq.queued = (uint8_t)cur_pat;
    work_reset_current();
    keys_home();
    return 1;
}
#ifndef M2K_FW
/* a project as a file: its saved image */
int m2k_proj_export(int slot)
{
    if (slot < 0 || slot >= M2K_PROJECTS) return 0;
    static const uint8_t h[6] = {'R', 'G', 'N', 'P', 4, M2K_PATTERNS};   /* RAGANA's project file, 1: the count of patterns follows */
    st_at = 0;
    st_bad = 0;
    st_put(h, 6);
    ser_img(&proj[slot], M2K_PATTERNS);
    return st_bad ? 0 : (int)st_at;
}

int m2k_proj_import(int slot, int len)
{
    const uint8_t *o = store_buf;
    if (slot < 0 || slot >= M2K_PROJECTS || len < 6 || o[0] != 'R' || o[1] != 'G' || o[2] != 'N' || o[3] != 'P' || o[4] != 4) return 0;
    st_at = 6;
    return deser_img(&proj[slot], (uint32_t)len, 0, o[5]);
}
#endif

void m2k_project(int slot, int save)
{
    if (slot < 0 || slot >= M2K_PROJECTS) return;
    if (save) project_save(slot);
    else project_load(slot);
}

const char *m2k_project_name(int slot) { return proj[slot % M2K_PROJECTS].name; }
int m2k_project_current(void) { return cur_proj; }
