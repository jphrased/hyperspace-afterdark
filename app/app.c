/* SPDX-License-Identifier: MIT
 * VOLTGRID: the controls and the screens. Part of the unity build, after the platform. The sound is eng.c, the
 * drawing vgfx.c. */
#include "eng.h"
#include "vgfx.h"
#include "fastmath.h"

enum { PG_HOME, PG_EDIT, PG_ENV, PG_LFO, PG_FX, PG_GLO, PG_ARP, PG_SEQ, PG_SONG, PG_SAVE, PG_SHOW, NPG };
static const char *const PG_NAME[NPG] = {"GRID", "SOUND", "ENVELOPE", "LFO", "LIVE FX", "GLOBAL", "ARP", "STEPS", "SONG", "VAULT", "SHOW"};
static const char *const SHOW_NAME[NSHOW + 1] = {"AUTO", "WORMHOLE", "PLANET", "CRYSTAL", "HYPERCITY", "BLACK HOLE", "MIND MELT", "GALAXY", "CUBE WAVE", "NEXUS KNOT", "PRISM BLOOM", "GHOST LATTICE", "EVENT HORIZON", "ASTEROID BELT", "METEOR RAIN", "NEON CIRCUIT", "NEBULA TIDE", "COSMIC DRIFT"};
static const char *const TRK_NAME[NTRK] = {"DRUMS", "SUB", "BASS", "CHORD", "LEAD", "COSMOS"};
static const char *const TRK_2[NTRK] = {"DR", "SU", "BA", "CH", "LD", "CO"};
static const uint8_t TRK_RAMP[NTRK] = {R_ORG, R_RED, R_GRN, R_VIO, R_CYAN, R_MAG};
static const char *const FX_NAME[NFX] = {"STUT 8", "STUT 16", "STUT 32", "STUT 64", "TAPE", "REVERSE", "LP DIVE", "HP RISE",
                                         "CRUSH", "GATE", "ECHO", "WARP", "RISER", "LASER", "OCT DN", "MAYHEM",
                                         "PHASER", "ROBOT", "FREEZE", "SHIMMER", "OCT UP", "FIFTH", "SCRATCH", "SHUFFLE",
                                         "GLITCH", "BLK HOLE", "STRINGS", "DOPPLER", "PUMP", "SIREN", "RAYGUN", "NOVA"};
