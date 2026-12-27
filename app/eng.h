/* SPDX-License-Identifier: MIT
 * VOLTGRID: the engine's interface (eng.c): song data, sounds, sequencer, live effects. */
#pragma once
#include <stdint.h>

#define SRATE 44100.0f
#define CH 32                    /* frames per control chunk: 0.73 ms */
enum { T_DRUM, T_SUB, T_BASS, T_CHORD, T_LEAD, T_COSMOS, NTRK };
#define NLANE 8
#define NPAT 8
#define NSTEP 16
#define NCHAIN 16
#define NFLAV 11
#define NVOICE 12

/* a synth track's sound, one byte each; the first P_NSOUND come from a preset */
enum { P_ENG, P_SHAPE, P_COLOR, P_DET, P_SUB, P_CUT, P_RES, P_FENV, P_DRIVE, P_A, P_D, P_S, P_R, P_GLIDE,
       P_LR, P_LD, P_LT, P_LW, P_DLY, P_REV, P_LVL, P_PAN, P_PUMP, P_NSOUND,
       P_OCT = P_NSOUND, P_ARP, P_ARPR, P_ARPO, P_ARPG, P_PRE, P_MUTE, P_RSV, P_N };
enum { L_TUNE, L_DEC, L_TONE, L_LVL, L_N };

typedef struct {
    uint8_t note;                /* 0 empty, else 64 + semitones from the key's root (C3 + key) */
    uint8_t vel;                 /* 1..127 */
    uint8_t lf;                  /* low nibble: length - 1 in steps; high: chord flavour */
    uint8_t rp;                  /* bits 0-1 ratchet - 1, bits 2-3 chance (0 100 %, 1 75, 2 50, 3 25), bit 4 slide */
} Step;
typedef struct {
    Step s[NTRK - 1][NSTEP];
    uint8_t d[NLANE][NSTEP];     /* bits 0-1 level (0 off, 1 soft, 2 normal, 3 accent), 2-3 ratchet - 1, 4-5 chance */
} Pattern;
#define SONG_MAGIC_A 0x31415656u /* "VVA1" */
#define SONG_MAGIC_B 0x31425656u
typedef struct { uint32_t magic; Pattern pat[NPAT]; } SongA;
typedef struct {
    uint32_t magic;
    uint8_t bpm, swing, key, scale, lock, chain_len, chain_on, kit;
    uint8_t chain[NCHAIN];
    uint8_t patch[NTRK][P_N];
    uint8_t lane[NLANE][L_N];
    uint8_t fxk[4];              /* master knobs: filter (64 open), feedback, reverb size, crush */
    uint8_t theme, metro, midiout, cur;
    char name[12];
    uint8_t shimmer, show;       /* 1.1: were padding, 0 in a 1.0 song, so its songs load */
} SongB;
extern SongA sa;
extern SongB sb;

/* live effects, one bit a white key */
enum { FX_ST8, FX_ST16, FX_ST32, FX_ST64, FX_TAPE, FX_REV, FX_LP, FX_HP, FX_CRUSH, FX_GATE, FX_ECHO, FX_WARP,
       FX_RISE, FX_DROP, FX_OCT, FX_MAYHEM,
       /* bank two */ FX_PHASE, FX_ROBOT, FX_FREEZE, FX_SHIM, FX_UP, FX_FIFTH, FX_SCRATCH, FX_SHUF, FX_GLITCH, FX_HOLE, FX_COMB,
       FX_DOPP, FX_PUMP, FX_SIREN, FX_RAY, FX_NOVA, NFX };

/* what the screen reads (written by the audio interrupt) */
typedef struct {
    float lvl[NTRK];             /* level per track, 0..1, falling */
    float kick, master;          /* kick flash and master level */
    float lane[NLANE];
    float pos;                   /* step + phase, 0..16 */
    int8_t scope[128];
    uint8_t playing, rec, pat, next, chain_pos, voices, fx_now;
    uint32_t bar, hits[NTRK], kicks, nova;
} Meter;
extern volatile Meter mt;
extern volatile uint32_t fx_held;

/* from the main loop */
void eng_init(void);
void eng_play(int on);
void eng_rec(int on);
void eng_launch(int pat);        /* now when stopped, at the bar when playing */
void eng_note(int trk, int note, int vel, int flav);   /* vel 0: off; drum: note = lane; note is MIDI */
void eng_roll(int lane, int on);
void eng_alloff(void);
void eng_render(int32_t *lr, uint32_t n, float gain);
void eng_shed(void);
void eng_midi_out(uint32_t pkt); /* the app's: called from the render */

/* music theory and content */
int eng_deg_note(int trk, int deg);        /* scale degree of the track's own range -> MIDI note */
int eng_snap(int note);
int eng_chord(int root, int flav, uint8_t out[4]);
void eng_preset(int trk, int n);
void eng_kit(int n);
void eng_dice(int pat, int trk);
void eng_demo(int n);
void eng_blank(void);
uint32_t eng_rand(void);
int eng_song_ok(void);
#define NENG 22
#define NPRESET 128
#define NKIT 10
#define NSCALE 11
#define NDEMO 7
extern const char *const ENG_NAME[NENG], *const KIT_NAME[NKIT], *const SCALE_NAME[NSCALE], *const DEMO_NAME[NDEMO];
extern const char *const FLAV_NAME[NFLAV], *const LANE_NAME[NLANE];
extern const uint8_t TRK_PRESET0[NTRK];
const char *eng_preset_name(int n);
#define NLRATE 14
#define NARPR 6
_Static_assert(sizeof(SongB) == 268, "a song keeps its size");