static const char *const LDEST[6] = {"CUTOFF", "PITCH", "SHAPE", "LEVEL", "PAN", "COLOR"};
static const char *const LWAVE[5] = {"SINE", "TRI", "SAW", "SQUARE", "RANDOM"};
static const char *const LRNAME[NLRATE] = {"8 BAR", "4 BAR", "2 BAR", "1 BAR", "1/2", "1/4.", "1/4", "1/8.", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/64"};
static const char *const ARPM[6] = {"OFF", "UP", "DOWN", "UP DN", "RANDOM", "PEDAL"};
static const char *const ARPRN[NARPR] = {"1/4", "1/8", "1/8T.", "1/16", "1/16T", "1/32"};
static const char *const KEYN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const ONOFF[2] = {"OFF", "ON"};
static const char *const THEME[8] = {"VOLT", "EMBER", "MATRIX", "ULTRA", "PRISM", "AURORA", "CANDY", "PLASMA"};
static const char *const CHN[4] = {"100%", "75%", "50%", "25%"};
static const uint8_t WK[16] = PLAT_WHITE_KEYS, BK[11] = PLAT_BLACK_KEYS;
static const uint8_t BK_AT[11] = {0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14};     /* the white key left of each black one */

static struct {
    uint8_t page, sub, lane, flav, slot, sel_used, demo_cur, inited;
    uint32_t keys, btn, now;
    uint8_t ka_kind[NKEYS], ka_trk[NKEYS], ka_note[NKEYS];   /* what a held key did, to undo it when it lets go */
    uint8_t seen[NSTEP];                 /* a held step key: 1 pressed, its step was set; 2 used by a knob or new */
    int8_t hstep;                        /* the step held in STEPS, -1 none */
    Step last;                           /* the note a new step gets */
    char msg[2][20];
    uint32_t msg_t, boot_t, dirty_t, touch_t[7];
    uint8_t dirty, undo_ok, undo_pat, copy_ok, arm_slot;
    char names[8][12];
    uint8_t have[8], bpm8[8];
    int32_t steps_turn;
    float boom;
} ui;
static Pattern undo_buf PLAT_POOL, copy_buf PLAT_POOL;
static SongA ta PLAT_POOL;
static SongB tb;
static uint16_t pal_be[16][256];
static uint16_t band[2][240 * 10] PLAT_POOL;

/* --------------------------------------------------------------- text --- */
static char *scat(char *d, const char *s) { while (*d) d++; while (*s) *d++ = *s++; *d = 0; return d; }
static void itoa_(int v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do t[n++] = (char)('0' + u % 10u); while ((u /= 10u) && n < 11);
    if (v < 0) *b++ = '-';
    while (n) *b++ = t[--n];
    *b = 0;
}
static void scopy(char *d, const char *s, int n) { while (--n && s && *s) *d++ = *s++; *d = 0; }
static void say(const char *a, const char *b)
{
    char t[44];
    scopy(ui.msg[0], a, 20);
    scopy(ui.msg[1], b, 20);
    ui.msg_t = plat_ms();
    if (ann_on()) { t[0] = 0; scat(t, ui.msg[0]); scat(t, " "); scat(t, ui.msg[1]); ann_say(t, 0, ANN_NOW); }
}
void app_say(const char *a, const char *b) { say(a, b); }
static void touched(void) { ui.dirty = 1; ui.dirty_t = plat_ms(); }

/* -------------------------------------------------------------- songs --- */
static void swap_song(void)              /* the song in ta / tb becomes the one that plays, and the other way round */
{
    uint32_t i, f = plat_lock();
    uint32_t *a = (uint32_t *)&sa, *b = (uint32_t *)&ta;
    uint8_t *c = (uint8_t *)&sb, *d = (uint8_t *)&tb;
    for (i = 0; i < sizeof sa / 4u; i++) { uint32_t x = a[i]; a[i] = b[i]; b[i] = x; }
    for (i = 0; i < sizeof sb; i++) { uint8_t x = c[i]; c[i] = d[i]; d[i] = x; }
    plat_unlock(f);
}
static int song_load(int slot)
{
    int ok = plat_store_load((uint32_t)(OBJ_PAT0 + slot), &ta, sizeof ta) == (int)sizeof ta &&
             plat_store_load((uint32_t)(OBJ_SND0 + slot), &tb, sizeof tb) == (int)sizeof tb;
    if (!ok) return 0;
    eng_alloff();
    swap_song();
    if (!eng_song_ok()) { swap_song(); return 0; }
    return 1;
}
static int song_save(int slot)
{
    return plat_store_save((uint32_t)(OBJ_PAT0 + slot), &sa, sizeof sa) == 0 && plat_store_save((uint32_t)(OBJ_SND0 + slot), &sb, sizeof sb) == 0;
}
static void vault_read(void)
{
    int i;
    for (i = 0; i < 8; i++) {
        ui.have[i] = plat_store_load((uint32_t)(OBJ_SND0 + i), &tb, sizeof tb) == (int)sizeof tb && tb.magic == SONG_MAGIC_B;
        if (ui.have[i]) { scopy(ui.names[i], tb.name, 12); ui.bpm8[i] = tb.bpm; }
    }
}
static void demo(int n)                  /* n < 0: an empty song */
{
    uint32_t f;
    eng_play(0);
    eng_alloff();
    f = plat_lock();
    if (n < 0) eng_blank(); else eng_demo(n);
    plat_unlock(f);
    eng_launch(0);
    vg_palette(sb.theme, pal_be);
    ui.flav = 0;
    ui.undo_ok = 0;
}
static void undo_keep(void)
{
    ui.undo_pat = mt.pat;
    undo_buf = sa.pat[ui.undo_pat];
    ui.undo_ok = 1;
}
static void undo(void)
{
    Pattern t;
    if (!ui.undo_ok) { say("NOTHING", "TO UNDO"); return; }
    t = sa.pat[ui.undo_pat];
    sa.pat[ui.undo_pat] = undo_buf;      /* undo again: back */
    undo_buf = t;
    touched();
    say("UNDO", "DONE");
}

/* -------------------------------------------------------------- knobs --- */
enum { K_PCT, K_BI, K_LIST, K_NUM, K_FILT };
typedef struct { const char *lab; uint8_t *v; uint8_t lo, hi, kind, step; const char *const *list; } Knob;
static uint8_t kst[4];                   /* a held step's values, taken apart */
static void kset(Knob *k, const char *lab, uint8_t *v, int lo, int hi, int kind, const char *const *list)
{
    k->lab = lab; k->v = v; k->lo = (uint8_t)lo; k->hi = (uint8_t)hi; k->kind = (uint8_t)kind; k->list = list;
    k->step = (uint8_t)(kind == K_PCT || kind == K_BI || kind == K_FILT ? 2 : 1);
}
static uint8_t shift_v;
static void step_take(void)
{
    if (sb.cur == T_DRUM) {
        uint32_t d = sa.pat[mt.pat].d[ui.lane][ui.hstep];
        kst[0] = (uint8_t)(d & 3u); kst[1] = (uint8_t)((d >> 2 & 3u) + 1u); kst[2] = (uint8_t)(d >> 4 & 3u); kst[3] = 0;
    } else {
        const Step *s = &sa.pat[mt.pat].s[sb.cur - 1][ui.hstep];
        kst[0] = s->note; kst[1] = (uint8_t)((s->lf & 15u) + 1u); kst[2] = (uint8_t)((s->rp & 3u) + 1u);
        kst[3] = sb.cur == T_CHORD ? s->lf >> 4 : s->rp >> 2 & 3u;
    }
}
static void step_put(void)
{
    if (sb.cur == T_DRUM)
        sa.pat[mt.pat].d[ui.lane][ui.hstep] = (uint8_t)(kst[0] | (kst[1] - 1u) << 2 | kst[2] << 4);
    else {
        Step *s = &sa.pat[mt.pat].s[sb.cur - 1][ui.hstep];
        s->note = kst[0];
        if (sb.cur == T_CHORD) { s->lf = (uint8_t)((kst[1] - 1u) | kst[3] << 4); s->rp = (uint8_t)((s->rp & 0xFCu) | (kst[2] - 1u)); }
        else { s->lf = (uint8_t)((s->lf & 0xF0u) | (kst[1] - 1u)); s->rp = (uint8_t)((s->rp & 0xF0u) | (kst[2] - 1u) | kst[3] << 2); }
        ui.last = *s;
    }
}
static const char *const DLV[4] = {"OFF", "SOFT", "NORMAL", "ACCENT"};
static void knobs(Knob k[4])
{
    uint8_t *p = sb.patch[sb.cur], *l = sb.lane[ui.lane];
    int dr = sb.cur == T_DRUM, pg = ui.page;
    if (pg == PG_SEQ && ui.hstep >= 0) {
        step_take();
        if (dr) {
            kset(k, "HIT", kst, 0, 3, K_LIST, DLV); kset(k + 1, "RATCHET", kst + 1, 1, 4, K_NUM, 0);
            kset(k + 2, "CHANCE", kst + 2, 0, 3, K_LIST, CHN); kset(k + 3, "-", kst + 3, 0, 0, K_NUM, 0);
        } else {
            kset(k, "NOTE", kst, 1, 127, K_LIST, 0); kset(k + 1, "LENGTH", kst + 1, 1, 16, K_NUM, 0); kset(k + 2, "RATCHET", kst + 2, 1, 4, K_NUM, 0);
            if (sb.cur == T_CHORD) kset(k + 3, "CHORD", kst + 3, 0, NFLAV - 1, K_LIST, FLAV_NAME); else kset(k + 3, "CHANCE", kst + 3, 0, 3, K_LIST, CHN);
        }
        return;
    }
    if (pg == PG_SHOW || (pg == PG_GLO && ui.sub == 2)) {
        kset(k, "SHIMMER", &sb.shimmer, 0, 127, K_PCT, 0); kset(k + 1, "SPACE", sb.fxk + 2, 0, 127, K_PCT, 0);
        kset(k + 2, "SHOW", &sb.show, 0, NSHOW, K_LIST, SHOW_NAME); kset(k + 3, "NEON", &sb.theme, 0, 7, K_LIST, THEME);
    } else if (pg == PG_FX && !ui.sub) {
        kset(k, "FILTER", sb.fxk, 0, 127, K_FILT, 0); kset(k + 1, "ECHO FB", sb.fxk + 1, 0, 127, K_PCT, 0);
        kset(k + 2, "SPACE", sb.fxk + 2, 0, 127, K_PCT, 0); kset(k + 3, "CRUSH", sb.fxk + 3, 0, 127, K_PCT, 0);
    } else if (pg == PG_FX) {
        kset(k, "ECHO", p + P_DLY, 0, 127, K_PCT, 0); kset(k + 1, "REVERB", p + P_REV, 0, 127, K_PCT, 0);
        kset(k + 2, "PUMP", p + P_PUMP, 0, 127, K_PCT, 0); kset(k + 3, "LEVEL", p + P_LVL, 0, 127, K_PCT, 0);
    } else if (pg == PG_GLO && ui.sub) {
        kset(k, "IN KEY", &sb.lock, 0, 1, K_LIST, ONOFF); kset(k + 1, "CLICK", &sb.metro, 0, 1, K_LIST, ONOFF);
        kset(k + 2, "MIDI OUT", &sb.midiout, 0, 1, K_LIST, ONOFF); kset(k + 3, "NEON", &sb.theme, 0, 7, K_LIST, THEME);
    } else if (pg == PG_GLO || pg == PG_SONG || pg == PG_SAVE) {
        kset(k, "TEMPO", &sb.bpm, 60, 200, K_NUM, 0); kset(k + 1, "SWING", &sb.swing, 0, 60, K_NUM, 0);
        kset(k + 2, "KEY", &sb.key, 0, 11, K_LIST, KEYN); kset(k + 3, "SCALE", &sb.scale, 0, NSCALE - 1, K_LIST, SCALE_NAME);
    } else if (pg == PG_SEQ) {
        kset(k, "TEMPO", &sb.bpm, 60, 200, K_NUM, 0); kset(k + 1, "SWING", &sb.swing, 0, 60, K_NUM, 0);
        kset(k + 2, "SHIFT", &shift_v, 0, 255, K_NUM, 0);
        if (dr) kset(k + 3, "LEVEL", l + L_LVL, 0, 127, K_PCT, 0); else kset(k + 3, "LEVEL", p + P_LVL, 0, 127, K_PCT, 0);
    } else if (dr && (pg == PG_HOME || ((pg == PG_EDIT) && ui.sub))) {
        kset(k, "KIT LVL", p + P_LVL, 0, 127, K_PCT, 0); kset(k + 1, "ECHO", p + P_DLY, 0, 127, K_PCT, 0);
        kset(k + 2, "REVERB", p + P_REV, 0, 127, K_PCT, 0); kset(k + 3, "SWING", &sb.swing, 0, 60, K_NUM, 0);
    } else if (dr) {
        kset(k, "TUNE", l + L_TUNE, 0, 127, K_BI, 0); kset(k + 1, "DECAY", l + L_DEC, 0, 127, K_BI, 0);
        kset(k + 2, "TONE", l + L_TONE, 0, 127, K_BI, 0); kset(k + 3, "LEVEL", l + L_LVL, 0, 127, K_PCT, 0);
    } else if (pg == PG_HOME) {
        kset(k, "CUTOFF", p + P_CUT, 0, 127, K_PCT, 0); kset(k + 1, "SHAPE", p + P_SHAPE, 0, 127, K_PCT, 0);
        kset(k + 2, "ECHO", p + P_DLY, 0, 127, K_PCT, 0); kset(k + 3, "REVERB", p + P_REV, 0, 127, K_PCT, 0);
    } else if (pg == PG_EDIT && !ui.sub) {
        kset(k, "SHAPE", p + P_SHAPE, 0, 127, K_PCT, 0); kset(k + 1, "COLOR", p + P_COLOR, 0, 127, K_PCT, 0);
        kset(k + 2, "DETUNE", p + P_DET, 0, 127, K_PCT, 0); kset(k + 3, "DRIVE", p + P_DRIVE, 0, 127, K_PCT, 0);
    } else if (pg == PG_EDIT) {
        kset(k, "SUB OSC", p + P_SUB, 0, 127, K_PCT, 0); kset(k + 1, "GLIDE", p + P_GLIDE, 0, 127, K_PCT, 0);
        kset(k + 2, "PAN", p + P_PAN, 0, 127, K_BI, 0); kset(k + 3, "LEVEL", p + P_LVL, 0, 127, K_PCT, 0);
    } else if (pg == PG_ENV && !ui.sub) {
        kset(k, "ATTACK", p + P_A, 0, 127, K_PCT, 0); kset(k + 1, "DECAY", p + P_D, 0, 127, K_PCT, 0);
        kset(k + 2, "SUSTAIN", p + P_S, 0, 127, K_PCT, 0); kset(k + 3, "RELEASE", p + P_R, 0, 127, K_PCT, 0);
    } else if (pg == PG_ENV) {
        kset(k, "CUTOFF", p + P_CUT, 0, 127, K_PCT, 0); kset(k + 1, "RESO", p + P_RES, 0, 127, K_PCT, 0);
        kset(k + 2, "FILT ENV", p + P_FENV, 0, 127, K_BI, 0); kset(k + 3, "PUMP", p + P_PUMP, 0, 127, K_PCT, 0);
    } else if (pg == PG_LFO) {
        kset(k, "RATE", p + P_LR, 0, NLRATE - 1, K_LIST, LRNAME); kset(k + 1, "DEPTH", p + P_LD, 0, 127, K_PCT, 0);
        kset(k + 2, "TARGET", p + P_LT, 0, 5, K_LIST, LDEST); kset(k + 3, "WAVE", p + P_LW, 0, 4, K_LIST, LWAVE);
    } else {
        kset(k, "MODE", p + P_ARP, 0, 5, K_LIST, ARPM); kset(k + 1, "RATE", p + P_ARPR, 0, NARPR - 1, K_LIST, ARPRN);
        kset(k + 2, "OCTAVES", p + P_ARPO, 0, 3, K_NUM, 0); kset(k + 3, "GATE", p + P_ARPG, 0, 127, K_PCT, 0);
    }
}
static void note_text(int rel, char *b)  /* a stored note's name */
{
    int n = clamp(rel - 64 + 48 + sb.key, 0, 127);
    b[0] = 0;
    scat(b, KEYN[n % 12]);
    itoa_(n / 12 - 1, b + (b[1] ? 2 : 1));
}
static void kval(const Knob *k, char *b)
{
    int v = *k->v;
    b[0] = 0;
    if (k->lab[0] == '-') return;
    if (k->kind == K_LIST) { if (k->list) scopy(b, k->list[v], 12); else note_text(v, b); }
    else if (k->kind == K_PCT) itoa_((v * 100 + 63) / 127, b);
    else if (k->kind == K_BI) { if (v > 64) *b++ = '+'; itoa_((v - 64) * 100 / 64, b); }
    else if (k->kind == K_FILT) { if (v > 66) scat(b, "HP "); else if (v < 62) scat(b, "LP "); else { scat(b, "OPEN"); return; } while (*b) b++; itoa_(v > 64 ? (v - 64) * 100 / 63 : (64 - v) * 100 / 64, b); }
    else if (k->v == &shift_v) scat(b, "<  >");
    else itoa_(k->v == sb.patch[sb.cur] + P_ARPO ? v + 1 : v, b);
}
static void shift_pat(int d)             /* the track's (or lane's) steps, round */
{
    Pattern *p = &sa.pat[mt.pat];
    int i;
    d = d > 0 ? 15 : 1;                  /* from: one before, or one after */
    if (sb.cur == T_DRUM) {
        uint8_t t[NSTEP];
        for (i = 0; i < NSTEP; i++) t[i] = p->d[ui.lane][(i + d) & 15];
        for (i = 0; i < NSTEP; i++) p->d[ui.lane][i] = t[i];
    } else {
        Step t[NSTEP];
        for (i = 0; i < NSTEP; i++) t[i] = p->s[sb.cur - 1][(i + d) & 15];
        for (i = 0; i < NSTEP; i++) p->s[sb.cur - 1][i] = t[i];
    }
}
static void turn(int i, int d)
{
    Knob k[4];
    int v;
    knobs(k);
    ui.touch_t[EN_K1 + i] = ui.now;
    if (k[i].lab[0] == '-') return;
    if (k[i].v == &shift_v) { shift_pat(d); touched(); return; }
    v = *k[i].v + d * k[i].step;
    v = clamp(v, k[i].lo, k[i].hi);
    if (k[i].kind == K_FILT && v > 61 && v < 67 && (d == 1 || d == -1)) v = d > 0 ? (v < 64 ? 64 : 67) : (v > 64 ? 64 : 61);
    *k[i].v = (uint8_t)v;
    if (ui.page == PG_SEQ && ui.hstep >= 0) { step_put(); ui.seen[ui.hstep] = 2; }
    if (k[i].v == &sb.theme) vg_palette(sb.theme, pal_be);
    if (k[i].v >= sb.patch[1] + 0 && ui.page == PG_ARP && i == 0) eng_alloff();
    touched();
    if (ann_on()) { char t[40], b[14]; kval(&k[i], b); t[0] = 0; scat(t, k[i].lab); scat(t, " "); scat(t, b); ann_say(t, 0, ANN_NOW); }
}

/* ------------------------------------------------------------- panel --- */
static void track_set(int t)
{
    sb.cur = (uint8_t)((t % NTRK + NTRK) % NTRK);
    ui.hstep = -1;
    ui.last.note = 0;
    say(TRK_NAME[sb.cur], sb.cur ? eng_preset_name(sb.patch[sb.cur][P_PRE]) : KIT_NAME[sb.kit]);
}
static void page_set(int p)
{
    if (p == PG_HOME && ui.page == PG_HOME) p = PG_SHOW;               /* HOME again: the show; and again: the next one */
    else if (p == PG_HOME && ui.page == PG_SHOW) { sb.show = (uint8_t)(sb.show >= NSHOW ? 0 : sb.show + 1); touched(); say("SHOW", SHOW_NAME[sb.show]); return; }
    if (ui.page == p) ui.sub = (uint8_t)((ui.sub + 1u) % (p == PG_GLO ? 3u : 2u)); else ui.sub = 0;
    if (p == PG_SEQ && ui.page == PG_SEQ) p = PG_SONG;
    else if (p == PG_SEQ && ui.page == PG_SONG) p = PG_SEQ;
    ui.page = (uint8_t)p;
    ui.hstep = -1;
    ui.arm_slot = 255;
    fx_held = 0;
    if (p == PG_SAVE) vault_read();
    if (ann_on()) ann_say(PG_NAME[p], 0, ANN_NOW);
}
static void mute(int t)
{
    uint8_t *m = t ? &sb.patch[t][P_MUTE] : &sb.patch[0][P_RSV];
    *m ^= 1u;
    touched();
    say(TRK_NAME[t], *m ? "MUTED" : "LIVE");
}
static int muted(int t) { return t ? sb.patch[t][P_MUTE] : sb.patch[0][P_RSV]; }
static void step_new(int s)              /* the note a fresh step gets: the one played or placed last */
{
    Step *q = &sa.pat[mt.pat].s[sb.cur - 1][s];
    if (!ui.last.note) {
        ui.last.note = (uint8_t)clamp(eng_deg_note(sb.cur, 0) - 48 - sb.key + 64, 1, 127);
        ui.last.vel = 100; ui.last.lf = (uint8_t)(sb.cur == T_CHORD ? 3 | ui.flav << 4 : 0); ui.last.rp = 0;
    }
    *q = ui.last;
}

/* white key w (0..15) or black key b (0..10) pressed */
static void key_down(uint32_t k, int w, int b, int vel)
{
    int t = sb.cur, note;
    ui.ka_kind[k] = 0;
    if (ui.btn >> B_SEL & 1u) {          /* SEL: white picks a track, black mutes it */
        ui.sel_used = 1;
        if (w >= 0 && w < NTRK) track_set(w);
        else if (b >= 0 && b < NTRK) mute(b);
        return;
    }
    switch (ui.page) {
    case PG_SEQ:
        if (w >= 0) {
            ui.hstep = (int8_t)w;
            if (t == T_DRUM) {
                uint8_t *d = &sa.pat[mt.pat].d[ui.lane][w];
                ui.seen[w] = *d ? 1 : 2;
                if (!*d) *d = 2;
            } else {
                ui.seen[w] = sa.pat[mt.pat].s[t - 1][w].note ? 1 : 2;
                if (ui.seen[w] == 2) step_new(w); else ui.last = sa.pat[mt.pat].s[t - 1][w];
            }
            ui.ka_kind[k] = 3; ui.ka_note[k] = (uint8_t)w;
            touched();
            return;
        }
        if (b >= 8) {
            if (b == 8) { copy_buf = sa.pat[mt.pat]; ui.copy_ok = 1; say("PATTERN", "COPIED"); }
            else if (b == 9) { if (ui.copy_ok) { undo_keep(); sa.pat[mt.pat] = copy_buf; touched(); say("PATTERN", "PASTED"); } else say("NOTHING", "COPIED YET"); }
            else { Pattern *p = &sa.pat[mt.pat]; uint32_t i; undo_keep(); for (i = 0; i < sizeof *p; i++) ((uint8_t *)p)[i] = 0; touched(); say("PATTERN", "CLEARED"); }
            return;
        }
        if (t == T_DRUM) { ui.lane = (uint8_t)b; eng_note(T_DRUM, b, vel, 0); return; }
        note = eng_deg_note(t, b);
        break;
    case PG_SONG:
        if (w >= 0 && w < 8) { eng_launch(w); if (mt.playing) sb.chain_on = 0; say("PATTERN", (const char[2]){(char)('A' + w), 0}); }
        else if (w >= 8) {
            if (sb.chain_len < NCHAIN) { sb.chain[sb.chain_len] = (uint8_t)(w - 8); sb.chain_len++; sb.chain_on = 1; touched(); }
            else say("CHAIN", "FULL");
        } else if (b == 0) { sb.chain_len = 0; sb.chain_on = 0; touched(); say("CHAIN", "CLEARED"); }
        else if (b == 1) { sb.chain_on ^= 1u; touched(); say("CHAIN", ONOFF[sb.chain_on & 1]); }
        else if (b == 2) { int i; undo_keep(); for (i = 0; i < NTRK; i++) eng_dice(mt.pat, i); touched(); say("ALL TRACKS", "DICED"); }
        return;
    case PG_FX:
        if (w >= 0) { w += ui.sub ? 16 : 0; fx_held |= 1u << w; ui.ka_kind[k] = 4; ui.ka_note[k] = (uint8_t)w; }
        else if (b < NTRK) mute(b);
        return;
    case PG_SAVE:
        if (w >= 0 && w < 8) {
            if (ui.arm_slot == w && ui.have[w]) {
                eng_play(0);
                if (song_load(w)) { eng_launch(0); vg_palette(sb.theme, pal_be); ui.undo_ok = 0; touched(); say("LOADED", sb.name); } else say("LOAD", "FAILED");
                ui.arm_slot = 255;
            } else { ui.slot = (uint8_t)w; ui.arm_slot = (uint8_t)w; }
        } else if (w >= 8 && w < 8 + NDEMO) { demo(w - 8); touched(); say("DEMO", sb.name); }
        else if (w == 15) { demo(-1); touched(); say("EMPTY", "SONG"); }
        return;
    default:
        if (t == T_DRUM) {
            if (w >= 0 && w < 8) { ui.lane = (uint8_t)w; eng_note(T_DRUM, w, vel, 0); }
            else if (w >= 8) { ui.lane = (uint8_t)(w - 8); eng_roll(w - 8, 1); ui.ka_kind[k] = 5; ui.ka_note[k] = (uint8_t)(w - 8); }
            else if (b < 8) { sb.patch[0][P_MUTE] ^= (uint8_t)(1u << b); touched(); say(LANE_NAME[b], sb.patch[0][P_MUTE] >> b & 1 ? "MUTED" : "LIVE"); }
            return;
        }
        if (t == T_CHORD) {
            if (b >= 0) { ui.flav = (uint8_t)b; say("CHORD", FLAV_NAME[b]); return; }
            note = eng_deg_note(t, w);
        } else if (sb.lock)
            note = w >= 0 ? eng_deg_note(t, w) : eng_deg_note(t, BK_AT[b]) + 12;
        else
            note = eng_deg_note(t, 0) - sb.key + 5 + (int)k;     /* chromatic: the first key is F */
    }
    note = clamp(note, 12, 120);
    ui.ka_kind[k] = 1; ui.ka_trk[k] = (uint8_t)t; ui.ka_note[k] = (uint8_t)note;
    ui.last.note = (uint8_t)clamp(note - 48 - sb.key + 64, 1, 127); ui.last.vel = (uint8_t)vel; ui.last.rp = 0;
    ui.last.lf = (uint8_t)(t == T_CHORD ? 3 | ui.flav << 4 : 0);
    eng_note(t, note, vel, ui.flav);
    if (mt.rec && mt.playing) touched();
}
static void key_up(uint32_t k)
{
    int n = ui.ka_note[k];
    switch (ui.ka_kind[k]) {
    case 1: eng_note(ui.ka_trk[k], n, 0, 0); break;
    case 3:
        if (ui.seen[n] == 1) {           /* tapped, not turned: the step goes */
            if (sb.cur == T_DRUM) sa.pat[mt.pat].d[ui.lane][n] = 0; else sa.pat[mt.pat].s[sb.cur - 1][n].note = 0;
            touched();
        }
        ui.seen[n] = 0;
        if (ui.hstep == n) ui.hstep = -1;
        break;
    case 4: fx_held &= ~(1u << n); break;
    case 5: eng_roll(n, 0); break;
    default: break;
    }
    ui.ka_kind[k] = 0;
}
static void button(int b)
{
    static const uint8_t PAGE[NB] = {PG_FX, 255, PG_ENV, PG_LFO, PG_EDIT, PG_GLO, PG_HOME, PG_SAVE, PG_ARP, PG_SEQ, 255, 255, 255, 255};
    int sel = ui.btn >> B_SEL & 1u;
    if (sel && b != B_SEL) {
        ui.sel_used = 1;
        if (b == B_PLAY) { undo_keep(); eng_dice(mt.pat, sb.cur); touched(); say(TRK_NAME[sb.cur], "DICED"); }
        else if (b == B_REC) {
            Pattern *p = &sa.pat[mt.pat];
            int i, l;
            undo_keep();
            for (i = 0; i < NSTEP; i++) { if (sb.cur) p->s[sb.cur - 1][i].note = 0; else for (l = 0; l < NLANE; l++) p->d[l][i] = 0; }
            touched(); say(TRK_NAME[sb.cur], "CLEARED");
        } else if (b == B_OCTDN) undo();
        else if (b == B_OCTUP) { sb.lock ^= 1u; touched(); say("KEYS", sb.lock ? "IN KEY" : "CHROMATIC"); }
        return;
    }
    if (b == B_SEL) { ui.sel_used = 0; return; }
    if (b == B_SAVE && ui.page == PG_SAVE) {
        if (mt.playing) { say("STOP FIRST", "THEN SAVE"); return; }
        sb.name[0] = sb.name[0] ? sb.name[0] : 'G';
        eng_alloff();
        if (song_save(ui.slot)) { vault_read(); say("SAVED IN", (const char[2]){(char)('1' + ui.slot), 0}); } else say("SAVE", "FAILED");
        ui.arm_slot = 255;
        return;
    }
    if (PAGE[b] != 255) { page_set(PAGE[b]); return; }
    if (b == B_PLAY) eng_play(!mt.playing);
    else if (b == B_REC) {
        if (!mt.rec) undo_keep();
        eng_rec(!mt.rec);
        say("RECORD", mt.rec ? "ARMED" : "OFF");
    } else if (sb.cur) {
        uint8_t *o = &sb.patch[sb.cur][P_OCT];
        char t[4];
        *o = (uint8_t)clamp(*o + (b == B_OCTUP ? 1 : -1), 0, 6);
        itoa_(*o - 3, t);
        touched(); say("OCTAVE", t);
    }
}
static void midi_in(void)
{
    static const int8_t GML[16] = {0, 0, 1, 2, 1, 5, 3, 5, 3, 5, 4, 5, 5, 7, 5, 7};      /* GM 35..50 */
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = pkt >> 8 & 0xF0u, ch = pkt >> 8 & 15u;
        int n = (int)(pkt >> 16 & 0x7Fu), v = (int)(pkt >> 24 & 0x7Fu), t = ch >= 1u && ch < NTRK ? (int)ch : sb.cur;
        if (st != 0x90u && st != 0x80u) continue;
        if (st == 0x80u) v = 0;
        if (ch == 9u || t == T_DRUM) { if (v) eng_note(T_DRUM, n >= 35 && n <= 50 ? GML[n - 35] : n % NLANE, v, 0x80); }
        else eng_note(t, clamp(n, 12, 120), v, ui.flav | 0x80);
    }
}
static uint32_t dark_activity;
static int dark_enc(int id)
{
    int value = plat_enc(id);
    if (value) dark_activity = ui.now;
    return value;
}
static void input(void)
{
    uint32_t keys, btn, k, ch, dk = 0, lk, lb, db, i;
    int e;
    ui.now = plat_ms();
    touch_poll();
    keys = touch_keys();
    btn = plat_buttons();
    if (keys || btn || ui.keys || ui.btn) dark_activity = ui.now;
    ch = btn & ~ui.btn;
    if ((ui.btn & ~btn) >> B_SEL & 1u && !ui.sel_used) track_set(sb.cur + 1);       /* SEL tapped: the next track */
    ui.btn = btn;
    for (k = 0; k < NB; k++) if (ch >> k & 1u) button((int)k);
    ch = keys ^ ui.keys;
    ui.keys = keys;
    if (ch)
        for (i = 0; i < 27u; i++) {
            k = i < 16u ? WK[i] : BK[i - 16u];
            if (!(ch >> k & 1u)) continue;
            if (keys >> k & 1u) key_down(k, i < 16u ? (int)i : -1, i < 16u ? -1 : (int)i - 16, touch_vel(k) ? touch_vel(k) : 100);
            else key_up(k);
        }
    midi_in();
    for (i = 0; i < 4u; i++) if ((e = dark_enc((int)(EN_K1 + i))) != 0) turn((int)i, e);
    if ((e = dark_enc(EN_SELECT)) != 0) {
        ui.steps_turn += e;
        if (ui.page == PG_SONG) { eng_launch(clamp(mt.pat + (e > 0 ? 1 : -1), 0, NPAT - 1)); if (mt.playing) sb.chain_on = 0; }
        else if (ui.page == PG_SAVE) { ui.slot = (uint8_t)clamp(ui.slot + (e > 0 ? 1 : -1), 0, 7); ui.arm_slot = 255; }
        else track_set(sb.cur + (e > 0 ? 1 : -1));
    }
    if ((e = dark_enc(EN_ALGO)) != 0) {
        e = e > 0 ? 1 : -1;
        if (sb.cur == T_DRUM) { ui.lane = (uint8_t)((ui.lane + NLANE + e) % NLANE); say("LANE", LANE_NAME[ui.lane]); }
        else { uint8_t *p = &sb.patch[sb.cur][P_ENG]; eng_alloff(); *p = (uint8_t)((*p + NENG + e) % NENG); touched(); say("ENGINE", ENG_NAME[*p]); }
    }
    if ((e = dark_enc(EN_PRESET)) != 0) {
        e = e > 0 ? 1 : -1;
        if (sb.cur == T_DRUM) { eng_kit(sb.kit + e); say("KIT", KIT_NAME[sb.kit]); }
        else { eng_preset(sb.cur, sb.patch[sb.cur][P_PRE] + e); say(TRK_NAME[sb.cur], eng_preset_name(sb.patch[sb.cur][P_PRE])); }
        touched();
    }
    /* lights */
    {
        static const uint8_t PB[NPG] = {B_HOME, B_EDIT, B_ENV, B_LFO, B_FX, B_GLO, B_ARP, B_SEQ, B_SEQ, B_SAVE, B_HOME};
        int beat = mt.playing && !((int)mt.pos & 3) && (mt.pos - (float)(int)mt.pos) < 0.7f;
        lb = btn | 1u << PB[ui.page];
        if (mt.playing) lb |= beat || !mt.rec ? LED_PLAY_GREEN : 0u;
        if (mt.rec) lb |= 1u << B_REC;
        if (sb.cur && sb.patch[sb.cur][P_ARP] && beat) lb |= 1u << B_ARP;
        db = ((1u << NB) - 1u) & ~lb;
        lk = keys;
        if (btn >> B_SEL & 1u) {
            for (i = 0; i < NTRK; i++) { if (i == sb.cur) lk |= 1u << WK[i]; else dk |= 1u << WK[i]; if (!muted((int)i)) dk |= 1u << BK[i]; }
        } else if (ui.page == PG_SEQ) {
            const Pattern *p = &sa.pat[mt.pat];
            for (i = 0; i < NSTEP; i++) {
                int on = sb.cur ? p->s[sb.cur - 1][i].note : p->d[ui.lane][i];
                int at = mt.playing && (int)mt.pos == (int)i;
                if (on ? !at : at) lk |= 1u << WK[i]; else if (!(i & 3u)) dk |= 1u << WK[i];
            }
            if (!sb.cur) lk |= 1u << BK[ui.lane];
        } else if (ui.page == PG_SONG) {
            lk |= 1u << WK[mt.pat];
            if (mt.next < NPAT && (ui.now >> 7 & 1u)) lk |= 1u << WK[mt.next];
            for (i = 0; i < 16u; i++) dk |= 1u << WK[i];
        } else if (ui.page == PG_FX) {
            for (i = 0; i < 16u; i++) dk |= 1u << WK[i];
            for (i = 0; i < NTRK; i++) if (!muted((int)i)) dk |= 1u << BK[i];
        } else if (ui.page == PG_SAVE) {
            for (i = 0; i < 8u; i++) if (ui.have[i]) dk |= 1u << WK[i];
            for (i = 8; i < 8u + NDEMO; i++) dk |= 1u << WK[i];
            lk |= 1u << WK[ui.slot];
        } else if (sb.cur == T_DRUM) {
            for (i = 0; i < 8u; i++) { if (mt.lane[i] > 0.5f) lk |= 1u << WK[i]; if (!(sb.patch[0][P_MUTE] >> i & 1u)) dk |= 1u << BK[i]; dk |= 1u << WK[8u + i]; }
        } else if (sb.lock || sb.cur == T_CHORD) {
            int n = sb.scale < 8 ? 7 : sb.scale == 9 ? 6 : 5;
            for (i = 0; i < 16u; i += (uint32_t)n) dk |= 1u << WK[i];              /* the roots */
            if (sb.cur == T_CHORD) lk |= 1u << BK[ui.flav];
        }
        plat_lights(lb, lk, db, dk & ~lk, 2);
        plat_play_red(0);
    }
}
void app_input_only(void) { input(); }

/* ------------------------------------------------------------ screens --- */
static float tm_, dt_;                   /* seconds, and the last frame's */
static float knob_sm[4];
static uint8_t ramp_(void) { return TRK_RAMP[sb.cur]; }

static void center(int y, const VFont *f, const char *s, uint8_t c) { vg_text(120 - vg_textw(f, s) / 2, y, f, s, c); }
static void hud_top(void)
{
    static const char HX[] = "0123456789ABCDEF";
    char t[16];
    int i, x, beat = mt.playing ? (int)mt.pos & 3 : 1;
    uint8_t r = ramp_();
    vg_fill(0, 0, 240, 21, 0);
    x = vg_text(6, 4, &F_B, PG_NAME[ui.page], COL(r, 27));
    if (ui.sub && ui.page != PG_HOME && ui.page < PG_SEQ && ui.page != PG_LFO && ui.page != PG_ARP) vg_text(x + 5, 6, &F_T, ui.sub == 2 ? "+3" : "+2", COL(R_ICE, 20));
    itoa_(sb.bpm, t);
    x = 234 - vg_textw(&F_B, t);
    vg_text(x, 4, &F_B, t, COL(beat ? R_ICE : R_YEL, beat ? 20 : 31));
    t[0] = (char)('A' + mt.pat); t[1] = 0;
    vg_text(x - 20, 4, &F_B, t, COL(R_MAG, 28));
    if (mt.rec) vg_fill(x - 36, 5, 10, 10, COL(R_RED, (ui.now >> 8 & 1u) ? 28 : 14));
    else if (mt.playing) for (i = 0; i < 6; i++) vg_fill(x - 36 + i, 4 + i, 1, 12 - 2 * i, COL(R_GRN, 26));
    else { vg_fill(x - 36, 5, 3, 10, COL(R_ICE, 12)); vg_fill(x - 30, 5, 3, 10, COL(R_ICE, 12)); }
    /* a rule with a notch that runs with the bar */
    vg_fill(0, 20, 240, 1, COL(r, 12));
    if (mt.playing) vg_fill((int)(mt.pos * 15.0f) - 10, 20, 20, 1, COL(R_ICE, 31));
    /* telemetry down the edges, for no reason but looks: it is the sound's own numbers */
    if (ui.page != PG_SEQ && ui.page != PG_SONG && ui.page != PG_SAVE)
        for (i = 0; i < 6; i++) {
            uint8_t v = (uint8_t)mt.scope[(i * 17 + (int)(ui.now >> 7)) & 127];
            t[0] = HX[v >> 4]; t[1] = HX[v & 15]; t[2] = 0;
            vg_text(3, 60 + i * 13, &F_T, t, COL(r, 8 + (int)(mt.master * 8.0f)));
            v = (uint8_t)(v * 7 + i * 31);
            t[0] = HX[v >> 4]; t[1] = HX[v & 15];
            vg_text(224, 60 + i * 13, &F_T, t, COL(r, 8 + (int)(mt.master * 8.0f)));
        }
}
static void hud_knobs(void)
{
    Knob k[4];
    char b[16];
    int i, j;
    knobs(k);
    vg_fill(0, 183, 240, 57, 0);
    vg_fill(0, 183, 240, 1, COL(ramp_(), 12));
    for (i = 0; i < 4; i++) {
        int x = 3 + i * 60, hot = ui.now - ui.touch_t[EN_K1 + i] < 500u && ui.touch_t[EN_K1 + i], bi = k[i].kind == K_BI || k[i].kind == K_FILT, n, mid;
        float f = k[i].hi > k[i].lo ? (float)(*k[i].v - k[i].lo) / (float)(k[i].hi - k[i].lo) : 0.0f;
        uint8_t r = ramp_();
        const VFont *vf = &F_S;
        knob_sm[i] += (f - knob_sm[i]) * 0.45f;
        vg_text(x + 1, 187, &F_T, k[i].lab, COL(R_ICE, hot ? 27 : 15));
        kval(&k[i], b);
        if (vg_textw(vf, b) > 56) vf = &F_T;
        vg_text(x + 1, vf == &F_S ? 201 : 203, vf, b, COL(hot ? R_ICE : r, hot ? 31 : 25));
        if (k[i].lab[0] == '-' || k[i].v == &shift_v) continue;
        n = (int)(knob_sm[i] * 18.0f + 0.5f); mid = 9;
        for (j = 0; j < 18; j++) {
            int on = bi ? (j < mid ? j >= n : j < n) : j < n, h = 6 + j * 12 / 18;
            vg_fill(x + 1 + j * 3, 236 - h, 2, h, COL(on ? r : R_ICE, on ? (hot ? 28 : 19 + (j == n - 1 ? 6 : 0)) : 3));
        }
    }
}
static void strip(void)                  /* sixteen steps and six meters above the knobs */
{
    int i;
    for (i = 0; i < NSTEP; i++) {
        int at = mt.playing && (int)mt.pos == i, on = sb.cur ? sa.pat[mt.pat].s[sb.cur - 1][i].note != 0 : sa.pat[mt.pat].d[ui.lane][i] != 0;
        vg_fill(3 + i * 15 - (i >> 2 ? 0 : 0), 177, 12, 4, at ? COL(R_ICE, 31) : on ? COL(ramp_(), 24) : COL(R_ICE, i & 3 ? 3 : 7));
    }
}
static void meters(void)
{
    int t, j;
    for (t = 0; t < NTRK; t++) {
        int x = 5 + t * 39, n = (int)(mt.lvl[t] * 17.0f), cur = t == sb.cur;
        vg_fill(x, 156, 37, 18, 0);
        vg_frame(x, 156, 37, 18, COL(TRK_RAMP[t], cur ? 28 : 8));
        vg_text(x + 4, 160, &F_T, TRK_2[t], COL(muted(t) ? R_ICE : TRK_RAMP[t], muted(t) ? 6 : cur ? 31 : 19));
        for (j = 0; j < 5; j++) vg_fill(x + 21 + j * 3, 170 - 3 * j, 2, 2 + 3 * j, COL(TRK_RAMP[t], n > j * 3 ? 26 : 4));
    }
}

static void scene_home(void)
{
    static float ph;
    float lv[6], hy = 104.0f, a = tm_ * 0.11f;
    int i, nr = 0;
    float rate = mt.playing ? (float)sb.bpm / 60.0f : 0.7f;
    for (i = 0; i < 6; i++) lv[i] = mt.playing || mt.voices ? mt.lvl[i] : 0.16f + 0.13f * fm_sin_turns(tm_ * 0.3f + 0.17f * (float)i);
    ph += dt_ * rate;
    if (ph >= 1.0f) { ph -= (float)(int)ph; nr = 1; }
    vg_clip(21, 104);
    sc_stars(dt_, 0.15f + 0.8f * mt.master * mt.master, ramp_());
    sc_sun(38.0f + 8.0f * mt.kick, hy);
    sc_city(mt.scope, 104, R_VIO, mt.master);
    vg_clip(21, 183);
    sc_terrain(ph, nr, lv, hy, R_CYAN, mt.kick);
    {                                    /* what the engine started since the last picture */
        static uint32_t seen[NTRK], kicks;
        for (i = 0; i < NTRK; i++) if (mt.hits[i] != seen[i]) { seen[i] = mt.hits[i]; sc_comet(i, TRK_RAMP[i]); }
        if (mt.kicks != kicks) { kicks = mt.kicks; sc_shock(); }
    }
    sc_events(dt_, hy);
    vg_clip(21, 104);
    sc_nebula(tm_, 3.4f + 3.0f * mt.master, R_VIO, R_MAG);
    vg_clip(21, 160);
    sc_solid(sb.cur ? sb.patch[sb.cur][P_ENG] % 3 : 0, a * 1.6f, a + 0.1f, 120.0f, 68.0f, 21.0f + 15.0f * mt.lvl[sb.cur], 255, 0.9f * mt.lvl[sb.cur] * mt.lvl[sb.cur], mt.lvl[sb.cur]);
    sc_orb(3 + (sb.patch[sb.cur][P_ENG] & 1), a, a * 0.7f + 0.1f, 120.0f, 68.0f, 52.0f + 26.0f * mt.lvl[sb.cur], ramp_(), 14 + (int)(12.0f * mt.lvl[sb.cur]));
    vg_clip(0, VH);
    vg_fill(0, 153, 240, 30, 0);
    meters();
    vg_text(6, 26, &F_S, TRK_NAME[sb.cur], COL(ramp_(), 24));
    { const char *n = sb.cur ? eng_preset_name(sb.patch[sb.cur][P_PRE]) : KIT_NAME[sb.kit]; vg_text(234 - vg_textw(&F_S, n), 26, &F_S, n, COL(R_ICE, 24)); }
}
static void scene_edit(void)
{
    const uint8_t *p = sb.patch[sb.cur];
    float l = mt.lvl[sb.cur];
    vg_clip(21, 176);
    sc_stars(dt_, 0.1f + 0.3f * l, ramp_());
    sc_ring(mt.scope, 120.0f, 98.0f, 58.0f, 34.0f, COL(ramp_(), 20));
    if (sb.cur) sc_solid(p[P_ENG] % 3, tm_ * (0.06f + 0.002f * (float)p[P_COLOR]), tm_ * 0.05f, 120.0f, 98.0f, 20.0f + 0.12f * (float)p[P_SHAPE] + 14.0f * l, 255, 0.6f * l, l);
    if (sb.cur) sc_orb(p[P_ENG], tm_ * (0.08f + 0.002f * (float)p[P_COLOR]), tm_ * 0.07f + 0.004f * (float)p[P_SHAPE], 120.0f, 98.0f, 66.0f + 24.0f * l, ramp_(), 14 + (int)(12.0f * l));
    vg_clip(0, VH);
    if (sb.cur) {
        { int w = vg_textw(&F_B, ENG_NAME[p[P_ENG]]), w2 = vg_textw(&F_S, eng_preset_name(p[P_PRE])); vg_fill(116 - w / 2, 23, w + 8, 18, 0); vg_fill(116 - w2 / 2, 156, w2 + 8, 17, 0); }
        center(26, &F_B, ENG_NAME[p[P_ENG]], COL(ramp_(), 28));
        center(158, &F_S, eng_preset_name(p[P_PRE]), COL(R_ICE, 22));
    } else {
        int i;
        center(26, &F_B, KIT_NAME[sb.kit], COL(R_ORG, 28));
        for (i = 0; i < NLANE; i++) {
            int x = 20 + (i & 3) * 52, y = 60 + (i >> 2) * 46, on = i == ui.lane, m = sb.patch[0][P_MUTE] >> i & 1;
            vg_fill(x, y, 46, 38, COL(R_ORG, (int)(mt.lane[i] * 14.0f)));
            vg_frame(x, y, 46, 38, COL(on ? R_ICE : R_ORG, on ? 28 : 10));
            vg_text(x + 23 - vg_textw(&F_T, LANE_NAME[i]) / 2, y + 14, &F_T, LANE_NAME[i], COL(m ? R_ICE : R_ORG, m ? 6 : 26));
        }
    }
}
static void scene_env(void)
{
    const uint8_t *p = sb.patch[sb.cur];
    vg_clip(21, 176);
    sc_stars(dt_, 0.1f, ramp_());
    if (!ui.sub) {
        float x0 = 14.0f, w[4], y0 = 160.0f, h = 118.0f, s = (float)p[P_S] / 127.0f, x, lx, ly;
        int i;
        s *= s;
        w[0] = 4.0f + (float)p[P_A] * 0.42f; w[1] = 6.0f + (float)p[P_D] * 0.42f; w[3] = 6.0f + (float)p[P_R] * 0.42f; w[2] = 212.0f - w[0] - w[1] - w[3];
        for (i = 0; i < 8; i++) vg_add(14, 42 + i * 17, 212, 1, COL(R_ICE, 1));
        vg_line(x0, y0, x0 + w[0], y0 - h, COL(ramp_(), 28));
        x = x0 + w[0]; lx = x; ly = y0 - h;
        for (i = 1; i <= 12; i++) { float u = (float)i / 12.0f, e = s + (1.0f - s) * fm_expf(-3.5f * u), xx = x + w[1] * u, yy = y0 - h * e; vg_line(lx, ly, xx, yy, COL(ramp_(), 28)); lx = xx; ly = yy; }
        vg_line(lx, ly, lx + w[2], ly, COL(ramp_(), 22)); lx += w[2]; x = lx; s = (y0 - ly) / h;
        for (i = 1; i <= 12; i++) { float u = (float)i / 12.0f, xx = x + w[3] * u, yy = y0 - h * s * fm_expf(-4.0f * u); vg_line(lx, ly, xx, yy, COL(ramp_(), 28)); lx = xx; ly = yy; }
        { float g = x0 + 212.0f * (tm_ * 0.4f - fm_floorf(tm_ * 0.4f)); vg_line(g, 42.0f, g, 160.0f, COL(R_MAG, 6 + (int)(16.0f * mt.lvl[sb.cur]))); }
    } else {                             /* the filter's curve */
        float fc = 14.0f + 212.0f * (float)p[P_CUT] / 127.0f, q = (float)p[P_RES] / 127.0f, lx = 14.0f, ly = 90.0f;
        int i;
        for (i = 1; i <= 42; i++) {
            float xx = 14.0f + (float)i * 5.0f, d = (xx - fc) * 0.06f, y = 90.0f;
            y -= 52.0f * q * fm_expf(-d * d * 2.0f);
            if (d > 0.0f) y += 26.0f * d;
            if (y > 172.0f) y = 172.0f;
            vg_line(lx, ly, xx, y, COL(ramp_(), 28));
            if (!(i & 1)) vg_line(xx, y, xx, 172.0f, COL(R_VIO, 5));
            lx = xx; ly = y;
        }
    }
    vg_clip(0, VH);
    vg_text(6, 26, &F_S, TRK_NAME[sb.cur], COL(ramp_(), 24));
}
static void scene_lfo(void)
{
    const uint8_t *p = sb.patch[sb.cur];
    float lx = 0.0f, ly = 98.0f, d = (float)p[P_LD] / 127.0f;
    int i;
    vg_clip(21, 176);
    sc_tunnel(tm_ * 0.6f, 0.05f, 120.0f, 98.0f, R_VIO, 0.0f);
    for (i = 0; i <= 80; i++) {
        float x = (float)i * 3.0f, u = x / 120.0f + tm_ * 0.5f, f = u - fm_floorf(u), v;
        switch (p[P_LW]) {
        case 0: v = fm_sin_turns(f); break;
        case 1: v = 1.0f - 4.0f * fm_fabsf(f - 0.5f); break;
        case 2: v = 1.0f - 2.0f * f; break;
        case 3: v = f < 0.5f ? 1.0f : -1.0f; break;
        default: { uint32_t h = (uint32_t)(u * 6.0f) * 2654435761u; v = (float)(h >> 24) / 127.5f - 1.0f; }
        }
        v = 98.0f - (8.0f + 52.0f * d) * v;
        if (i) vg_line(lx, ly, x, v, COL(ramp_(), 28));
        lx = x; ly = v;
    }
    vg_clip(0, VH);
    vg_text(6, 26, &F_S, TRK_NAME[sb.cur], COL(ramp_(), 24));
    vg_text(234 - vg_textw(&F_S, LDEST[p[P_LT]]), 26, &F_S, LDEST[p[P_LT]], COL(R_ICE, 24));
}
static void scene_fx(void)
{
    static float tt;
    int i;
    uint32_t fx = fx_held;
    tt += dt_ * (0.8f + 5.0f * mt.master * mt.master + (fx ? 4.0f : 0.0f));
    if (tt > 4096.0f) tt -= 4096.0f;
    vg_clip(21, 176);
    sc_tunnel(tt, 0.05f + (fx ? 0.12f : 0.0f), 120.0f, 98.0f, fx ? R_MAG : R_CYAN, mt.kick);
    vg_clip(0, VH);
    if (ui.sub) sc_solid(2, tt * 0.05f, tt * 0.037f, 120.0f, 98.0f, 34.0f + 30.0f * mt.kick, 255, mt.kick, mt.kick);
    for (i = 0; i < 16; i++) {
        int bk = ui.sub ? 16 : 0, x = 8 + (i & 3) * 57, y = 28 + (i >> 2) * 36, on = fx >> (i + bk) & 1u, w = vg_textw(&F_T, FX_NAME[i + bk]);
        static const uint8_t RR[8] = {R_CYAN, R_VIO, R_ORG, R_MAG, R_GRN, R_YEL, R_RED, R_CYAN};
        uint8_t r = RR[(i >> 2) + bk / 4];
        vg_fill(x + 1, y + 1, 51, 28, on ? COL(r, 20) : 0);
        vg_frame(x, y, 53, 30, COL(r, on ? 31 : 13));
        vg_text(x + 27 - w / 2, y + 10, &F_T, FX_NAME[i + bk], on ? COL(R_ICE, 31) : COL(r, 24));
    }
}
static void scene_glo(void)
{
    char t[24];
    int i;
    float b = mt.playing ? mt.pos * (1.0f / 16.0f) : tm_ * 0.05f;
    vg_clip(21, 176);
    sc_orb(4, tm_ * 0.05f, tm_ * 0.037f, 120.0f, 98.0f, 92.0f + 10.0f * mt.kick, R_VIO, 13);
    sc_ring(mt.scope, 120.0f, 98.0f, 66.0f, 16.0f, COL(R_CYAN, 18));
    vg_line(120.0f, 98.0f, 120.0f + 72.0f * fm_sin_turns(b), 98.0f - 72.0f * fm_sin_turns(b + 0.25f), COL(R_MAG, 26));
    for (i = 0; i < 16; i++) { float a = (float)i / 16.0f; vg_line(120.0f + 74.0f * fm_sin_turns(a), 98.0f - 74.0f * fm_sin_turns(a + 0.25f), 120.0f + 78.0f * fm_sin_turns(a), 98.0f - 78.0f * fm_sin_turns(a + 0.25f), COL(R_ICE, 14)); }
    vg_clip(0, VH);
    itoa_(sb.bpm, t);
    vg_fill(78, 82, 84, 34, 0);
    center(87, &F_L, t, COL(R_ICE, 28));
    t[0] = 0; scat(t, KEYN[sb.key]); scat(t, " "); scat(t, SCALE_NAME[sb.scale]);
    { int w = vg_textw(&F_S, t); vg_fill(118 - w / 2, 157, w + 4, 17, 0); } center(159, &F_S, t, COL(R_CYAN, 26));
    { int v = plat_battery(); t[0] = 0; scat(t, "CPU "); itoa_((int)plat_cpu_pct(), t + 4); scat(t, "%"); vg_text(6, 26, &F_T, t, COL(R_ICE, 16));
      t[0] = 0; scat(t, v == 4 ? "USB" : "BATT "); if (v >= 0 && v < 4) itoa_(v * 33 + 1, t + 5); vg_text(234 - vg_textw(&F_T, t), 26, &F_T, t, COL(R_ICE, 16)); }
}
static void scene_arp(void)
{
    const uint8_t *p = sb.patch[sb.cur];
    int i, n = 8 * (p[P_ARPO] + 1);
    float a = tm_ * 0.05f;
    vg_clip(21, 176);
    sc_stars(dt_, 0.4f * mt.lvl[sb.cur], ramp_());
    for (i = 0; i < n; i++) {            /* an orbit of notes, one lit at a time */
        float u = (float)i / (float)n, q = 26.0f + 42.0f * u, x = 120.0f + q * fm_sin_turns(a + u * (float)(p[P_ARPO] + 1)), y = 98.0f - q * fm_sin_turns(a + 0.25f + u * (float)(p[P_ARPO] + 1));
        int on = p[P_ARP] && (int)(mt.playing ? mt.pos * 2.0f : tm_ * 8.0f) % n == i;
        vg_add((int)x - 2, (int)y - 2, 5, 5, COL(on ? R_ICE : ramp_(), on ? 31 : p[P_ARP] ? 12 : 5));
        if (on) vg_line(120.0f, 98.0f, x, y, COL(ramp_(), 26));
    }
    sc_ring(mt.scope, 120.0f, 98.0f, 14.0f, 14.0f, COL(ramp_(), 18));
    vg_clip(0, VH);
    vg_text(6, 26, &F_S, TRK_NAME[sb.cur], COL(ramp_(), 24));
    vg_text(234 - vg_textw(&F_S, ARPM[p[P_ARP]]), 26, &F_S, ARPM[p[P_ARP]], COL(R_ICE, 24));
}
static void scene_seq(void)
{
    const Pattern *p = &sa.pat[mt.pat];
    int i, l, at = mt.playing ? (int)mt.pos : -1;
    vg_fill(0, 21, 240, 156, 0);
    if (sb.cur == T_DRUM) {
        for (l = 0; l < NLANE; l++) {
            int y = 26 + l * 18, cur = l == ui.lane, m = sb.patch[0][P_MUTE] >> l & 1;
            vg_text(2, y + 3, &F_T, LANE_NAME[l], COL(cur ? R_ICE : R_ORG, m ? 6 : cur ? 30 : 14 + (int)(mt.lane[l] * 16.0f)));
            for (i = 0; i < NSTEP; i++) {
                uint32_t d = p->d[l][i], r = (d >> 2 & 3u) + 1u, j;
                int x = 43 + i * 12 + (i >> 2), lv = d & 3u ? 9 + 6 * (int)(d & 3u) : i & 3 ? 2 : 4;
                if (i == at) lv = lv + 6 > 31 ? 31 : lv + 6;
                if (i == at && (d & 3u)) lv = 31;
                for (j = 0; j < r; j++) vg_fill(x + (int)(j * 11u / r), y, (int)(11u / r) - 1, 14, COL(d & 3u ? (d >> 4 & 3u ? R_MAG : cur ? R_YEL : R_ORG) : R_ICE, lv));
                if (cur && ui.hstep == i) vg_frame(x - 1, y - 1, 12, 16, COL(R_ICE, 31));
            }
        }
    } else {
        int lo = 127, hi = 0;
        uint8_t rr = ramp_();
        for (i = 0; i < NSTEP; i++) { int n = p->s[sb.cur - 1][i].note; if (n) { if (n < lo) lo = n; if (n > hi) hi = n; } }
        if (hi < lo) lo = hi = 64;
        while (hi - lo < 16) { hi++; if (hi - lo < 16) lo--; }
        for (i = 0; i < NSTEP; i++) {
            int x = 8 + i * 14;
            vg_fill(x, 26, 13, 128, i == at ? COL(R_ICE, 6) : i & 3 ? 0 : COL(rr, 2));
            vg_fill(x, 26, 1, 128, COL(R_ICE, i & 3 ? 2 : 6));
        }
        for (i = 0; i < NSTEP; i++) {
            const Step *s = &p->s[sb.cur - 1][i];
            int x = 8 + i * 14, y, w = 14 * ((s->lf & 15) + 1) - 2, r = (s->rp & 3) + 1, j;
            if (!s->note) continue;
            if (x + w > 232) w = 232 - x;
            y = 146 - (s->note - lo) * 120 / (hi - lo);
            if (sb.cur == T_CHORD) for (j = 1; j < 4; j++) vg_fill(x, y - j * 7, w, 3, COL(rr, 12));
            for (j = 0; j < r; j++) vg_fill(x + j * 12 / r, y, r > 1 ? 12 / r - 1 : w, 6, COL(i == at ? R_ICE : rr, i == at ? 31 : 16 + (s->vel >> 4)));
            if (s->rp & 16) vg_line((float)x - 8.0f, (float)y + 8.0f, (float)x, (float)y + 3.0f, COL(R_YEL, 24));
        }
        for (i = 0; i < NSTEP; i++) {
            int x = 8 + i * 14, on = p->s[sb.cur - 1][i].note != 0;
            vg_fill(x, 158, 12, 12, COL(on ? rr : R_ICE, i == at ? 31 : on ? 22 : i & 3 ? 3 : 7));
            if (ui.hstep == i) vg_frame(x - 1, 157, 14, 14, COL(R_ICE, 31));
        }
    }
}
static void scene_song(void)
{
    int i, l, s;
    char t[4] = {0, 0, 0, 0};
    vg_clip(21, 183);
    sc_stars(dt_, 0.2f + mt.master, R_VIO);
    vg_clip(0, VH);
    for (i = 0; i < NPAT; i++) {
        const Pattern *p = &sa.pat[i];
        int x = 6 + (i & 3) * 58, y = 27 + (i >> 2) * 55, cur = i == mt.pat, nx = i == mt.next && (ui.now >> 7 & 1u);
        vg_fill(x, y, 54, 50, cur ? COL(R_CYAN, 3) : 0);
        vg_frame(x, y, 54, 50, COL(cur ? R_CYAN : nx ? R_YEL : R_VIO, cur || nx ? 30 : 12));
        t[0] = (char)('A' + i);
        vg_text(x + 5, y + 4, &F_B, t, COL(cur ? R_ICE : R_VIO, cur ? 31 : 24));
        for (s = 0; s < NSTEP; s++) {
            for (l = 0; l < 4; l++) if (p->d[l][s] & 3) vg_fill(x + 4 + s * 3, y + 21 + l * 3, 2, 2, COL(R_ORG, 22));
            for (l = 0; l < NTRK - 1; l++) if (p->s[l][s].note) vg_fill(x + 4 + s * 3, y + 34 + l * 3, 2, 2, COL(TRK_RAMP[l + 1], 22));
            if (cur && mt.playing && (int)mt.pos == s) vg_fill(x + 4 + s * 3, y + 20, 2, 28, COL(R_ICE, 26));
        }
    }
    vg_fill(0, 138, 240, 38, 0);
    vg_text(6, 140, &F_T, sb.chain_on ? "CHAIN ON" : "CHAIN OFF", COL(sb.chain_on ? R_GRN : R_ICE, 20));
    for (i = 0; i < NCHAIN; i++) {
        int x = 6 + i * 14, on = i < sb.chain_len, at = sb.chain_on && mt.playing && i == mt.chain_pos;
        vg_frame(x, 154, 13, 18, COL(at ? R_ICE : on ? R_GRN : R_ICE, at ? 31 : on ? 16 : 4));
        if (on) { t[0] = (char)('A' + sb.chain[i]); vg_text(x + 7 - vg_textw(&F_T, t) / 2, 158, &F_T, t, COL(at ? R_ICE : R_GRN, at ? 31 : 24)); }
    }
}
static void scene_save(void)
{
    int i;
    char t[16];
    vg_clip(21, 183);
    sc_stars(dt_, 0.1f, R_GRN);
    vg_clip(0, VH);
    for (i = 0; i < 8; i++) {
        int x = 6 + (i & 1) * 116, y = 26 + (i >> 1) * 28, cur = i == ui.slot;
        vg_fill(x, y, 112, 25, cur ? COL(R_GRN, 4) : 0);
        vg_frame(x, y, 112, 25, COL(R_GRN, cur ? 30 : 9));
        itoa_(i + 1, t);
        vg_text(x + 5, y + 6, &F_B, t, COL(R_GRN, cur ? 31 : 18));
        vg_text(x + 24, y + 8, &F_T, ui.have[i] ? ui.names[i] : "- EMPTY -", COL(R_ICE, ui.have[i] ? 26 : 8));
    }
    vg_fill(0, 139, 240, 44, 0);
    center(142, &F_T, ui.arm_slot < 8 && ui.have[ui.arm_slot] ? "PRESS THE SAME KEY AGAIN TO LOAD" : "SAVE STORES HERE - KEYS 1-8 PICK A SLOT", COL(R_YEL, 24));
    center(155, &F_T, "KEYS 9-14 DEMOS - KEY 16 EMPTY SONG", COL(R_ICE, 15));
    t[0] = 0; scat(t, sb.name);
    center(168, &F_T, t, COL(R_GRN, 26));
}
static void overlay(void)
{
    if (ui.btn >> B_SEL & 1u) {          /* SEL held: what it does with the others */
        static const char *const L[7][2] = {{"WHITE 1-6", "PICK TRACK"}, {"BLACK 1-6", "MUTE TRACK"}, {"PLAY", "DICE TRACK"}, {"REC", "CLEAR TRACK"},
                                            {"OCT -", "UNDO"}, {"OCT +", "KEY LOCK"}, {"TAP SEL", "NEXT TRACK"}};
        int i;
        vg_fill(16, 28, 208, 144, 0);
        vg_frame(16, 28, 208, 144, COL(R_CYAN, 26));
        for (i = 0; i < 7; i++) { vg_text(28, 36 + i * 19, &F_S, L[i][0], COL(R_MAG, 26)); vg_text(122, 36 + i * 19, &F_S, L[i][1], COL(R_ICE, 26)); }
    } else if (ui.msg_t && ui.now - ui.msg_t < 900u && ui.now - ui.boot_t > 2600u) {
        int w0 = vg_textw(&F_B, ui.msg[1]), w = w0 > 150 ? w0 : 150, a = ui.now - ui.msg_t < 80u ? 31 : 27;
        const VFont *f = w0 > 224 ? &F_S : &F_B;
        if (f == &F_S) w = 224;
        w += 16;
        vg_fill(120 - w / 2, 76, w, 46, 0);
        vg_fill(120 - w / 2, 76, w, 1, COL(ramp_(), 31)); vg_fill(120 - w / 2, 121, w, 1, COL(ramp_(), 31));
        center(83, &F_T, ui.msg[0], COL(ramp_(), 24));
        center(99, f, ui.msg[1], COL(R_ICE, a));
    }
}
static void scene_boot(uint32_t e)
{
    int l = e < 500u ? (int)e / 17 : e > 2200u ? (int)(2600u - e) / 14 : 29;
    vg_clip(0, VH);
    sc_tunnel((float)e * 0.004f, 0.10f, 120.0f, 120.0f, R_CYAN, 0.3f);
    if (l > 0) {
        vg_fill(0, 98, 240, 46, 0);
        vg_fill(0, 97, 240, 1, COL(R_MAG, l)); vg_fill(0, 144, 240, 1, COL(R_MAG, l));
        center(103, &F_L, "AFTERDARK", COL(R_ICE, l));
        center(131, &F_T, "PRESS PLAY", COL(R_MAG, l));
    }
}

/* MIND MELT feeds on the last picture; the others start from a clean or a trailing one */
static int show_is(void) { return sb.show ? sb.show - 1 : mt.playing ? (int)(mt.bar >> 2) % NSHOW : (int)(tm_ * 0.0833f) % NSHOW; }
static int show_fade(void) { int n = show_is(); return n == 5 ? 4 : n == 0 ? 4 : n == 6 ? 2 : 3; }
/* HOME again: the whole screen, no numbers. A turned knob shows its line for a moment */
static void dark_draw(int n, const float *levels)
{
    static int quality, cool;
    uint32_t begin = plat_ms();
    dark_stage(n, tm_ * 0.85f, levels, quality);
    uint32_t cost = plat_ms() - begin;
    if (cost > 14u) { if (quality) quality--; cool=0; }
    else if (cost < 7u && ++cool >= 60) { if (quality < 2) quality++; cool=0; }
    else if (cost >= 7u) cool=0;
}
static void scene_show(void)
{
    static float st, ph, xf;
    static int is = -1;
    static uint32_t kicks;
    float lv[6], en = mt.master;
    int i, n = show_is(), nr = 0;
    uint32_t hot = 0;
    for (i = 0; i < 6; i++) lv[i] = mt.playing || mt.voices ? mt.lvl[i] : 0.25f + 0.2f * fm_sin_turns(tm_ * 0.2f + 0.17f * (float)i);
    if (n != is) { is = n; xf = 1.0f; }
    st += dt_ * (0.5f + 1.1f * en + (fx_held ? 1.5f : 0.0f));
    if (st > 2000.0f) st -= 2000.0f;
    ph += dt_ * (mt.playing ? (float)sb.bpm / 60.0f : 0.8f);
    if (ph >= 1.0f) { ph -= (float)(int)ph; nr = 1; }
    if (mt.kicks != kicks) kicks = mt.kicks;
    vg_clip(0, VH);
    if (n >= 11) dark_draw(n-11,lv);
    else switch (n) {
    case 0: sh_wormhole(st, 0.8f, mt.scope, mt.kick); sc_solid(2, st * 0.2f, st * 0.13f, 120.0f, 120.0f, 14.0f + 20.0f * mt.kick, 255, mt.kick, 1.0f); break;
    case 1: sc_nebula(tm_, 3.2f + 2.0f * en, R_VIO, R_MAG); sc_stars(dt_, 0.2f, R_CYAN); sh_planet(st, mt.kick, en); break;
    case 2: sc_nebula(tm_ * 2.0f, 4.0f + 3.0f * en, R_CYAN, R_VIO); sc_stars(dt_, 0.2f + en, R_MAG); sh_crystal(st, mt.kick, lv, (int)(mt.bar >> 1)); break;
    case 3: sc_nebula(tm_ * 2.0f, 4.0f, R_MAG, R_VIO); sc_stars(dt_, 0.1f, R_VIO); sh_city(ph, nr, lv, mt.kick, 0.35f * fm_sin_turns(st * 0.05f)); break;
    case 4: sc_nebula(tm_, 2.8f, R_VIO, R_RED); sc_stars(dt_, 0.05f, R_ORG); sh_hole(st, mt.kick, en); break;
    case 5: sh_melt(st, mt.scope, mt.kick, lv); break;
    case 6: sc_nebula(tm_, 3.6f, R_VIO, R_CYAN); sc_stars(dt_, 0.1f, R_VIO); sh_galaxy(st, mt.kick, lv); break;
    case 7: sc_nebula(tm_ * 3.0f, 4.0f + 4.0f * mt.kick, R_VIO, R_CYAN); sh_cubes(st, mt.scope, mt.kick); break;
    default: sh_hyperspace(n-8,st,mt.kick,lv,sb.patch[sb.cur][P_SHAPE]/127.0f,sb.patch[sb.cur][P_COLOR]/127.0f); break;
    }
    if (xf > 0.05f) { vg_flash(xf * 0.8f); xf -= dt_ * 3.0f; }
    for (i = 0; i < 4; i++) if (ui.touch_t[EN_K1 + i] && ui.now - ui.touch_t[EN_K1 + i] < 1200u) hot = 1;
    if (hot) hud_knobs();
}
/* the phosphor to the panel, ten rows at a time; the panel is read meanwhile so the keys stay quick */
static void present(void)
{
    static const uint8_t MULTI = 24;
    uint32_t b, y, x, wi = 0, gl = mt.fx_now && ui.now - ui.boot_t > 2600u;
    static uint32_t seed = 99u;
    uint32_t flow = (uint32_t)(tm_ * 5.0f), shake = ui.boom > 0.05f ? (uint32_t)(ui.boom * 7.0f) + 1u : 0u;
    for (b = 0; b < MULTI; b++) {
        uint16_t *d = band[wi];
        uint32_t pi = (b + flow) & 31u;
        const uint16_t *pal = pal_be[pi < 16u ? pi : 31u - pi];
        int off = 0;
        if (gl) { seed = seed * 1664525u + 1013904223u; if ((seed >> 28) < 4u) off = (int)(seed >> 20 & 31u) - 16; }
        if (shake) off = (int)((flow * 7u + b) % (2u * shake)) - (int)shake;
        for (y = 0; y < 10u; y++) {
            const uint8_t *s = vfb + (b * 10u + y) * VW;
            if (!off || (b > 17u && ui.page != PG_SHOW)) for (x = 0; x < VW; x += 4u) { d[0] = pal[s[x]]; d[1] = pal[s[x + 1u]]; d[2] = pal[s[x + 2u]]; d[3] = pal[s[x + 3u]]; d += 4; }
            else for (x = 0; x < VW; x++) *d++ = pal[s[(uint32_t)((int)x + VW + off) % VW]];       /* a live effect tears the picture */
        }
        lcd_blit(0, b * 10u, VW, 10u, band[wi]);
        wi ^= 1u;
        if ((b & 7u) == 7u) input();
    }
}

void app_frame(void)
{
    static uint32_t last;
    static uint8_t demo_tick;
    uint32_t now = plat_ms(), e;
    float d = (float)(now - last) * 0.001f;
    input();
    if (!last || d > 0.2f) d = 0.03f;
    last = now;
    dt_ = d;
    tm_ += d;
    if (tm_ > 2000.0f) tm_ -= 2000.0f;
    (void)demo_tick;
    e = now - ui.boot_t;
    vg_clip(0, VH);
    vg_fade(ui.page == PG_SHOW ? show_fade() : ui.page == PG_FX || ui.page == PG_LFO ? 2 : ui.page == PG_HOME ? 3 : 1, 0, VH);
    if (mt.playing || mt.voices || mt.master > 0.01f || fx_held) dark_activity = ui.now;
    if ((uint32_t)(ui.now-dark_activity) >= 30000u) {
        const float quiet[6] = {0};
        dark_draw(5, quiet);
    } else if (e < 2600u && !ui.keys && !ui.btn && !mt.playing && ui.boot_t) {
        scene_boot(e);
    } else {
        if (e < 2600u) ui.boot_t = now - 2600u;
        if (ui.page != PG_HOME && ui.page != PG_SEQ && ui.page != PG_SHOW) {
            vg_clip(21, 183);
            sc_nebula(tm_, 3.2f + 2.0f * mt.master, ramp_(), R_VIO);
            vg_clip(0, VH);
        }
        switch (ui.page) {
        case PG_HOME: scene_home(); break;
        case PG_EDIT: scene_edit(); break;
        case PG_ENV: if (sb.cur) scene_env(); else scene_edit(); break;
        case PG_LFO: if (sb.cur) scene_lfo(); else scene_edit(); break;
        case PG_ARP: if (sb.cur) scene_arp(); else scene_edit(); break;
        case PG_FX: scene_fx(); break;
        case PG_SHOW: scene_show(); break;
        case PG_GLO: scene_glo(); break;
        case PG_SEQ: scene_seq(); break;
        case PG_SONG: scene_song(); break;
        default: scene_save(); break;
        }
        input();
        if (ui.page != PG_SHOW) {
            if (ui.page != PG_SONG && ui.page != PG_SAVE) strip();
            hud_top();
            hud_knobs();
        }
        {                                /* NOVA lets go: a flash, and the screen shakes */
            static uint32_t nova;
            if (mt.nova != nova) { nova = mt.nova; ui.boom = 1.0f; }
            if (ui.boom > 0.03f) { vg_flash(ui.boom); ui.boom -= dt_ * 1.4f; if (ui.boom < 0.0f) ui.boom = 0.0f; }
        }
        overlay();
    }
    present();
    ann_tick(now);
    if (ann_on() && ann_where()) ann_say(PG_NAME[ui.page], 0, ANN_NOW);
    /* what you were doing is kept: stopped, silent and untouched for four seconds, it is written to the autosave */
    if (ui.dirty && !mt.playing && !mt.voices && !ui.keys && now - ui.dirty_t > 4000u) {
        ui.dirty = 0;
        song_save(SLOT_AUTO);
    }
}

/* ---------------------------------------------------------- contract --- */
void app_init(void)
{
    eng_init();
    eng_demo(6);
    song_load(SLOT_AUTO);
    ui.hstep = -1;
    ui.arm_slot = 255;
    ui.lane = 0;
}
void app_ui_init(void)
{
    touch_on(1);
    vg_palette(sb.theme, pal_be);
    lcd_fill(0, 0, 240, 240, C_BLACK);
    dark_activity = plat_ms();
    ui.boot_t = dark_activity | 1u;
}
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12) { eng_render(lr, n, (float)master_q12 * (8300000.0f / 4096.0f)); }
void app_overload(void) { eng_shed(); }
void app_panic(void) { eng_play(0); eng_alloff(); fx_held = 0; }
void eng_midi_out(uint32_t pkt) { plat_midi_send(pkt, TO_USB); }

#ifdef PLAT_HOST
int app_expect(const char *w, int *g)
{
    int n = 0, i, t;
    if (!strcmp(w, "page")) *g = ui.page;
    else if (!strcmp(w, "track")) *g = sb.cur;
    else if (!strcmp(w, "playing")) *g = mt.playing;
    else if (!strcmp(w, "rec")) *g = mt.rec;
    else if (!strcmp(w, "pat")) *g = mt.pat;
    else if (!strcmp(w, "bpm")) *g = sb.bpm;
    else if (!strcmp(w, "voices")) *g = mt.voices;
    else if (!strcmp(w, "dirty")) *g = ui.dirty;
    else if (!strcmp(w, "kit")) *g = sb.kit;
    else if (!strcmp(w, "lane")) *g = ui.lane;
    else if (!strcmp(w, "flav")) *g = ui.flav;
    else if (!strcmp(w, "preset")) *g = sb.patch[sb.cur][P_PRE];
    else if (!strcmp(w, "chain")) *g = sb.chain_len;
    else if (!strcmp(w, "cutoff")) *g = sb.patch[sb.cur][P_CUT];
    else if (!strcmp(w, "steps")) { for (i = 0; i < NSTEP; i++) n += sb.cur ? sa.pat[mt.pat].s[sb.cur - 1][i].note != 0 : sa.pat[mt.pat].d[ui.lane][i] != 0; *g = n; }
    else if (!strcmp(w, "allsteps")) { for (i = 0; i < NSTEP; i++) { for (t = 0; t < NLANE; t++) n += sa.pat[mt.pat].d[t][i] != 0; for (t = 0; t < NTRK - 1; t++) n += sa.pat[mt.pat].s[t][i].note != 0; } *g = n; }
    else if (!strncmp(w, "note", 4)) *g = sb.cur ? sa.pat[mt.pat].s[sb.cur - 1][atoi(w + 4) & 15].note : 0;
    else if (!strncmp(w, "len", 3)) *g = sb.cur ? (sa.pat[mt.pat].s[sb.cur - 1][atoi(w + 3) & 15].lf & 15) + 1 : 0;
    else if (!strncmp(w, "hit", 3)) *g = sa.pat[mt.pat].d[ui.lane][atoi(w + 3) & 15];
    else return 0;
    return 1;
}
#endif
