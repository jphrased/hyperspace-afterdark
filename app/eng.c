/* SPDX-License-Identifier: MIT
 * VOLTGRID: the sound engine. Twenty-two synth engines on twelve voices, eight drum lanes, a tempo delay, a reverb,
 * thirty-two live effects, the step sequencer and the arpeggiators. Runs in the audio interrupt, 32 frames at a time. */
#include "eng.h"
#include "plat.h"
#include "fastmath.h"

SongA sa;
SongB sb;
volatile Meter mt;
volatile uint32_t fx_held;

/* ------------------------------------------------------------- helpers --- */
static uint32_t rng = 0x1234567u, rng_ui = 0x9E3779B9u;
static inline uint32_t xr(uint32_t *s) { uint32_t x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *s = x; }
static inline float nz(void) { return (float)(int32_t)xr(&rng) * 4.6566e-10f; }     /* -1..1 */
uint32_t eng_rand(void) { return xr(&rng_ui) >> 8; }

/* sine of a phase in turns, 0..1 */
static inline float osc_sin(float p)
{
    float x = p - 0.5f, y = x * (8.0f - 16.0f * fm_fabsf(x));    /* parabola: -sin(2 pi p) shifted */
    return -(0.775f * y + 0.225f * y * fm_fabsf(y));
}
static inline float wrap1(float p) { return p - (float)(int32_t)p; }                /* p >= 0 */
static inline float blep(float t, float dt, float idt)
{
    if (t < dt) { t *= idt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) * idt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
static inline float soft(float x)
{
    float x2;
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
static inline float sat16(float x) { return x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x; }
static float note_hz(float n) { return 440.0f * fm_exp2f((n - 69.0f) * (1.0f / 12.0f)); }
static float ptime(int p) { return 0.0012f * fm_exp2f((float)p * 0.1f); }           /* 1.2 ms .. 8 s */

/* ------------------------------------------------------------- theory --- */
const char *const SCALE_NAME[NSCALE] = {"MINOR", "MAJOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYD", "HARM MIN",
                                        "PHRYG DOM", "MIN PENTA", "BLUES", "HIRAJOSHI"};
static const uint8_t SCALE_N[NSCALE] = {7, 7, 7, 7, 7, 7, 7, 7, 5, 6, 5};
static const uint8_t SCALE[NSCALE][7] = {
    {0, 2, 3, 5, 7, 8, 10}, {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 9, 10}, {0, 1, 3, 5, 7, 8, 10},
    {0, 2, 4, 6, 7, 9, 11}, {0, 2, 4, 5, 7, 9, 10}, {0, 2, 3, 5, 7, 8, 11}, {0, 1, 4, 5, 7, 8, 10},
    {0, 3, 5, 7, 10, 0, 0}, {0, 3, 5, 6, 7, 10, 0}, {0, 2, 3, 7, 8, 0, 0}};
const char *const FLAV_NAME[NFLAV] = {"TRIAD", "7TH", "9TH", "SUS2", "SUS4", "6TH", "POWER", "OPEN", "CLUSTER",
                                      "QUARTAL", "COSMIC"};
static const int8_t FLAV[NFLAV][4] = {{0, 2, 4, 7}, {0, 2, 4, 6}, {0, 2, 6, 8}, {0, 1, 4, 7}, {0, 3, 4, 7}, {0, 2, 4, 5},
                                      {0, 4, 7, 11}, {0, 4, 9, 14}, {0, 1, 2, 4}, {0, 3, 6, 9}, {0, 4, 8, 13}};
static const int8_t TRK_BASE[NTRK] = {0, -24, -12, 0, 12, 12};
static int root_note(void) { return 48 + sb.key; }

static int deg_semi(int deg)
{
    int n = SCALE_N[sb.scale], o = 0;
    while (deg < 0) { deg += n; o -= 12; }
    while (deg >= n) { deg -= n; o += 12; }
    return o + SCALE[sb.scale][deg];
}
int eng_deg_note(int trk, int deg)
{
    return root_note() + TRK_BASE[trk] + 12 * ((int)sb.patch[trk][P_OCT] - 3) + deg_semi(deg);
}
/* the degree at or just under a note */
static int note_deg(int note)
{
    int n = SCALE_N[sb.scale], rel = note - root_note() + 120, o = rel / 12 - 10, s = rel % 12, d = 0, i;
    for (i = 0; i < n; i++)
        if (SCALE[sb.scale][i] <= s)
            d = i;
    return o * n + d;
}
int eng_snap(int note) { return sb.lock ? root_note() + deg_semi(note_deg(note)) : note; }
int eng_chord(int root, int flav, uint8_t out[4])
{
    int d = note_deg(root), i, n = 4;
    for (i = 0; i < n; i++)
        out[i] = (uint8_t)clamp(root_note() + deg_semi(d + FLAV[flav][i]), 12, 120);
    return n;
}

/* ------------------------------------------------------------- sounds --- */
const char *const ENG_NAME[NENG] = {"LASER SAW", "PULSAR", "HYPERNOVA", "ION FM", "WARPFOLD", "PLASMA SYNC", "CYBORG",
                                    "8-BIT", "STRINGER", "XENO", "SOLAR WIND", "HOLOGLASS", "QUAKE 808",
                                    "ANDROMEDA", "STARDUST", "WARP DRIVE", "TESLA COIL", "ESCHER", "TERRAIN", "NEXUS PM", "PRISM FOLD", "GHOST GRAIN"};
enum { E_SAW, E_PULSE, E_SUPER, E_FM, E_FOLD, E_SYNC, E_VOX, E_BIT, E_PLUCK, E_XENO, E_WIND, E_GLASS, E_808,
       E_SWARM, E_DUST, E_PD, E_TESLA, E_SHEP, E_TERR, E_NEXUS, E_PRISM, E_GHOST };
const uint8_t TRK_PRESET0[NTRK] = {0, 0, 8, 16, 24, 32};
typedef struct { const char *name; uint8_t p[P_NSOUND]; } Preset;
static const Preset PRE[NPRESET] = {
/*                  ENG     SHP COL DET SUB CUT RES FEN DRV  A   D   S   R  GLD LR  LD  LT LW DLY REV LVL PAN PMP */
/* SUB */
{"QUAKE",         {E_808,    60, 40,  0,  0,127,  0, 64, 30,  0, 92,  0, 50, 40, 6,  0, 0, 0,  0,  0,110, 64,  0}},
{"DISTORTION BAY",{E_808,    80, 60,  0,  0,127,  0, 64,100,  0, 96,  0, 46, 48, 6,  0, 0, 0,  0,  4, 96, 64,  0}},
{"SHORT FUSE",    {E_808,    90, 80,  0,  0,127,  0, 64, 50,  0, 72,  0, 40, 20, 6,  0, 0, 0,  0,  0,110, 64,  0}},
{"DARK MATTER",   {E_FOLD,   30, 20, 10, 60, 60, 20, 74, 40,  2, 92, 90, 50, 44, 6,  0, 0, 0,  0,  0,104, 64, 60}},
{"SUBSPACE",      {E_FM,     20,  0,  4, 90, 58, 10, 70, 20,  4, 90,110, 48, 30, 6,  0, 0, 0,  0,  0,106, 64, 70}},
{"WOBBLE CORE",   {E_SYNC,   50, 40, 14, 80, 48, 70, 64, 50,  2, 90,120, 40, 20, 8, 90, 0, 0,  0,  0, 96, 64, 30}},
{"REACTOR HUM",   {E_SAW,     0, 30, 22,100, 40, 40, 80, 60,  6, 96,100, 56, 40, 4, 30, 0, 1,  0, 10, 96, 64, 60}},
{"FLOOR BREACH",  {E_808,   127,127,  0,  0,127,  0, 64,127,  0, 88,  0, 40, 60, 6,  0, 0, 0,  0,  0, 84, 64,  0}},
/* BASS */
{"ACID COMET",    {E_SAW,     0,  0,  0,  0, 44,104,104, 60,  0, 66, 20, 34, 40, 6,  0, 0, 0, 20,  0, 92, 64, 30}},
{"PULSE DRIVE",   {E_PULSE,  40, 30, 12, 60, 58, 40, 92, 30,  0, 72, 60, 36, 10, 6,  0, 0, 0,  0,  0, 96, 64, 50}},
{"NEURO GRID",    {E_SYNC,   70, 20, 10, 40, 60, 60, 80, 80,  0, 80, 90, 30, 24, 8, 70, 2, 0,  0,  6, 88, 64, 40}},
{"METAL SPINE",   {E_FM,     70, 24,  6, 40, 80, 10, 80, 40,  0, 70, 30, 34, 12, 6,  0, 0, 0,  8,  0, 94, 64, 40}},
{"RUBBER ORBIT",  {E_FOLD,   60, 60,  4, 30, 60, 30, 96, 20,  0, 64, 20, 40, 30, 6,  0, 0, 0, 12,  0,100, 64, 40}},
{"CYBER GROWL",   {E_VOX,    40, 30, 10, 60, 92, 10, 64, 70,  2, 80,110, 36, 20, 8,100, 2, 0,  0,  0, 92, 64, 40}},
{"8-BIT BASS",    {E_BIT,    30, 10,  0, 30,110,  0, 64,  0,  0, 74, 60, 24,  0, 6,  0, 0, 0,  0,  0, 90, 64, 40}},
{"HYPER LOW",     {E_SUPER,   0,  0, 40, 80, 62, 20, 86, 30,  0, 80, 90, 40, 10, 6,  0, 0, 0,  0,  6, 90, 64, 70}},
/* CHORD */
{"NEON SKYLINE",  {E_SUPER,   0,  0, 50,  0, 76, 14, 78,  0, 14, 90, 90, 80,  0, 4, 16, 0, 0, 30, 60, 74, 64, 90}},
{"GLASS CITY",    {E_GLASS,  50, 40, 10,  0,120,  0, 64,  0,  2, 92, 30, 86,  0, 5,  0, 0, 0, 50, 70, 84, 64, 40}},
{"HOVER PAD",     {E_PULSE,  50, 70, 26,  0, 62, 20, 70,  0, 70, 96,110, 96,  0, 2, 40, 2, 0, 24, 84, 76, 64, 90}},
{"RAVE SIGNAL",   {E_SAW,     0, 60, 30, 20, 84, 30, 90, 20,  0, 70, 20, 44,  0, 6,  0, 0, 0, 50, 40, 80, 64, 30}},
{"ION CHOIR",     {E_VOX,    60, 60, 14,  0,110,  0, 64,  0, 54, 92,110, 90,  0, 3, 50, 2, 0, 20, 90, 78, 64, 80}},
{"DX CONSTELLAT", {E_FM,     44, 40,  6,  0,120,  0, 64,  0,  0, 90, 30, 80,  0, 5,  0, 0, 0, 34, 50, 84, 64, 40}},
{"STARFIELD KEYS",{E_PLUCK,  90, 70,  8,  0,124,  0, 64,  0,  0,100, 90, 80,  0, 5,  0, 0, 0, 50, 60, 90, 64, 20}},
{"GATED NEBULA",  {E_SUPER,   0,  0, 70, 20, 92, 20, 70, 10,  4, 90,110, 50,  0, 10,127,3, 3, 20, 50, 74, 64, 60}},
/* LEAD */
{"LASER LEAD",    {E_SAW,     0, 70, 18, 20, 88, 24, 84, 20,  2, 80, 90, 56, 30, 8, 14, 1, 0, 54, 40, 80, 64, 30}},
{"PLASMA SCREAM", {E_SYNC,   60, 50,  6,  0,104, 20, 74, 50,  2, 84,100, 50, 40, 6, 60, 2, 0, 50, 36, 72, 64, 30}},
{"HOLO PLUCK",    {E_PLUCK, 100, 90,  6,  0,124,  0, 64,  0,  0, 96, 80, 70,  0, 6,  0, 0, 0, 64, 50, 96, 64, 10}},
{"CYBORG SPEAK",  {E_VOX,    20, 64,  8,  0,120,  0, 64, 20,  4, 90,110, 50, 50, 7,110, 2, 4, 44, 40, 84, 64, 20}},
{"ARCADE HERO",   {E_BIT,    64, 20,  0,  0,127,  0, 64,  0,  0, 80, 80, 36,  0, 12, 10, 1, 0, 50, 24, 74, 64, 10}},
{"FM LIGHTNING",  {E_FM,    100, 50, 10,  0,120,  0, 64, 20,  0, 78, 40, 60, 10, 6,  0, 0, 0, 60, 50, 80, 64, 10}},
{"CHROME WHISTLE",{E_FOLD,   10, 10,  4,  0,100, 10, 64,  0, 20, 90,110, 60, 60, 8, 12, 1, 0, 50, 70, 84, 64, 20}},
{"HYPERSPACE",    {E_SUPER,   0,  0, 80, 30,100, 10, 74, 20,  4, 84,100, 64, 10, 6,  0, 0, 0, 60, 60, 74, 64, 40}},
/* COSMOS */
{"XENOMORPHIC",   {E_XENO,   60, 60, 20,  0,120, 10, 64, 10, 10, 96, 90, 90, 30, 6, 70, 2, 4, 70, 80, 72, 64, 10}},
{"SOLAR FLARE",   {E_WIND,   90, 40,  0,  0,127, 10, 64, 20, 60,100, 90,100,  0, 4, 60, 0, 0, 40, 90, 84, 64, 30}},
{"DATA STREAM",   {E_BIT,    90,100, 10,  0,120, 40, 64, 10,  0, 60, 40, 40,  0,10,127, 1, 4, 80, 40, 64, 64, 10}},
{"TRACTOR BEAM",  {E_SYNC,   20, 90, 20,  0, 70, 90, 64, 40, 50, 96,110, 96, 70, 3,127, 2, 1, 60, 80, 62, 64, 20}},
{"MOON TEMPLE",   {E_GLASS,  90, 90, 20,  0,127,  0, 64,  0,  0,104, 20,108,  0, 5,  0, 0, 0, 80,100, 84, 64, 10}},
{"ROBOT ARGUMENT",{E_VOX,    64,110, 10,  0,124,  0, 64, 60,  0, 80,100, 30, 10,10,127, 2, 4, 50, 30, 76, 64, 10}},
{"GRAVITY WELL",  {E_FM,     90, 90, 30, 20, 90, 30, 64, 30, 80,104,100,104, 90, 2, 80, 1, 2, 60, 90, 62, 64, 30}},
{"BROKEN SATELLIT",{E_XENO, 110,120, 40,  0,100, 60, 90, 40,  0, 74, 30, 60,  0,11,127, 5, 4, 90, 60, 66, 64, 10}},
/* 1.1: ANDROMEDA, a swarm that flies together as the note starts */
{"DEEP SPACE",    {E_SWARM, 110, 40, 20, 40, 92, 10, 64,  0, 60,108,110,104,  0, 2,  0, 0, 0, 30, 90, 80, 64, 40}},
{"STAR SWARM",    {E_SWARM,  40, 90, 40,  0,104, 10, 64,  0, 20, 90,110, 80,  0, 4, 30, 0, 0, 60, 70, 78, 64, 30}},
{"FLEET ARRIVAL", {E_SWARM, 127, 10,  0, 60,110, 20, 64, 30,  4,100,100, 96,  0, 4,  0, 0, 0, 50, 90, 76, 64, 40}},
{"HIVE BASS",     {E_SWARM,  20, 30, 20, 70, 62, 30, 90, 60,  0, 70, 90, 34,  0, 6,  0, 0, 0,  0, 10, 92, 64, 50}},
/* STARDUST, sparks in tuned resonators */
{"COMET TAIL",    {E_DUST,   70, 60,  0,  0,127,  0, 64,  0, 10,100, 90,100,  0, 4,  0, 0, 0, 80,100, 96, 64, 10}},
{"GEIGER RAIN",   {E_DUST,   20, 90,  0,  0,127,  0, 64,  0,  0, 96, 90, 90,  0, 5, 60, 5, 4, 90, 80,104, 64, 10}},
{"ICE CAVERN",    {E_DUST,  100, 30,  0, 30,127,  0, 64,  0, 50,104,110,108,  0, 3, 40, 5, 0, 40,120, 90, 64, 20}},
{"METEOR HARP",   {E_DUST,  127, 10,  0,  0,127,  0, 64,  0,  0, 80, 10, 90,  0, 5,  0, 0, 0, 70, 80,104, 64, 10}},
/* WARP DRIVE, resonant phase distortion */
{"WARP LEAD",     {E_PD,     70, 40, 10,  0,120,  0, 64, 10,  0, 82, 80, 60, 30, 6, 40, 2, 0, 54, 44, 86, 64, 20}},
{"ION THRUSTER",  {E_PD,     50, 90, 14, 60, 90, 10, 64, 50,  0, 74, 70, 36, 20, 8, 80, 2, 2,  0,  8, 92, 64, 40}},
{"TIME CRYSTAL",  {E_PD,    100, 20,  8,  0,127,  0, 64,  0,  0, 90, 20, 90,  0, 5,  0, 0, 0, 70, 80, 88, 64, 20}},
{"AIRLOCK",       {E_PD,    127, 60, 30,  0,100, 40, 90, 20, 40,100, 60, 96, 60, 2, 90, 2, 1, 60, 90, 74, 64, 20}},
/* TESLA COIL, feedback on the edge of noise */
{"HIGH VOLTAGE",  {E_TESLA,  70, 40,  0,  0,110, 10, 64, 20,  0, 84, 90, 50, 20, 8, 60, 2, 4, 50, 40, 78, 64, 20}},
{"ARC REACTOR",   {E_TESLA,  50, 90,  0, 70, 70, 40, 80, 70,  0, 80, 90, 40, 20, 8, 90, 2, 0,  0, 10, 88, 64, 40}},
{"SHORT CIRCUIT", {E_TESLA, 110,110,  0,  0,120, 20, 64, 30,  0, 60, 30, 40,  0,11,127, 2, 4, 80, 40, 70, 64, 10}},
{"PLASMA PURR",   {E_TESLA,  34, 20,  0, 50, 84, 10, 64, 10, 20, 90,110, 70, 30, 4, 40, 2, 0, 20, 50, 84, 64, 40}},
/* ESCHER, the staircase that climbs for ever */
{"ENDLESS RISE",  {E_SHEP,   80,100,  0,  0,127,  0, 64,  0, 30,100,120,100,  0, 4,  0, 0, 0, 50, 90, 84, 64, 20}},
{"ENDLESS FALL",  {E_SHEP,   80, 10,  0,  0,127,  0, 64,  0, 30,100,120,100,  0, 4,  0, 0, 0, 50, 90, 84, 64, 20}},
{"SPIRAL STAIR",  {E_SHEP,  120,110,  0,  0,120,  0, 64, 30,  4, 90, 90, 80,  0, 8, 90, 3, 3, 60, 60, 84, 64, 20}},
{"HALO ORGAN",    {E_SHEP,    0, 64,  0,  0,127,  0, 64, 10,  6, 90,120, 70,  0, 5, 20, 3, 0, 30, 80, 84, 64, 50}},
/* TERRAIN, an orbit over a landscape of waves */
{"MOON BUGGY",    {E_TERR,   60, 50,  8, 60, 80, 20, 80, 30,  0, 70, 50, 34, 20, 6, 30, 2, 0,  0,  6, 92, 64, 40}},
{"CRATER BELL",   {E_TERR,   90, 90,  0,  0,127,  0, 64,  0,  0, 94, 10, 96,  0, 5,  0, 0, 0, 60, 90, 84, 64, 10}},
{"DUNE SINGER",   {E_TERR,   40, 70, 10,  0,110, 10, 64,  0, 40, 90,110, 90, 40, 3, 90, 5, 0, 50, 90, 80, 64, 30}},
{"SINGULARITY",   {E_TERR,  127,127, 20, 80, 90, 50, 64, 60, 30,100,100,100, 70, 2,127, 2, 1, 60, 90, 66, 64, 20}},
/* HYPERSPACE expansion: 12 new patches, 3 actual oscillator paths */
{"NEXUS BASS", {E_NEXUS, 75, 35, 15, 45, 80, 25, 75, 25, 0, 70, 90, 40, 12, 6, 0, 0, 0, 0, 10, 90, 64, 40}},
{"QUANTUM BELL", {E_NEXUS, 100, 93, 15, 0, 124, 0, 64, 10, 0, 85, 0, 85, 0, 6, 0, 0, 0, 45, 70, 90, 64, 10}},
{"VOID VOX", {E_NEXUS, 65, 65, 22, 0, 105, 20, 70, 20, 14, 96, 90, 85, 0, 5, 50, 2, 0, 35, 70, 80, 64, 20}},
{"ORBIT SIGNAL", {E_NEXUS, 95, 50, 5, 0, 120, 10, 64, 0, 0, 80, 35, 52, 0, 8, 36, 2, 0, 48, 46, 82, 64, 20}},
{"MERCURY BASS", {E_PRISM, 55, 40, 20, 35, 75, 25, 90, 22, 0, 75, 110, 40, 22, 6, 0, 0, 0, 0, 10, 88, 64, 45}},
{"LIQUID CHROME", {E_PRISM, 88, 80, 35, 0, 110, 15, 68, 8, 12, 85, 88, 65, 0, 7, 35, 2, 0, 38, 60, 82, 64, 20}},
{"ELASTIC GLASS", {E_PRISM, 75, 30, 8, 0, 120, 0, 64, 0, 0, 75, 15, 65, 0, 6, 0, 0, 0, 48, 60, 87, 64, 10}},
{"FRACTAL PAD", {E_PRISM, 63, 57, 48, 0, 100, 10, 64, 8, 52, 93, 112, 92, 0, 4, 30, 5, 0, 36, 90, 75, 64, 40}},
{"GHOST CLOUD", {E_GHOST, 80, 80, 40, 0, 118, 0, 64, 0, 24, 100, 100, 90, 0, 5, 35, 2, 0, 55, 92, 87, 64, 20}},
{"TIME SHARDS", {E_GHOST, 105, 20, 15, 0, 120, 0, 64, 0, 0, 70, 40, 58, 0, 10, 60, 2, 4, 42, 62, 93, 64, 10}},
{"MEMORY PLUCK", {E_GHOST, 30, 60, 20, 0, 105, 16, 64, 0, 0, 84, 20, 77, 0, 6, 0, 0, 0, 60, 70, 97, 64, 20}},
{"STAR ECHO", {E_GHOST, 58, 100, 12, 0, 120, 0, 64, 0, 36, 96, 90, 88, 0, 4, 40, 5, 0, 60, 105, 85, 64, 20}},
/* AFTERDARK: low end, keys, pads, leads, textures */
{"DEEP CURRENT", {E_808, 36, 17, 4, 48, 74, 16, 90, 26, 0, 72, 98, 30, 14, 3, 0, 2, 0, 6, 2, 89, 64, 44}},
{"LOW ORBIT", {E_SAW, 62, 21, 9, 48, 58, 16, 90, 26, 1, 76, 98, 33, 14, 4, 9, 5, 0, 4, 5, 84, 64, 44}},
{"NIGHT DRIVE", {E_PRISM, 48, 35, 15, 48, 82, 16, 90, 26, 2, 80, 98, 36, 14, 5, 14, 1, 0, 8, 7, 85, 64, 44}},
{"ION WELD", {E_NEXUS, 82, 22, 8, 48, 95, 16, 90, 26, 3, 84, 98, 39, 14, 6, 18, 2, 0, 0, 8, 86, 64, 44}},
{"TIDAL LOCK", {E_PD, 69, 54, 4, 48, 68, 16, 90, 26, 0, 88, 98, 30, 14, 7, 25, 2, 0, 8, 6, 90, 64, 44}},
{"RED SHIFT", {E_SYNC, 44, 72, 12, 48, 87, 16, 90, 26, 1, 72, 98, 33, 14, 8, 20, 5, 0, 12, 9, 82, 64, 44}},
{"IRON MOON", {E_FM, 37, 39, 5, 48, 91, 16, 90, 26, 2, 76, 98, 36, 14, 9, 7, 1, 0, 2, 10, 90, 64, 44}},
{"BASALT CORE", {E_TERR, 71, 44, 16, 48, 63, 16, 90, 26, 3, 80, 98, 39, 14, 3, 17, 2, 0, 6, 12, 79, 64, 44}},
{"VICE GRIP", {E_PULSE, 24, 61, 10, 48, 65, 16, 90, 26, 0, 84, 98, 30, 14, 4, 36, 2, 0, 10, 7, 87, 64, 44}},
{"CINDER", {E_FOLD, 57, 17, 8, 48, 70, 16, 90, 26, 1, 88, 98, 33, 14, 5, 13, 5, 0, 5, 11, 86, 64, 44}},
{"ICE PICK", {E_PLUCK, 68, 24, 7, 0, 112, 8, 84, 4, 0, 63, 5, 63, 0, 3, 6, 2, 0, 42, 55, 93, 60, 16}},
{"DEW POINT", {E_GLASS, 33, 58, 4, 0, 118, 8, 84, 4, 1, 67, 5, 66, 0, 4, 5, 5, 0, 29, 82, 88, 62, 16}},
{"PIXEL RAIN", {E_BIT, 47, 72, 6, 0, 89, 8, 84, 4, 2, 71, 5, 69, 0, 5, 11, 1, 0, 46, 47, 80, 64, 16}},
{"JADE KEYS", {E_FM, 52, 25, 13, 0, 106, 8, 84, 4, 3, 75, 5, 72, 0, 6, 9, 2, 0, 31, 63, 91, 66, 16}},
{"GLINT", {E_PRISM, 81, 42, 11, 0, 123, 8, 84, 4, 0, 79, 5, 63, 0, 7, 8, 2, 0, 51, 48, 82, 68, 16}},
{"HUSH BELL", {E_NEXUS, 72, 101, 2, 0, 102, 8, 84, 4, 1, 63, 5, 66, 0, 8, 6, 5, 0, 28, 88, 91, 60, 16}},
{"ORIGAMI", {E_PD, 32, 89, 16, 0, 97, 8, 84, 4, 2, 67, 5, 69, 0, 9, 25, 1, 0, 43, 40, 87, 62, 16}},
{"RAIN CODE", {E_GHOST, 91, 33, 8, 0, 125, 8, 84, 4, 3, 71, 5, 72, 0, 3, 32, 2, 0, 64, 59, 94, 64, 16}},
{"STAR DUST", {E_DUST, 49, 67, 14, 0, 108, 8, 84, 4, 0, 75, 5, 63, 0, 4, 23, 2, 0, 41, 72, 88, 66, 16}},
{"TIN ROOF", {E_TESLA, 42, 32, 9, 0, 93, 8, 84, 4, 1, 79, 5, 66, 0, 5, 20, 5, 0, 22, 52, 84, 68, 16}},
{"BLUE HOUR", {E_SUPER, 42, 51, 35, 0, 81, 9, 62, 3, 45, 99, 105, 95, 0, 3, 29, 2, 0, 37, 91, 69, 60, 36}},
{"SLOW ECLIPSE", {E_GHOST, 67, 92, 52, 0, 110, 9, 62, 3, 49, 103, 105, 98, 0, 4, 42, 5, 0, 47, 103, 82, 62, 36}},
{"HALO CHOIR", {E_VOX, 84, 38, 24, 0, 104, 9, 62, 3, 53, 107, 105, 101, 0, 5, 40, 1, 0, 26, 90, 77, 64, 36}},
{"NIGHT FERRY", {E_SWARM, 51, 71, 42, 0, 88, 9, 62, 3, 57, 111, 105, 104, 0, 6, 22, 2, 0, 54, 83, 70, 66, 36}},
{"AMBER SKY", {E_SAW, 74, 42, 28, 0, 73, 9, 62, 3, 45, 115, 105, 95, 0, 7, 38, 2, 0, 30, 78, 75, 68, 36}},
{"ULTRAVIOLET", {E_PRISM, 35, 83, 46, 0, 92, 9, 62, 3, 49, 99, 105, 98, 0, 8, 44, 5, 0, 44, 89, 72, 60, 36}},
{"SILK VEIL", {E_WIND, 54, 42, 33, 0, 85, 9, 62, 3, 53, 103, 105, 101, 0, 9, 36, 1, 0, 42, 95, 85, 62, 36}},
{"AFTERGLOW", {E_NEXUS, 45, 61, 28, 0, 98, 9, 62, 3, 57, 107, 105, 104, 0, 3, 28, 2, 0, 35, 94, 77, 64, 36}},
{"SOFT FOCUS", {E_GLASS, 58, 33, 19, 0, 105, 9, 62, 3, 45, 111, 105, 95, 0, 4, 22, 2, 0, 61, 101, 81, 66, 36}},
{"MIDNIGHT", {E_PD, 82, 47, 25, 0, 76, 9, 62, 3, 49, 115, 105, 98, 0, 5, 39, 5, 0, 40, 84, 78, 68, 36}},
{"ASCENSION", {E_SHEP, 45, 50, 17, 0, 92, 9, 62, 3, 53, 99, 105, 101, 0, 6, 19, 1, 0, 39, 90, 71, 60, 36}},
{"OUTER RIM", {E_XENO, 38, 64, 37, 0, 79, 9, 62, 3, 57, 103, 105, 104, 0, 7, 31, 2, 0, 38, 95, 74, 62, 36}},
{"VECTOR", {E_SYNC, 77, 42, 14, 10, 109, 19, 74, 14, 4, 80, 78, 52, 21, 3, 24, 2, 0, 39, 48, 82, 60, 24}},
{"LASER LIME", {E_PULSE, 41, 78, 11, 10, 105, 19, 74, 14, 5, 84, 78, 55, 21, 4, 39, 5, 0, 33, 42, 81, 62, 24}},
{"FIRELINE", {E_FOLD, 90, 53, 18, 10, 98, 19, 74, 14, 6, 88, 78, 58, 21, 5, 15, 1, 0, 32, 55, 76, 64, 24}},
{"MAGNETAR", {E_NEXUS, 104, 38, 9, 10, 112, 19, 74, 14, 7, 92, 78, 61, 21, 6, 37, 2, 0, 42, 39, 86, 66, 24}},
{"NIGHT OWL", {E_VOX, 60, 91, 15, 10, 116, 19, 74, 14, 4, 96, 78, 52, 21, 7, 24, 2, 0, 38, 66, 85, 68, 24}},
{"ARCADE", {E_BIT, 59, 31, 4, 10, 85, 19, 74, 14, 5, 80, 78, 55, 21, 8, 12, 5, 0, 35, 38, 78, 60, 24}},
{"SUNDOG", {E_SUPER, 76, 66, 31, 10, 99, 19, 74, 14, 6, 84, 78, 58, 21, 9, 11, 1, 0, 22, 47, 72, 62, 24}},
{"BLUE STEEL", {E_PRISM, 97, 64, 23, 10, 107, 19, 74, 14, 7, 88, 78, 61, 21, 3, 31, 2, 0, 44, 54, 78, 64, 24}},
{"MOONBEAM", {E_FM, 64, 52, 6, 10, 121, 19, 74, 14, 4, 92, 78, 52, 21, 4, 16, 2, 0, 36, 65, 85, 66, 24}},
{"HEAT WAVE", {E_TESLA, 66, 75, 13, 10, 97, 19, 74, 14, 5, 96, 78, 55, 21, 5, 27, 5, 0, 28, 45, 82, 68, 24}},
{"VOID RADIO", {E_XENO, 92, 39, 38, 0, 105, 17, 69, 7, 19, 81, 67, 91, 0, 3, 62, 2, 0, 47, 83, 79, 60, 25}},
{"SANDSTORM", {E_DUST, 89, 58, 17, 0, 85, 17, 69, 7, 20, 85, 67, 94, 0, 4, 78, 5, 0, 32, 68, 74, 62, 25}},
{"GAS GIANT", {E_TERR, 44, 87, 49, 0, 93, 17, 69, 7, 21, 89, 67, 97, 0, 5, 59, 1, 0, 38, 92, 75, 64, 25}},
{"TIME LOOP", {E_SHEP, 78, 92, 25, 0, 111, 17, 69, 7, 22, 93, 67, 100, 0, 6, 43, 2, 0, 65, 79, 78, 66, 25}},
{"FROSTBITE", {E_GHOST, 117, 48, 29, 0, 98, 17, 69, 7, 19, 97, 67, 91, 0, 7, 76, 2, 0, 68, 96, 87, 68, 25}},
{"ALIEN TIDE", {E_SWARM, 97, 22, 40, 0, 101, 17, 69, 7, 20, 81, 67, 94, 0, 8, 61, 5, 0, 39, 81, 74, 60, 25}},
{"VACUUM SEAL", {E_WIND, 76, 95, 23, 0, 108, 17, 69, 7, 21, 85, 67, 97, 0, 9, 52, 1, 0, 54, 91, 83, 62, 25}},
{"PHASE DIVE", {E_PD, 109, 54, 34, 0, 90, 17, 69, 7, 22, 89, 67, 100, 0, 3, 73, 2, 0, 45, 71, 79, 64, 25}},
{"DARK SIGNAL", {E_BIT, 76, 81, 19, 0, 75, 17, 69, 7, 19, 93, 67, 91, 0, 4, 64, 2, 0, 41, 63, 73, 66, 25}},
{"LAST LIGHT", {E_GHOST, 39, 113, 48, 0, 99, 17, 69, 7, 20, 97, 67, 94, 0, 5, 57, 5, 0, 58, 107, 86, 68, 25}},
};
const char *eng_preset_name(int n) { return PRE[(n % NPRESET + NPRESET) % NPRESET].name; }
void eng_preset(int trk, int n)
{
    uint32_t i;
    n = (n % NPRESET + NPRESET) % NPRESET;
    for (i = 0; i < P_NSOUND; i++)
        sb.patch[trk][i] = PRE[n].p[i];
    sb.patch[trk][P_PRE] = (uint8_t)n;
}

/* ------------------------------------------------------------- voices --- */
typedef struct {
    uint8_t stage;               /* 0 off, 1 attack, 2 decay / sustain, 3 release */
    uint8_t trk, note, seq, quiet;   /* quiet: played by MIDI in, not sent out again */
    uint32_t age;
    int32_t left;                /* frames until a sequenced note lets go */
    float n, ntgt, vel, env, fe, pe, amp;
    float ph[5], ic1, ic2, s1, s2, s3, dc;
    uint32_t kpos, klen;
    float kfrac, x[6];
} Voice;
static Voice vo[NVOICE];
static int16_t kbuf[NVOICE][1024] PLAT_POOL;
static const uint8_t V0[NTRK + 1] = {0, 0, 1, 2, 6, 9, 12};    /* each synth track's voices */
static uint32_t age_ctr;

typedef struct { uint8_t n[8], v[8], f[8], c; } Stack;        /* live keys held, a track each */
static Stack held[NTRK];
typedef struct { uint8_t n[8], c, idx, vel, quiet; int32_t left; int32_t last; } Arp;
static Arp arp[NTRK];
static float lfo_sh[NTRK];
static int32_t lfo_shi[NTRK];

static uint8_t quiet;            /* what starts now came from MIDI in: a computer that echoes would loop */
static void midi3(uint32_t st, uint32_t a, uint32_t b)
{
    if (sb.midiout && !quiet)
        eng_midi_out((st >> 4) | st << 8 | a << 16 | b << 24);
}

static void v_start(int t, int note, int vel, int32_t left, int seq, int slide)
{
    const uint8_t *p = sb.patch[t];
    int i, b = V0[t], e = V0[t + 1], pick = -1;
    Voice *v;
    uint32_t old = 0xFFFFFFFFu;
    if (slide && t != T_CHORD) {         /* a slide bends the note that sounds */
        uint32_t best = 0;
        for (i = b; i < e; i++)
            if (vo[i].stage && vo[i].age >= best) { best = vo[i].age; pick = i; }
    }
    for (i = b; i < e && pick < 0; i++)
        if (vo[i].stage && vo[i].note == note)
            pick = i;
    for (i = b; i < e && pick < 0; i++)
        if (!vo[i].stage)
            pick = i;
    if (pick < 0)
        for (i = b; i < e; i++) {
            uint32_t a = vo[i].age + (vo[i].stage == 3 ? 0u : 0x40000000u);
            if (a < old) { old = a; pick = i; }
        }
    v = &vo[pick];
    if (!v->stage || v->env < 0.003f) {
        v->env = v->amp = 0.0f;
        for (i = 0; i < 5; i++)
            v->ph[i] = p[P_ENG] == E_SUPER ? (float)(xr(&rng) >> 8) * 5.96e-8f : 0.0f;
        v->ic1 = v->ic2 = v->s1 = v->s2 = v->s3 = v->dc = 0.0f;
        v->n = (float)note;
    }
    v->ntgt = (float)note;
    if (p[P_ENG] == E_SWARM)
        for (i = 0; i < 5; i++) v->x[i] = nz();
    if (v->env == 0.0f && p[P_ENG] >= E_DUST)
        for (i = 0; i < 6; i++) v->x[i] = 0.0f;
    if (!(p[P_GLIDE] && (slide || (e - b == 1 && v->stage && v->stage != 3))))
        v->n = (float)note;
    v->stage = 1;
    v->trk = (uint8_t)t;
    v->note = (uint8_t)note;
    v->seq = (uint8_t)seq;
    v->left = left;
    v->vel = 0.25f + 0.75f * (float)vel * (1.0f / 127.0f);
    v->fe = v->pe = 1.0f;
    v->age = ++age_ctr & 0x3FFFFFFFu;
    mt.hits[t]++;
    v->quiet = quiet;
    if (p[P_ENG] == E_GHOST) {
        uint32_t j; for (j=0;j<1024u;j++) kbuf[pick][j]=0;
        v->kpos=0;v->kfrac=0.0f;v->x[0]=0.0f;
    }
    if (p[P_ENG] == E_PLUCK) {
        float len = SRATE / note_hz((float)clamp(note, 30, 120)), lp = 0.0f, br = 0.15f + 0.85f * (float)p[P_COLOR] / 127.0f;
        int16_t *k = kbuf[pick];
        uint32_t j;
        if (len > 1020.0f) len = 1020.0f;
        v->klen = (uint32_t)len;
        v->kfrac = len - (float)v->klen;
        v->kpos = 0;
        for (j = 0; j <= v->klen; j++) {
            lp += (nz() - lp) * br;
            k[j] = (int16_t)(lp * 20000.0f);
        }
        v->s1 = 0.0f;
    }
    midi3(0x90u | (uint32_t)t, (uint32_t)note, (uint32_t)clamp(vel, 1, 127));
}
static void v_release(Voice *v)
{
    if (v->stage && v->stage != 3) {
        uint8_t q = quiet;
        v->stage = 3;
        quiet = v->quiet;
        midi3(0x80u | v->trk, v->note, 0);
        quiet = q;
    }
}
static void v_off(int t, int note, int seq)
{
    int i;
    for (i = V0[t]; i < V0[t + 1]; i++)
        if (vo[i].stage && vo[i].stage != 3 && vo[i].note == note && vo[i].seq == seq)
            v_release(&vo[i]);
}
void eng_shed(void)              /* the render ran long: the quietest voice goes */
{
    int i, k = -1;
    float q = 9.0f;
    for (i = 2; i < NVOICE; i++)
        if (vo[i].stage && vo[i].env < q) { q = vo[i].env; k = i; }
    if (k >= 0) { v_release(&vo[k]); vo[k].stage = 0; vo[k].amp = 0.0f; }
}

static float mixl[CH], mixr[CH], dsnd[CH], rsnd[CH], vb[CH];
static float pump, trk_pk[NTRK];
static float song_pos;           /* in steps, 0..128: LFOs and arps keep time by it, transport or not */

static const float LRATE[NLRATE] = {1.0f / 128, 1.0f / 64, 1.0f / 32, 1.0f / 16, 1.0f / 8, 1.0f / 6, 1.0f / 4, 1.0f / 3,
                                    1.0f / 2, 0.75f, 1.0f, 1.5f, 2.0f, 4.0f};
static float lfo_val(int t)
{
    const uint8_t *p = sb.patch[t];
    float x = song_pos * LRATE[p[P_LR] % NLRATE], f = wrap1(x);
    int32_t i = (int32_t)x;
    switch (p[P_LW]) {
    case 0: return osc_sin(f);
    case 1: return 1.0f - 4.0f * fm_fabsf(f - 0.5f);
    case 2: return 1.0f - 2.0f * f;
    case 3: return f < 0.5f ? 1.0f : -1.0f;
    default:
        if (i != lfo_shi[t]) { lfo_shi[t] = i; lfo_sh[t] = nz(); }
        return lfo_sh[t];
    }
}

static void voice_render(int vi)
{
    Voice *v = &vo[vi];
    int t = v->trk, i;
    const uint8_t *p = sb.patch[t];
    float dt = (float)CH / SRATE, lfo = lfo_val(t) * (float)p[P_LD] * (1.0f / 127.0f);
    float shape = (float)p[P_SHAPE] * (1.0f / 127.0f), color = (float)p[P_COLOR] * (1.0f / 127.0f);
    float det = (float)p[P_DET] * (1.0f / 127.0f), cut = (float)p[P_CUT], pan = (float)p[P_PAN] * (1.0f / 127.0f);
    float lg = 1.0f, pitch, inc, a0 = v->amp, a1, da, gl, gr, gd, gv, drive, pk = 0.0f;
    int eng = p[P_ENG];
    /* control rate */
    if (v->left > 0 && (v->left -= CH) <= 0)
        v_release(v);
    if (p[P_GLIDE])
        v->n += (v->ntgt - v->n) * (1.0f - fm_expf(-dt / (0.004f * fm_exp2f((float)p[P_GLIDE] * 0.05f))));
    else
        v->n = v->ntgt;
    pitch = v->n;
    switch (p[P_LT]) {
    case 0: cut += lfo * 60.0f; break;
    case 1: pitch += lfo * (p[P_LD] > 64 ? 12.0f : 1.5f); break;
    case 2: shape = fm_clampf(shape + 0.6f * lfo, 0.0f, 1.0f); break;
    case 3: lg = 1.0f - 0.5f * (float)p[P_LD] * (1.0f / 127.0f) + 0.5f * lfo; break;
    case 4: pan = fm_clampf(pan + 0.5f * lfo, 0.0f, 1.0f); break;
    default: color = fm_clampf(color + 0.6f * lfo, 0.0f, 1.0f); break;
    }
    if (v->stage == 1) {
        v->env += dt / ptime(p[P_A]);
        if (v->env >= 1.0f) { v->env = 1.0f; v->stage = 2; }
    } else if (v->stage == 2) {
        float s = (float)p[P_S] * (1.0f / 127.0f);
        v->env += (s * s - v->env) * (1.0f - fm_expf(-dt / (0.35f * ptime(p[P_D]))));
        if (v->env < 0.0005f) v_release(v);
    } else {
        v->env *= fm_expf(-dt / (0.25f * ptime(p[P_R])));
        if (v->env < 0.0004f && v->amp < 0.0004f) { v->stage = 0; v->amp = 0.0f; return; }
    }
    v->fe *= fm_expf(-dt / (0.3f * ptime(p[P_D])));
    v->pe *= fm_expf(-dt / 0.028f);
    if (eng == E_808)
        pitch += v->pe * v->pe * (6.0f + 30.0f * shape);
    inc = fm_clampf(note_hz(pitch) * (1.0f / SRATE), 0.0002f, 0.24f);
    a1 = v->env * v->vel * lg * (1.0f - pump * (float)p[P_PUMP] * (1.0f / 127.0f));
    da = (a1 - a0) * (1.0f / CH);
    v->amp = a1;

    switch (eng) {
    case E_SAW: {
        float d1 = inc * (1.0f + 0.012f * det), d2 = inc * (1.0f - 0.012f * det), p1 = v->ph[0], p2 = v->ph[1];
        float i1 = 1.0f / d1, i2 = 1.0f / d2, m = 0.5f * color;
        if (det > 0.0f && color < 0.1f) m = 0.5f;
        for (i = 0; i < CH; i++) {
            float a = 2.0f * p1 - 1.0f - blep(p1, d1, i1), b = 2.0f * p2 - 1.0f - blep(p2, d2, i2);
            vb[i] = a * (1.0f - m) + b * m;
            if ((p1 += d1) >= 1.0f) p1 -= 1.0f;
            if ((p2 += d2) >= 1.0f) p2 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2;
        break; }
    case E_PULSE: {
        float d1 = inc * (1.0f + 0.01f * det), d2 = inc * (1.0f - 0.01f * det), p1 = v->ph[0], p2 = v->ph[1];
        float i1 = 1.0f / d1, i2 = 1.0f / d2, w = 0.5f - 0.44f * shape, m = 0.5f * color, off = 2.0f * w - 1.0f;
        for (i = 0; i < CH; i++) {
            float q1 = p1 + 1.0f - w, q2 = p2 + 1.0f - w, a, b;
            if (q1 >= 1.0f) q1 -= 1.0f;
            if (q2 >= 1.0f) q2 -= 1.0f;
            a = (p1 < w ? 1.0f : -1.0f) + blep(p1, d1, i1) - blep(q1, d1, i1) - off;
            b = (p2 < w ? 1.0f : -1.0f) + blep(p2, d2, i2) - blep(q2, d2, i2) - off;
            vb[i] = 0.8f * (a * (1.0f - m) + b * m);
            if ((p1 += d1) >= 1.0f) p1 -= 1.0f;
            if ((p2 += d2) >= 1.0f) p2 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2;
        break; }
    case E_SUPER: {
        static const float SPR[5] = {0.0f, 0.0072f, -0.0068f, 0.0148f, -0.0153f};
        int k;
        for (i = 0; i < CH; i++) vb[i] = 0.0f;
        for (k = 0; k < 5; k++) {
            float d = inc * (1.0f + SPR[k] * (0.1f + det)), q = v->ph[k], id = 1.0f / d;
            for (i = 0; i < CH; i++) {
                vb[i] += 0.42f * (2.0f * q - 1.0f - blep(q, d, id));
                if ((q += d) >= 1.0f) q -= 1.0f;
            }
            v->ph[k] = q;
        }
        break; }
    case E_FM: {
        static const float RAT[12] = {0.5f, 1.0f, 1.0f, 2.0f, 3.0f, 1.5f, 4.0f, 1.414f, 5.0f, 7.0f, 3.52f, 9.03f};
        float r = RAT[(int)(color * 11.9f)] * (1.0f + 0.004f * det), d2 = inc * r, p1 = v->ph[0], p2 = v->ph[1], fb = v->s1;
        float ix = shape * shape * 1.6f * (0.15f + 0.85f * v->fe);
        if (d2 > 0.45f) d2 = 0.45f;
        for (i = 0; i < CH; i++) {
            float m = osc_sin(wrap1(p2 + 1.0f + 0.08f * fb));
            fb = m;
            vb[i] = osc_sin(wrap1(p1 + 4.0f + ix * m));
            if ((p1 += inc) >= 1.0f) p1 -= 1.0f;
            if ((p2 += d2) >= 1.0f) p2 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2; v->s1 = fb;
        break; }
    case E_FOLD: {
        float g = 0.25f + 1.6f * shape * (0.3f + 0.7f * v->fe), bias = 0.25f * color, p1 = v->ph[0], p2 = v->ph[1];
        float d2 = inc * (1.0f + 0.008f * det);
        for (i = 0; i < CH; i++) {
            float x = osc_sin(p1) * (1.0f - 0.3f * det) + osc_sin(p2) * 0.3f * det;
            vb[i] = osc_sin(wrap1(x * g + bias + 4.0f)) - 0.5f * bias;     /* a sine folder */
            if ((p1 += inc) >= 1.0f) p1 -= 1.0f;
            if ((p2 += d2) >= 1.0f) p2 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2;
        break; }
    case E_SYNC: {
        float r = 1.0f + 6.0f * shape * (0.4f + 0.6f * v->fe), p1 = v->ph[0], p2 = v->ph[1], d2 = inc * (1.0f + 0.01f * det);
        float w = 0.3f + 0.7f * color;
        for (i = 0; i < CH; i++) {       /* the slave's saw under a falling window: sync without the click */
            float a = (2.0f * wrap1(p1 * r) - 1.0f) * (1.0f - p1 * w), b = (2.0f * wrap1(p2 * r) - 1.0f) * (1.0f - p2 * w);
            vb[i] = 0.62f * (a + b);
            if ((p1 += inc) >= 1.0f) p1 -= 1.0f;
            if ((p2 += d2) >= 1.0f) p2 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2;
        break; }
    case E_VOX: {
        /* two formants, windowed sines restarted every cycle; SHAPE walks AH EH EE OH OO */
        static const float F1[6] = {730, 530, 280, 500, 320, 320}, F2[6] = {1090, 1840, 2250, 860, 870, 870};
        float x = shape * 3.99f, f = wrap1(x), sh = fm_exp2f((color - 0.5f) * 1.6f), hz = inc * SRATE;
        int k = (int)x;
        float r1 = sh * (F1[k] + (F1[k + 1] - F1[k]) * f) / hz, r2 = sh * (F2[k] + (F2[k + 1] - F2[k]) * f) / hz;
        float p1 = v->ph[0], p2 = v->ph[1], d2 = inc * (1.0f + 0.008f * det);
        for (i = 0; i < CH; i++) {
            float w1 = (1.0f - p1) * (1.0f - p1), w2 = (1.0f - p2) * (1.0f - p2);
            vb[i] = 0.9f * w1 * osc_sin(wrap1(p1 * r1)) + 0.65f * w2 * osc_sin(wrap1(p2 * r2)) + 0.25f * osc_sin(p1);
            if ((p1 += inc) >= 1.0f) p1 -= 1.0f;
            if ((p2 += d2) >= 1.0f) p2 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2;
        break; }
    case E_BIT: {
        float p1 = v->ph[0], cnt = v->s1, hold = v->s2, st = fm_exp2f(-5.0f * color), q = shape < 0.75f ? 8.0f : 4.0f;
        float w = shape < 0.25f ? 0.5f : shape < 0.5f ? 0.25f : 0.125f;
        for (i = 0; i < CH; i++) {
            if ((cnt += st) >= 1.0f) {
                float x;
                cnt -= 1.0f;
                if (shape < 0.75f) x = p1 < w ? 0.8f : -0.8f;
                else x = 1.0f - 4.0f * fm_fabsf(p1 - 0.5f);
                hold = (float)(int32_t)(x * q + 8.5f) / q - 8.0f / q;
            }
            vb[i] = hold;
            if ((p1 += inc) >= 1.0f) p1 -= 1.0f;
        }
        v->ph[0] = p1; v->s1 = cnt; v->s2 = hold;
        break; }
    case E_PLUCK: {
        int16_t *k = kbuf[vi];
        uint32_t pos = v->kpos, len = v->klen;
        float fr = v->kfrac, y1 = v->s1, damp = 0.25f + 0.25f * color, fbk = 0.965f + 0.034f * shape;
        if (len < 2u) break;
        for (i = 0; i < CH; i++) {
            uint32_t n1 = pos + 1u > len ? 0u : pos + 1u;
            float a = (float)k[pos], b = (float)k[n1], x = b + (a - b) * fr, y;
            y = x * (1.0f - damp) + y1 * damp;
            y = x + (y - x) * (1.0f - 0.8f * color);
            y1 = x;
            k[pos] = (int16_t)sat16(y * fbk);
            vb[i] = x * (1.0f / 14000.0f);
            pos = n1;
        }
        v->kpos = pos; v->s1 = y1;
        break; }
    case E_XENO: {
        float p1 = v->ph[0], p2 = v->ph[1], p3 = v->ph[2], cnt = v->s1, r = v->s2, tgt = v->s3;
        float d3 = (2.0f + 40.0f * color) / SRATE;
        for (i = 0; i < CH; i++) {
            float m;
            if ((cnt += d3) >= 1.0f) { cnt -= 1.0f; tgt = 0.5f + 3.5f * shape * (0.5f + 0.5f * nz()) + 0.25f * det; }
            r += (tgt - r) * 0.002f;
            m = osc_sin(p2);
            vb[i] = osc_sin(wrap1(p1 + 2.0f + 0.3f * shape * m)) * (0.35f + 0.65f * m) + 0.3f * osc_sin(p3) * m;
            if ((p1 += inc) >= 1.0f) p1 -= 1.0f;
            p2 = wrap1(p2 + fm_minf(inc * r, 0.4f));
            if ((p3 += inc * 0.5f) >= 1.0f) p3 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2; v->ph[2] = p3; v->s1 = cnt; v->s2 = r; v->s3 = tgt;
        break; }
    case E_WIND: {
        float g = fm_tanf(FM_PI * fm_minf(inc * (1.0f + 3.0f * color), 0.3f)), k = 0.35f - 0.335f * shape, a = 1.0f / (1.0f + g * (g + k));
        float s1 = v->s1, s2 = v->s2, mk = 0.5f + 0.6f * k;
        for (i = 0; i < CH; i++) {
            float x = nz() * mk, v3 = x - s2, v1 = a * s1 + g * a * v3, v2 = s2 + g * v1;
            s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2;
            vb[i] = v1 * 0.9f;
        }
        v->s1 = s1; v->s2 = s2;
        break; }
    case E_GLASS: {
        float r2 = 2.0f + 0.76f * color, r3 = 3.0f + 2.4f * color, d2 = fm_minf(inc * r2, 0.45f), d3 = fm_minf(inc * r3, 0.45f);
        float p1 = v->ph[0], p2 = v->ph[1], p3 = v->ph[2], g2 = 0.5f * shape * (0.3f + 0.7f * v->fe), g3 = 0.7f * shape * v->fe * v->fe;
        for (i = 0; i < CH; i++) {
            vb[i] = 0.75f * osc_sin(p1) + g2 * osc_sin(p2) + g3 * osc_sin(p3);
            if ((p1 += inc * (1.0f + 0.001f * det)) >= 1.0f) p1 -= 1.0f;
            if ((p2 += d2) >= 1.0f) p2 -= 1.0f;
            if ((p3 += d3) >= 1.0f) p3 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2; v->ph[2] = p3;
        break; }
    case E_SWARM: {
        int k;
        float sp = (1.0f + 30.0f * shape * shape) * v->fe + 0.12f * det, wd = 0.45f * color;
        for (i = 0; i < CH; i++) vb[i] = 0.0f;
        v->s1 = wrap1(v->s1 + 0.0004f + 0.003f * color);
        for (k = 0; k < 5; k++) {        /* each its own way to the note */
            float o = v->x[k] * sp + wd * osc_sin(wrap1(v->s1 * (float)(k + 1) + 0.21f * (float)k));
            float d = fm_clampf(inc * fm_exp2f(o * (1.0f / 12.0f)) * (k == 4 ? 0.5f : 1.0f), 0.0002f, 0.24f), q = v->ph[k], id = 1.0f / d;
            for (i = 0; i < CH; i++) {
                vb[i] += 0.40f * (2.0f * q - 1.0f - blep(q, d, id));
                if ((q += d) >= 1.0f) q -= 1.0f;
            }
            v->ph[k] = q;
        }
        break; }
    case E_DUST: {                       /* sparks strike two resonators on the note and above it */
        float f1 = fm_minf(inc, 0.2f), f2 = fm_minf(inc * (1.5f + (float)(int)(color * 5.9f) * 0.5f), 0.3f);
        float g1 = fm_tanf(FM_PI * f1), g2 = fm_tanf(FM_PI * f2), k = 0.004f + 0.02f * (1.0f - shape);
        float a1_ = 1.0f / (1.0f + g1 * (g1 + k)), a2_ = 1.0f / (1.0f + g2 * (g2 + k));
        float s1 = v->x[0], s2 = v->x[1], s3 = v->x[2], s4 = v->x[3], den = 12.0f + 500.0f * shape * shape, amp = 26.0f / fm_sqrtf(den + 20.0f);
        uint32_t th = (uint32_t)(den * (4294967295.0f / SRATE));
        amp *= fm_minf(0.045f / f1, 3.0f);
        for (i = 0; i < CH; i++) {
            float x = xr(&rng) < th ? nz() * amp : 0.0f, v3 = x - s2, v1 = a1_ * s1 + g1 * a1_ * v3, v2 = s2 + g1 * v1, w;
            s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2;
            w = v1;
            v3 = x - s4; v1 = a2_ * s3 + g2 * a2_ * v3; v2 = s4 + g2 * v1;
            s3 = 2.0f * v1 - s3; s4 = 2.0f * v2 - s4;
            vb[i] = soft(w + 0.6f * v1);
        }
        v->x[0] = fm_flush(fm_clampf(s1, -9.0f, 9.0f)); v->x[1] = fm_flush(fm_clampf(s2, -9.0f, 9.0f));
        v->x[2] = fm_flush(fm_clampf(s3, -9.0f, 9.0f)); v->x[3] = fm_flush(fm_clampf(s4, -9.0f, 9.0f));
        break; }
    case E_PD: {
        float r = 1.0f + 13.0f * shape * (0.25f + 0.75f * v->fe), p1 = v->ph[0], p2 = v->ph[1], d2 = inc * (1.0f + 0.01f * det), m = 0.6f * color;
        if (r * inc > 0.42f) r = fm_maxf(0.42f / inc, 1.0f);
        for (i = 0; i < CH; i++) {
            float w1 = 1.0f - p1, w2 = 1.0f - fm_fabsf(2.0f * p2 - 1.0f);
            vb[i] = (0.95f - m) * w1 * osc_sin(wrap1(p1 * r)) + m * w2 * osc_sin(wrap1(p2 * (r + 1.0f))) + 0.35f * osc_sin(p1);
            if ((p1 += inc) >= 1.0f) p1 -= 1.0f;
            if ((p2 += d2) >= 1.0f) p2 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2;
        break; }
    case E_TESLA: {
        float p1 = v->ph[0], p2 = v->ph[1], y1 = v->x[0], y2 = v->x[1], fb = 0.04f + 0.42f * shape * (0.6f + 0.4f * v->fe), m = 0.35f * color;
        for (i = 0; i < CH; i++) {
            float y = osc_sin(wrap1(p1 + 4.0f + fb * (y1 + y2) + m * osc_sin(p2)));
            y2 = y1; y1 = y;
            vb[i] = 0.8f * y;
            if ((p1 += inc) >= 1.0f) p1 -= 1.0f;
            if ((p2 += inc * 0.5f) >= 1.0f) p2 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2; v->x[0] = y1; v->x[1] = y2;
        break; }
    case E_SHEP: {                       /* five octaves that fade in at one end and out at the other */
        int k;
        for (i = 0; i < CH; i++) vb[i] = 0.0f;
        v->s1 = wrap1(v->s1 + 1.0f + (color - 0.5f) * shape * 0.0016f);
        for (k = 0; k < 5; k++) {
            float o = (wrap1(v->s1 + 0.2f * (float)k) * 5.0f - 2.5f), w = 1.0f - o * o * 0.16f, d = fm_minf(inc * fm_exp2f(o), 0.45f), q = v->ph[k];
            w *= w * 0.55f;
            for (i = 0; i < CH; i++) {
                vb[i] += w * osc_sin(q);
                if ((q += d) >= 1.0f) q -= 1.0f;
            }
            v->ph[k] = q;
        }
        break; }
    case E_TERR: {
        float p1 = v->ph[0], p2 = v->ph[1], d2 = inc * (1.0f + 0.006f * det), a = 0.12f + 0.75f * shape * (0.35f + 0.65f * v->fe), b = 0.1f + 0.9f * color;
        for (i = 0; i < CH; i++) {
            float x = osc_sin(p1), y = osc_sin(wrap1(p2 + 0.25f));
            vb[i] = 0.9f * osc_sin(wrap1(4.0f + a * x + 0.3f * b * y)) * osc_sin(wrap1(4.25f + b * y * 0.5f));
            if ((p1 += inc) >= 1.0f) p1 -= 1.0f;
            if ((p2 += d2) >= 1.0f) p2 -= 1.0f;
        }
        v->ph[0] = p1; v->ph[1] = p2;
        break; }
    case E_NEXUS: { /* four-operator cascade with bounded cross feedback */
        float a=v->ph[0],b=v->ph[1],c=v->ph[2],d=v->ph[3],fb=v->s1;
        float dep=shape*(0.12f+0.80f*v->fe), r=0.5f+color*4.5f;
        float ib=fm_minf(inc*r,0.43f),ic=fm_minf(inc*(1.5f+det*2.2f),0.43f),id=fm_minf(inc*(2.0f+color*6.0f),0.43f);
        for(i=0;i<CH;i++){
            float m4=osc_sin(wrap1(d+2.0f+fb*0.15f*det));
            float m3=osc_sin(wrap1(c+2.0f+dep*0.24f*m4));
            float m2=osc_sin(wrap1(b+2.0f+dep*0.42f*m3));
            fb=osc_sin(wrap1(a+2.0f+dep*m2+0.12f*color*m4));
            vb[i]=0.76f*fb+0.12f*osc_sin(a);
            a=wrap1(a+inc);b=wrap1(b+ib);c=wrap1(c+ic);d=wrap1(d+id);
        }
        v->ph[0]=a;v->ph[1]=b;v->ph[2]=c;v->ph[3]=d;v->s1=fb;
        break; }
    case E_PRISM: { /* rotating vector of sine / ring / folded phase-distorted oscillators */
        float a=v->ph[0],b=v->ph[1],q=v->ph[2],g=0.18f+0.92f*shape,db=fm_minf(inc*(1.0f+0.013f*det),0.45f),dq=fm_minf(inc*(1.0f+color*2.0f),0.45f);
        for(i=0;i<CH;i++){
            float x=osc_sin(a),y=osc_sin(b),z=osc_sin(q),fold=osc_sin(wrap1(2.0f+g*(0.65f*x+0.35f*y)+0.12f*z));
            float ring=x*z, m=shape*0.6f;
            vb[i]=(1.0f-m)*((1.0f-color)*x+color*fold)+m*ring;
            a=wrap1(a+inc);b=wrap1(b+db);q=wrap1(q+dq);
        }
        v->ph[0]=a;v->ph[1]=b;v->ph[2]=q;
        break; }
    case E_GHOST: { /* overlapping internal micro-grains in existing 1024 sample pluck buffer */
        int16_t *kb=kbuf[vi]; uint32_t wr=v->kpos&1023u;
        float a=v->ph[0],b=v->ph[1],gp=v->kfrac;
        float d2=fm_minf(inc*(1.0f+color*2.7f),0.43f), rate=1.0f/(128.0f+shape*384.0f);
        float span=64.0f+color*320.0f;
        for(i=0;i<CH;i++){
            float x=0.63f*osc_sin(wrap1(a+2.0f+0.22f*osc_sin(b)))+0.19f*osc_sin(b);
            float g2=wrap1(gp+0.5f),w1=1.0f-fm_fabsf(2.0f*gp-1.0f),w2=1.0f-w1;
            unsigned d1=32u+(unsigned)(gp*span), dd2=32u+(unsigned)(g2*span);
            float r1=kb[(wr-d1)&1023u]*(1.0f/32768.0f),r2=kb[(wr-dd2)&1023u]*(1.0f/32768.0f);
            kb[wr]=(int16_t)(x*29000.0f);wr=(wr+1u)&1023u;gp=wrap1(gp+rate);
            vb[i]=0.36f*x+0.64f*(w1*r1+w2*r2);a=wrap1(a+inc);b=wrap1(b+d2);
        }
        v->ph[0]=a;v->ph[1]=b;v->kpos=wr;v->kfrac=gp;
        break; }
    default: {                           /* 808 */
        float p1 = v->ph[0], ck = 0.7f * color * v->pe * v->pe * v->pe, h = 0.12f * shape;
        for (i = 0; i < CH; i++) {
            float x = osc_sin(p1);
            vb[i] = x + h * x * fm_fabsf(x) + ck * nz();
            if ((p1 += inc) >= 1.0f) p1 -= 1.0f;
        }
        v->ph[0] = p1;
        break; }
    }
    if (p[P_SUB]) {                      /* a sine an octave down under any engine */
        float q = v->ph[4], g = (float)p[P_SUB] * (0.8f / 127.0f), d = inc * 0.5f;
        for (i = 0; i < CH; i++) {
            vb[i] += g * osc_sin(q);
            if ((q += d) >= 1.0f) q -= 1.0f;
        }
        v->ph[4] = q;
    }
    drive = (float)p[P_DRIVE] * (1.0f / 127.0f);
    if (drive > 0.0f) {
        float g = 1.0f + 9.0f * drive * drive, mk = 1.0f / (0.8f + 0.35f * drive);
        for (i = 0; i < CH; i++)
            vb[i] = soft(vb[i] * g) * mk;
    }
    cut += ((float)p[P_FENV] - 64.0f) * 1.3f * v->fe + (v->n - 60.0f) * 0.35f;
    if (cut < 126.0f || p[P_RES] > 4) {
        float fc = 28.0f * fm_exp2f(fm_clampf(cut, 0.0f, 127.0f) * 0.0725f), g = fm_tanf(FM_PI * fm_minf(fc, 16000.0f) / SRATE);
        float k = 2.0f - 1.9f * fm_sqrtf((float)p[P_RES] * (1.0f / 127.0f)), b1 = 1.0f / (1.0f + g * (g + k)), b2 = g * b1, b3 = g * b2;
        float s1 = v->ic1, s2 = v->ic2;
        for (i = 0; i < CH; i++) {
            float v3 = vb[i] - s2, v1 = b1 * s1 + b2 * v3, v2 = s2 + b2 * s1 + b3 * v3;
            s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2;
            vb[i] = v2;
        }
        v->ic1 = fm_flush(fm_clampf(s1, -8.0f, 8.0f)); v->ic2 = fm_flush(fm_clampf(s2, -8.0f, 8.0f));
    }
    gv = (float)p[P_LVL] * (1.0f / 127.0f);
    gv = gv * gv * (t == T_CHORD ? 0.30f : t == T_SUB ? 0.62f : 0.42f);
    gl = gv * fm_sqrtf(1.0f - pan) * 1.41f;
    gr = gv * fm_sqrtf(pan) * 1.41f;
    gd = gv * (float)p[P_DLY] * (1.0f / 127.0f);
    {
        float grv = gv * (float)p[P_REV] * (0.8f / 127.0f), a = a0;
        for (i = 0; i < CH; i++) {
            float x;
            a += da;
            x = vb[i] * a;
            mixl[i] += x * gl;
            mixr[i] += x * gr;
            dsnd[i] += x * gd;
            rsnd[i] += x * grv;
            if (x > pk) pk = x;
        }
    }
    if (pk * gv * 4.5f > trk_pk[t]) trk_pk[t] = pk * gv * 4.5f;
}

/* -------------------------------------------------------------- drums --- */
enum { D_KICK, D_SNARE, D_CLAP, D_HAT, D_TOM, D_ZAP, D_COW, D_CRASH, D_GLITCH };
typedef struct { uint8_t type; uint16_t f0; uint8_t swp, pdec, dec, tone, lvl; } DrumDef;   /* swp x f0 / 8, pdec ms, dec 10 ms */
const char *const KIT_NAME[NKIT] = {"TRAP 808", "CLUB 909", "ELECTRO", "LASER BAY", "FOUNDRY", "BITCRASH", "ORBITAL", "DEEP FREEZE", "BLACK HOLE", "ROBOT WAR"};
const char *const LANE_NAME[NLANE] = {"KICK", "SNARE", "CLAP", "HAT", "OPEN", "TOM", "ZAP", "CRASH"};
static const DrumDef KIT[NKIT][NLANE] = {
 {{D_KICK, 48, 30, 26, 46, 40,120}, {D_SNARE,190, 6, 20, 17, 80,100}, {D_CLAP,1100, 0, 10, 22, 70, 96}, {D_HAT,460, 0, 0,  5, 90, 66},
  {D_HAT, 460, 0, 0, 34, 90, 60}, {D_TOM, 96, 12, 40, 30, 20, 96}, {D_COW,560, 0, 0, 24, 60, 60}, {D_CRASH,420,0, 0,110, 80, 60}},
 {{D_KICK, 54, 44, 18, 26, 80,122}, {D_SNARE,210, 8, 16, 15,110, 98}, {D_CLAP,1300, 0, 10, 18, 90,100}, {D_HAT,520, 0, 0,  5,110, 66},
  {D_HAT, 520, 0, 0, 26,110, 66}, {D_TOM,130, 14, 30, 22, 30, 92}, {D_SNARE,420, 2, 8, 4, 30, 84}, {D_CRASH,480,0, 0,120,100, 60}},
 {{D_KICK, 50, 60, 14, 30, 60,120}, {D_SNARE,230,10, 12, 22,100, 96}, {D_CLAP,1500, 0, 10, 30, 60, 90}, {D_HAT,600, 0, 0,  4, 70, 70},
  {D_HAT, 600, 0, 0, 20, 70, 64}, {D_ZAP,180, 40, 50, 16, 30, 80}, {D_COW,620, 0, 0, 20, 90, 66}, {D_ZAP,900, 60, 90, 40, 80, 60}},
 {{D_KICK, 46,110, 22, 36, 90,118}, {D_ZAP, 220, 70, 24, 14, 90, 86}, {D_CLAP,2000, 0, 10, 16,100, 90}, {D_ZAP,3000, 10, 10, 4, 30, 56},
  {D_ZAP,2400, 14, 60, 18, 60, 52}, {D_ZAP,120, 50, 70, 30, 40, 80}, {D_ZAP,400,120, 60, 24,100, 66}, {D_ZAP,1200, 90,220, 90,127, 54}},
 {{D_KICK, 44, 40, 30, 34,127,120}, {D_SNARE,150, 4, 30, 24,127,104}, {D_CRASH,300, 0, 0, 16, 40, 76}, {D_HAT,280, 0, 0,  6, 60, 72},
  {D_HAT, 240, 0, 0, 30, 60, 64}, {D_COW,180, 0, 0, 40,127, 76}, {D_COW,930, 0, 0, 30,127, 56}, {D_CRASH,210,0, 0,150, 60, 66}},
 {{D_KICK, 60, 50, 16, 18,110,112}, {D_GLITCH,900,0, 0, 12, 60, 80}, {D_GLITCH,2200,0,0, 9,100, 76}, {D_GLITCH,6000,0,0, 3,120, 56},
  {D_GLITCH,5000,0,0, 14,120, 50}, {D_GLITCH,240,0, 0, 20, 20, 84}, {D_GLITCH,1500,0,0, 16, 80, 70}, {D_GLITCH,3000,0,0, 60,127, 54}},
 {{D_KICK, 45, 24, 40, 60, 20,122}, {D_SNARE,260, 3, 24, 32, 60, 88}, {D_CLAP, 800, 0, 10, 40, 40, 90}, {D_HAT,700, 0, 0,  6, 60, 62},
  {D_HAT, 700, 0, 0, 50, 60, 54}, {D_TOM, 74, 8, 90, 60, 10, 98}, {D_ZAP,640, 24,120, 50, 20, 60}, {D_CRASH,640,0, 0,200, 90, 52}},
 {{D_KICK, 52, 16, 20, 20, 10,116}, {D_CLAP, 600, 0, 10, 12, 30, 92}, {D_SNARE,340, 2, 10, 6, 20, 84}, {D_HAT,380, 0, 0,  3, 40, 60},
  {D_HAT, 380, 0, 0, 14, 40, 54}, {D_TOM,220, 6, 20, 14, 10, 84}, {D_TOM,520, 4, 10, 8, 10, 74}, {D_CRASH,900,0, 0, 90, 30, 46}},
 {{D_KICK, 38, 90, 60, 80, 70,124}, {D_ZAP, 160,100, 60, 40,110, 88}, {D_CLAP, 500, 0, 10, 60, 90, 96}, {D_GLITCH,8000,0,0, 4, 90, 50},
  {D_CRASH,700, 0, 0, 40,110, 50}, {D_TOM, 52, 20,160, 90, 20,104}, {D_ZAP,1600,40,200, 60,127, 54}, {D_CRASH,160,0, 0,240, 50, 62}},
 {{D_KICK, 56, 70, 16, 24,127,118}, {D_SNARE,180,20, 14, 18,127,100}, {D_COW, 300, 0, 0, 16,127, 80}, {D_HAT,900, 0, 0,  4,120, 64},
  {D_ZAP,2000, 30, 90, 20,100, 50}, {D_COW, 90, 0, 0, 50,127, 92}, {D_GLITCH,700,0, 0, 30,127, 72}, {D_ZAP,300,120,240, 80,127, 60}},
};
void eng_kit(int n) { sb.kit = (uint8_t)((n % NKIT + NKIT) % NKIT); sb.patch[T_DRUM][P_PRE] = sb.kit; }
typedef struct {
    uint8_t on, burst;
    float ph[4], env, pe, vel, s1, s2, s3, hold, cnt, k, pk;
    uint32_t t;
} Drum;
static Drum dr[NLANE];
static uint8_t roll_on[NLANE];

static void d_hit(int l, int vel)
{
    Drum *d = &dr[l];
    const DrumDef *k = &KIT[sb.kit][l];
    const uint8_t *ln = sb.lane[l];
    float dec = (float)k->dec * 0.01f * fm_exp2f(((float)ln[L_DEC] - 64.0f) * (1.0f / 24.0f)) * 0.36f;
    if (d->env < 0.02f || k->type != D_KICK)
        d->ph[0] = d->ph[1] = d->ph[2] = d->ph[3] = 0.0f;
    d->on = 1;
    d->vel = 0.2f + 0.8f * (float)vel * (1.0f / 127.0f);
    d->env = d->pe = 1.0f;
    d->t = 0;
    d->burst = 0;
    d->cnt = 1.0f;
    d->k = fm_expf(-1.0f / (SRATE * dec));
    d->pk = k->pdec ? fm_expf(-1.0f / (SRATE * 0.001f * (float)k->pdec)) : 0.0f;
    if (l == 3)
        dr[4].k = fm_expf(-1.0f / (SRATE * 0.004f));        /* closed chokes open */
    if (l == 0) { pump = 1.0f; mt.kick = 1.0f; mt.kicks++; }
    mt.hits[T_DRUM]++;
    mt.lane[l] = 1.0f;
    if (sb.midiout) {
        static const uint8_t GM[NLANE] = {36, 38, 39, 42, 46, 45, 56, 49};
        midi3(0x99u, GM[l], (uint32_t)clamp(vel, 1, 127));
        midi3(0x89u, GM[l], 0);
    }
}

static void drum_render(int l)
{
    static const float PANR[NLANE] = {0.5f, 0.5f, 0.46f, 0.6f, 0.62f, 0.38f, 0.3f, 0.66f};
    Drum *d = &dr[l];
    const DrumDef *k = &KIT[sb.kit][l];
    const uint8_t *ln = sb.lane[l], *p = sb.patch[T_DRUM];
    float f = (float)k->f0 * fm_exp2f(((float)ln[L_TUNE] - 64.0f) * (1.0f / 32.0f)) * (1.0f / SRATE);
    float tone = fm_clampf((float)k->tone * (1.0f / 127.0f) + ((float)ln[L_TONE] - 64.0f) * (1.0f / 64.0f), 0.0f, 1.0f);
    float env = d->env, pe = d->pe, kk = d->k, pk = d->pk, swp = (float)k->swp * 0.125f, m = 0.0f, g, gl, gr, grv, gd;
    int i;
    switch (k->type) {
    case D_KICK: {
        float p1 = d->ph[0], dg = 1.0f + 5.0f * tone * tone, ck = 0.25f + 0.5f * tone;
        for (i = 0; i < CH; i++) {
            vb[i] = soft((osc_sin(p1) + ck * pe * pe * nz()) * dg) * env;
            p1 = wrap1(p1 + f * (1.0f + swp * pe * pe));
            env *= kk; pe *= pk;
        }
        d->ph[0] = p1;
        break; }
    case D_SNARE: {
        float p1 = d->ph[0], p2 = d->ph[1], s1 = d->s1, s2 = d->s2;
        for (i = 0; i < CH; i++) {
            float n = nz(), h;
            s1 += (n - s1) * (0.25f + 0.5f * tone); s2 += (s1 - s2) * 0.12f;
            h = s1 - s2;
            vb[i] = (0.55f * osc_sin(p1) + 0.3f * osc_sin(p2)) * env * env + h * env * (0.6f + 0.9f * tone);
            p1 = wrap1(p1 + f * (1.0f + swp * pe * 0.3f)); p2 = wrap1(p2 + f * 1.62f);
            env *= kk; pe *= pk;
        }
        d->ph[0] = p1; d->ph[1] = p2; d->s1 = s1; d->s2 = s2;
        break; }
    case D_CLAP: {
        float gg = fm_tanf(FM_PI * fm_minf(f, 0.3f)), q = 0.5f, a = 1.0f / (1.0f + gg * (gg + q)), s1 = d->s1, s2 = d->s2;
        for (i = 0; i < CH; i++) {
            float n = nz(), v3 = n - s2, v1 = a * s1 + gg * a * v3, v2 = s2 + gg * v1, e;
            uint32_t tt = d->t + (uint32_t)i;
            s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2;
            if (tt < 1320u) { float w = (float)(tt % 440u) * (1.0f / 440.0f); e = (1.0f - w) * (1.0f - w); }
            else { e = env; env *= kk; }
            vb[i] = (v1 * 1.3f + (n - v2) * 0.12f * tone) * e;
        }
        d->s1 = s1; d->s2 = s2;
        break; }
    case D_HAT: case D_CRASH: {
        float p1 = d->ph[0], p2 = d->ph[1], p3 = d->ph[2], p4 = d->ph[3], s1 = d->s1, s2 = d->s2, nm = k->type == D_CRASH ? 0.9f : 0.5f;
        float hp = 0.55f - 0.3f * tone;
        for (i = 0; i < CH; i++) {
            float x = (p1 < 0.5f ? 0.25f : -0.25f) + (p2 < 0.5f ? 0.25f : -0.25f) + (p3 < 0.5f ? 0.25f : -0.25f) + (p4 < 0.5f ? 0.25f : -0.25f);
            x += nm * nz();
            s1 += (x - s1) * (1.0f - hp); x -= s1;
            s2 += (x - s2) * (1.0f - hp); x -= s2;
            vb[i] = x * env * 1.9f;
            p1 = wrap1(p1 + f * 4.0f); p2 = wrap1(p2 + f * 5.37f); p3 = wrap1(p3 + f * 6.77f); p4 = wrap1(p4 + f * 9.23f);
            env *= kk;
        }
        d->ph[0] = p1; d->ph[1] = p2; d->ph[2] = p3; d->ph[3] = p4; d->s1 = s1; d->s2 = s2;
        break; }
    case D_TOM: {
        float p1 = d->ph[0];
        for (i = 0; i < CH; i++) {
            vb[i] = (osc_sin(p1) + tone * pe * nz()) * env;
            p1 = wrap1(p1 + f * (1.0f + swp * pe));
            env *= kk; pe *= pk;
        }
        d->ph[0] = p1;
        break; }
    case D_ZAP: {
        float p1 = d->ph[0], p2 = d->ph[1], ix = 0.5f * tone;
        for (i = 0; i < CH; i++) {
            float ff = fm_minf(f * (1.0f + swp * pe), 0.45f);
            vb[i] = osc_sin(wrap1(p1 + 2.0f + ix * osc_sin(p2))) * env;
            p1 = wrap1(p1 + ff); p2 = wrap1(p2 + ff * 0.51f);
            env *= kk; pe *= pk;
        }
        d->ph[0] = p1; d->ph[1] = p2;
        break; }
    case D_COW: {
        float p1 = d->ph[0], p2 = d->ph[1], s1 = d->s1;
        for (i = 0; i < CH; i++) {
            float x = (p1 < 0.5f ? 0.5f : -0.5f) + (p2 < 0.5f ? 0.5f : -0.5f);
            if (tone > 0.8f) x *= (p1 < 0.25f ? 1.0f : -1.0f);
            s1 += (x - s1) * (0.12f + 0.4f * tone);
            vb[i] = (x - s1 * 0.4f) * env * env;
            p1 = wrap1(p1 + f); p2 = wrap1(p2 + f * 1.48f);
            env *= kk;
        }
        d->ph[0] = p1; d->ph[1] = p2; d->s1 = s1;
        break; }
    default: {                           /* GLITCH: random levels and rates, held */
        float c = d->cnt, h = d->hold, st = d->s3;
        for (i = 0; i < CH; i++) {
            if ((c += st + f * 0.5f) >= 1.0f) { c -= (float)(int32_t)c; h = nz() > 0.0f ? 0.8f : -0.8f; st = f * (0.2f + tone * 2.0f * fm_fabsf(nz())); }
            vb[i] = h * env;
            env *= kk;
        }
        d->cnt = c; d->hold = h; d->s3 = st;
        break; }
    }
    d->t += CH;
    d->env = env; d->pe = pe;
    if (env < 0.0008f && d->t > 1400u) { d->on = 0; d->s1 = d->s2 = 0.0f; }
    g = (float)ln[L_LVL] * (1.0f / 100.0f) * (float)k->lvl * (1.0f / 127.0f) * (float)p[P_LVL] * (1.0f / 127.0f) * d->vel * (l == 0 ? 0.80f : 0.52f);
    gr = g * fm_sqrtf(PANR[l]) * 1.41f; gl = g * fm_sqrtf(1.0f - PANR[l]) * 1.41f;
    grv = l == 0 ? 0.0f : g * (float)p[P_REV] * (0.9f / 127.0f);
    gd = l == 0 ? 0.0f : g * (float)p[P_DLY] * (0.9f / 127.0f);
    for (i = 0; i < CH; i++) {
        float x = vb[i];
        mixl[i] += x * gl; mixr[i] += x * gr; rsnd[i] += x * grv; dsnd[i] += x * gd;
        if (x > m) m = x;
    }
    if (m * g * 1.6f > trk_pk[T_DRUM]) trk_pk[T_DRUM] = m * g * 1.6f;
}

/* ---------------------------------------------------------- transport --- */
static float step_ph;            /* 0..1 in the current step */
static int cur_step, cur_pat, chain_pos;
static volatile int want_play = -1, want_pat = -1, want_off;
static uint8_t skip_t[NTRK], skip_l[NLANE];      /* a step just recorded early is not played twice: step + 1 */
static uint8_t rec_step[NTRK];                   /* the step a live note was written to, + 1 */
static float rec_at[NTRK];
static uint8_t clk;

typedef struct { uint8_t t, n, v, f; } Ev;
static Ev evq[32];
static volatile uint32_t ev_w, ev_r;
static void ev_put(int t, int n, int v, int f)
{
    uint32_t w = ev_w;
    if (w - ev_r >= 32u) return;
    evq[w & 31u].t = (uint8_t)t; evq[w & 31u].n = (uint8_t)n; evq[w & 31u].v = (uint8_t)v; evq[w & 31u].f = (uint8_t)f;
    ev_w = w + 1u;
}
void eng_note(int t, int n, int v, int f) { ev_put(t, n, v, f); }
void eng_roll(int l, int on) { roll_on[l] = (uint8_t)on; }
void eng_play(int on) { want_play = on; }
void eng_rec(int on) { mt.rec = (uint8_t)on; }
void eng_launch(int p) { want_pat = p; }
void eng_alloff(void) { want_off = 1; }

static float step_frames(void) { return SRATE * 15.0f / (float)sb.bpm; }
static int chance(int c) { return c == 0 || (xr(&rng) >> 8 & 3u) >= (uint32_t)c; }

static void arp_set(int t, const uint8_t *n, int c, int vel, int32_t left)
{
    Arp *a = &arp[t];
    int i, j;
    for (i = 0; i < c && i < 8; i++) a->n[i] = n[i];
    c = i;
    for (i = 1; i < c; i++)              /* low to high */
        for (j = i; j && a->n[j] < a->n[j - 1]; j--) { uint8_t x = a->n[j]; a->n[j] = a->n[j - 1]; a->n[j - 1] = x; }
    a->c = (uint8_t)c; a->vel = (uint8_t)vel; a->left = left;
}

/* a note, or the chord it stands for, to its voices or its arpeggiator */
static void play_note(int t, int note, int vel, int flav, int32_t left, int seq, int slide)
{
    uint8_t c[4];
    int n = 1, i;
    c[0] = (uint8_t)note;
    if (t == T_CHORD)
        n = eng_chord(note, flav, c);
    if (sb.patch[t][P_ARP] && seq) { arp_set(t, c, n, vel, left); return; }
    for (i = 0; i < n; i++)
        v_start(t, c[i], vel, left, seq, slide);
}
static void arp_from_held(int t)
{
    uint8_t n[8], c4[4];
    int c = 0, i, j, k;
    for (i = 0; i < held[t].c; i++) {
        if (t == T_CHORD) {
            k = eng_chord(held[t].n[i], held[t].f[i], c4);
            for (j = 0; j < k && c < 8; j++) n[c++] = c4[j];
        } else if (c < 8)
            n[c++] = held[t].n[i];
    }
    arp[t].quiet = quiet;
    if (c) arp_set(t, n, c, held[t].v[held[t].c - 1], 0);
    else arp[t].c = 0;
}

static void live_event(const Ev *e)
{
    int t = e->t, i, j;
    Stack *h = &held[t];
    Pattern *p = &sa.pat[cur_pat];
    int near = (cur_step + (step_ph > 0.55f)) % NSTEP;
    if (t == T_DRUM) {
        if (!e->v) return;
        d_hit(e->n % NLANE, e->v);
        if (mt.rec && mt.playing) {
            p->d[e->n % NLANE][near] = e->v > 100 ? 3 : e->v > 50 ? 2 : 1;
            if (near != cur_step) skip_l[e->n % NLANE] = (uint8_t)(near + 1);
        }
        return;
    }
    if (e->v) {
        for (i = 0; i < h->c && h->n[i] != e->n; i++) ;
        if (i == h->c) { if (h->c == 8) return; h->c++; }
        h->n[i] = e->n; h->v[i] = e->v; h->f[i] = e->f;
        if (sb.patch[t][P_ARP]) arp_from_held(t);
        else play_note(t, e->n, e->v, e->f, 0, 0, h->c > 1);
        if (mt.rec && mt.playing) {
            Step *s = &p->s[t - 1][near];
            s->note = (uint8_t)clamp(e->n - root_note() + 64, 1, 127);
            s->vel = e->v; s->lf = (uint8_t)(e->f << 4); s->rp = h->c > 1 ? 16u : 0u;
            rec_step[t] = (uint8_t)(near + 1);
            rec_at[t] = song_pos;
            if (near != cur_step) skip_t[t] = (uint8_t)(near + 1);
        }
    } else {
        int f = 0;
        for (i = 0; i < h->c; i++)
            if (h->n[i] == e->n) {
                f = h->f[i];
                for (j = i; j + 1 < h->c; j++) { h->n[j] = h->n[j + 1]; h->v[j] = h->v[j + 1]; h->f[j] = h->f[j + 1]; }
                h->c--;
                break;
            }
        if (sb.patch[t][P_ARP]) arp_from_held(t);
        if (t == T_CHORD) {
            uint8_t c[4];
            int n = eng_chord(e->n, f, c);
            for (i = 0; i < n; i++) v_off(t, c[i], 0);
        } else {
            v_off(t, e->n, 0);
            if (h->c && V0[t + 1] - V0[t] == 1 && !sb.patch[t][P_ARP])          /* mono: back to the key still held */
                play_note(t, h->n[h->c - 1], h->v[h->c - 1], 0, 0, 0, 1);
        }
        if (rec_step[t]) {
            float l = song_pos - rec_at[t];
            if (l < 0.0f) l += 128.0f;
            p->s[t - 1][rec_step[t] - 1].lf = (uint8_t)((p->s[t - 1][rec_step[t] - 1].lf & 0xF0u) | (uint32_t)(clamp((int)(l + 0.5f), 1, 16) - 1));
            rec_step[t] = 0;
        }
    }
}

/* the events of the current step whose time falls in [a, b) */
static void seq_span(float a, float b)
{
    const Pattern *p = &sa.pat[cur_pat];
    float off = (cur_step & 1) ? (float)sb.swing * (0.5f / 100.0f) : 0.0f, sf = step_frames();
    int l, t, k;
    for (l = 0; l < NLANE; l++) {
        uint32_t d = p->d[l][cur_step], r = (d >> 2 & 3u) + 1u;
        if (!(d & 3u) || (sb.patch[T_DRUM][P_MUTE] >> l & 1u)) continue;
        if (skip_l[l] == cur_step + 1) { if (b >= 1.0f) skip_l[l] = 0; continue; }
        for (k = 0; k < (int)r; k++) {
            float at = off + (1.0f - off) * (float)k / (float)r;
            if (at >= a && at < b && chance((int)(d >> 4 & 3u))) {
                static const uint8_t LV[4] = {0, 54, 92, 127};
                if (!sb.patch[T_DRUM][P_RSV]) d_hit(l, LV[d & 3u] - k * 8);
            }
        }
    }
    for (t = 1; t < NTRK; t++) {
        const Step *s = &p->s[t - 1][cur_step];
        uint32_t r = (s->rp & 3u) + 1u;
        if (!s->note || sb.patch[t][P_MUTE]) continue;
        if (skip_t[t] == cur_step + 1) { if (b >= 1.0f) skip_t[t] = 0; continue; }
        for (k = 0; k < (int)r; k++) {
            float at = off + (1.0f - off) * (float)k / (float)r;
            if (at >= a && at < b && chance((int)(s->rp >> 2 & 3u))) {
                int n = eng_snap(clamp((int)s->note - 64 + root_note(), 12, 120));
                float len = r > 1u ? 0.7f / (float)r : (float)(s->lf & 15u) + ((s->rp & 16u) ? 1.05f : 0.82f);
                play_note(t, n, clamp((int)s->vel - k * 10, 1, 127), clamp(s->lf >> 4, 0, NFLAV - 1), (int32_t)(len * sf), 1, s->rp >> 4 & 1);
            }
        }
    }
}

static void bar_start(void)
{
    mt.bar++;
    if (want_pat >= 0) { cur_pat = want_pat; want_pat = -1; }
    else if (sb.chain_on && sb.chain_len) {
        chain_pos = (chain_pos + 1) % sb.chain_len;
        cur_pat = sb.chain[chain_pos] % NPAT;
    }
}
static void click(int hi);
static void all_off(void)
{
    int i;
    for (i = 0; i < NVOICE; i++) v_release(&vo[i]);
    for (i = 0; i < NTRK; i++) { arp[i].c = 0; held[i].c = 0; rec_step[i] = 0; skip_t[i] = 0; }
    for (i = 0; i < NLANE; i++) { skip_l[i] = 0; roll_on[i] = 0; }
}

static const float ARPR[NARPR] = {0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};   /* notes a step */
static void arps(float p0, float p1)
{
    int t, l;
    for (t = 1; t < NTRK; t++) {
        Arp *a = &arp[t];
        const uint8_t *p = sb.patch[t];
        float r;
        int32_t i1;
        if (a->left > 0 && (a->left -= CH) <= 0) { a->c = 0; a->left = 0; if (held[t].c && p[P_ARP]) arp_from_held(t); }
        if (!p[P_ARP]) { a->c = 0; continue; }
        r = ARPR[p[P_ARPR] % NARPR];
        i1 = (int32_t)(p1 * r);
        if (!a->c) { a->last = -1; a->idx = 0; continue; }
        if (a->last < 0 || i1 != (int32_t)(p0 * r)) {
            int oc = p[P_ARPO] + 1, n = a->c * oc, i = a->idx, note;
            a->last = 1;
            switch (p[P_ARP]) {
            case 1: i %= n; break;
            case 2: i = n - 1 - i % n; break;
            case 3: { int m = n > 1 ? 2 * n - 2 : 1; i %= m; if (i >= n) i = m - i; break; }
            case 4: i = (int)(xr(&rng) >> 8) % n; break;
            default: i = (i & 1) ? (i / 2 + 1) % n : 0; break;      /* PEDAL: the low note between the others */
            }
            a->idx++;
            note = a->n[i % a->c] + 12 * (i / a->c);
            quiet = a->left ? 0u : a->quiet;
            if (note <= 120)
                v_start(t, note, a->vel, (int32_t)(step_frames() / r * (0.1f + 0.9f * (float)p[P_ARPG] * (1.0f / 127.0f))), 1, 0);
        }
    }
    quiet = 0;
    for (l = 0; l < NLANE; l++)          /* drum rolls held on the keys: 1/32, the hats 1/64 at full lean */
        if (roll_on[l] && (int32_t)(p1 * 2.0f) != (int32_t)(p0 * 2.0f)) {
            d_hit(l, ((int32_t)(p1 * 2.0f) & 1) ? 74 : 108);
            if (mt.rec && mt.playing) sa.pat[cur_pat].d[l][cur_step] = 2u | 1u << 2;
        }
}

/* ------------------------------------------------------------ effects --- */
#define DLEN 20480u
#define RLEN 16384u
static int16_t dl[DLEN][2] PLAT_POOL, ring[RLEN][2] PLAT_POOL;
static uint32_t dw, rw;
static float dlp0, dlp1, dread = 9000.0f;
#define RV0 1553
#define RV1 1907
#define RV2 2251
#define RV3 2797
static float rv0[RV0] PLAT_POOL, rv1[RV1] PLAT_POOL, rv2[RV2] PLAT_POOL, rv3[RV3] PLAT_POOL;
static float shb[1024] PLAT_POOL, cmb[2][1024] PLAT_POOL;
static float sh_ph, sh_lp;
static uint32_t sh_w;
static float ap0[225] PLAT_POOL, ap1[556] PLAT_POOL;
static uint32_t ri0, ri1, ri2, ri3, ra0, ra1;
static float rl0, rl1, rl2, rl3;
static float mf1l, mf2l, mf1r, mf2r, mfc = 1.0f, hfc, crush_c, crush_l, crush_r, limg = 1.0f, click_e, click_p, click_f = 1500.0f;
static uint32_t fx_prev, st_len, st_pos, st_start, mayhem;
static float tape_pos, tape_rate, rev_pos, sweep, rise_ph, rise_t, warp_ph, oct_ph, out_gain;
static int32_t rev_cnt;
static uint32_t scope_i, scope_dec;
static float scope_pk;

static void click(int hi) { click_e = 1.0f; click_f = hi ? 2200.0f : 1400.0f; click_p = 0.0f; }

static void fx_sends(int echo)
{
    float fb = 0.05f + 0.85f * (float)sb.fxk[1] * (1.0f / 127.0f), tgt = 3.0f * step_frames(), size = 0.62f + 0.36f * (float)sb.fxk[2] * (1.0f / 127.0f);
    float shm = (float)sb.shimmer * (0.42f / 127.0f);
    int i;
    if (fx_prev & (1u << FX_SHIM | 1u << FX_NOVA)) { shm = 0.42f; if (size < 0.93f) size = 0.93f; }
    if (fx_prev & 1u << FX_HOLE) size = 0.97f;
    if (shm > 0.0f && size > 0.95f) size = 0.95f;
    if (echo && fb < 0.7f) fb = 0.7f;
    while (tgt > (float)(DLEN - 64u)) tgt *= 0.5f;
    if (fm_fabsf(tgt - dread) > 4000.0f) dread = tgt;
    for (i = 0; i < CH; i++) {
        /* ping-pong, a dotted eighth */
        uint32_t rd;
        float a, b, in, x0, x1, x2, x3, h, wl, wr;
        dread += (tgt - dread) * 0.0004f;
        rd = dw + DLEN - (uint32_t)dread;
        if (rd >= DLEN) rd -= DLEN;
        a = (float)dl[rd][0]; b = (float)dl[rd][1];
        dlp0 += (a - dlp0) * 0.45f; dlp1 += (b - dlp1) * 0.45f;
        dl[dw][0] = (int16_t)sat16(dsnd[i] * 16000.0f + dlp1 * fb);
        dl[dw][1] = (int16_t)sat16(dlp0 * fb * 1.02f);
        if (++dw >= DLEN) dw = 0;
        a *= 1.0f / 16000.0f; b *= 1.0f / 16000.0f;
        mixl[i] += a; mixr[i] += b;
        /* a four-line feedback network behind two allpasses */
        in = rsnd[i] + 0.12f * (a + b);
        if (shm > 0.0f) {                /* the tail, an octave up, into the reverb again */
            float o2 = sh_ph < 0.5f ? sh_ph + 0.5f : sh_ph - 0.5f, w = 1.0f - fm_fabsf(2.0f * sh_ph - 1.0f);
            uint32_t g0 = (sh_w + 1024u - 2u - (uint32_t)(sh_ph * 1000.0f)) & 1023u, g1 = (sh_w + 1024u - 2u - (uint32_t)(o2 * 1000.0f)) & 1023u;
            h = shb[g0] * w + shb[g1] * (1.0f - w);
            sh_lp += (h - sh_lp) * 0.5f;
            in += fm_clampf(sh_lp * shm, -1.0f, 1.0f);
            if ((sh_ph -= 0.001f) < 0.0f) sh_ph += 1.0f;
        }
        h = ap0[ra0]; x0 = in - 0.62f * h; ap0[ra0] = x0; in = h + 0.62f * x0; if (++ra0 >= 225u) ra0 = 0;
        h = ap1[ra1]; x0 = in - 0.58f * h; ap1[ra1] = x0; in = h + 0.58f * x0; if (++ra1 >= 556u) ra1 = 0;
        x0 = rv0[ri0]; x1 = rv1[ri1]; x2 = rv2[ri2]; x3 = rv3[ri3];
        rl0 += (x0 - rl0) * 0.55f; rl1 += (x1 - rl1) * 0.5f; rl2 += (x2 - rl2) * 0.45f; rl3 += (x3 - rl3) * 0.4f;
        h = 0.5f * (rl0 + rl1 + rl2 + rl3);
        rv0[ri0] = in + (rl0 - h) * size + 1e-15f; rv1[ri1] = in + (rl1 - h) * size; rv2[ri2] = -in + (rl2 - h) * size; rv3[ri3] = in + (rl3 - h) * size;
        if (++ri0 >= RV0) ri0 = 0;
        if (++ri1 >= RV1) ri1 = 0;
        if (++ri2 >= RV2) ri2 = 0;
        if (++ri3 >= RV3) ri3 = 0;
        wl = x0 + 0.7f * x2; wr = x1 + 0.7f * x3;
        shb[sh_w] = 0.5f * (wl + wr); sh_w = (sh_w + 1u) & 1023u;
        mixl[i] += wl * 0.55f; mixr[i] += wr * 0.55f;
    }
}

static inline float ring_at(float pos, int c)
{
    uint32_t i = (uint32_t)pos, j = (i + 1u) & (RLEN - 1u);
    float f = pos - (float)i, a = (float)ring[i & (RLEN - 1u)][c], b = (float)ring[j][c];
    return (a + (b - a) * f) * (1.0f / 24000.0f);
}

/* the ring read at another speed: two grains under crossed windows. r: 0.5 an octave down, 2 an octave up */
static void fx_pitch(float r)
{
    int i;
    float st = (1.0f - r) * (1.0f / 1500.0f);
    for (i = 0; i < CH; i++) {
        float w = 1.0f - fm_fabsf(2.0f * oct_ph - 1.0f), o2 = oct_ph < 0.5f ? oct_ph + 0.5f : oct_ph - 0.5f;
        float now = (float)((rw + (uint32_t)i) & (RLEN - 1u)), a0 = now - 1.0f - 1500.0f * oct_ph, b0 = now - 1.0f - 1500.0f * o2;
        if (a0 < 0.0f) a0 += (float)RLEN;
        if (b0 < 0.0f) b0 += (float)RLEN;
        mixl[i] = ring_at(a0, 0) * w + ring_at(b0, 0) * (1.0f - w);
        mixr[i] = ring_at(a0, 1) * w + ring_at(b0, 1) * (1.0f - w);
        oct_ph += st;
        if (oct_ph >= 1.0f) oct_ph -= 1.0f;
        if (oct_ph < 0.0f) oct_ph += 1.0f;
    }
}
static float hole_t, nova_t, boom_e, boom_p, siren_p, ray_p, ray_e, ray_f, dop_g = 1.0f, dop_x, ap_z[2][4], ph_l, rob_p, scr_d;
static float cut_pos, cut_rate, cut_left, cut_len;
static struct { float pos, ph; } fz[3];
#define FXB(n) (1u << (n))
/* what plays the ring back instead of the music */
static void fx_tape(uint32_t fx, uint32_t on, float sf)
{
    int i, k;
    if (fx & FXB(FX_FREEZE)) {           /* the last moment, held: three long grains from anywhere in it */
        if (on & FXB(FX_FREEZE)) for (k = 0; k < 3; k++) { fz[k].ph = (float)k / 3.0f; fz[k].pos = (float)((rw + 4096u * (uint32_t)(k + 1)) & (RLEN - 1u)); }
        for (i = 0; i < CH; i++) {
            float l = 0.0f, r = 0.0f;
            for (k = 0; k < 3; k++) {
                float w = 1.0f - fm_fabsf(2.0f * fz[k].ph - 1.0f);
                l += ring_at(fz[k].pos, k == 1) * w; r += ring_at(fz[k].pos, k != 1) * w;
                if ((fz[k].pos += k == 2 ? 0.5f : 1.0f) >= (float)RLEN) fz[k].pos -= (float)RLEN;
                if ((fz[k].ph += 1.0f / 5000.0f) >= 1.0f) { fz[k].ph -= 1.0f; fz[k].pos = (float)((rw + 200u + (xr(&rng) >> 8) % (RLEN - 5400u)) & (RLEN - 1u)); }
            }
            mixl[i] = 0.8f * l; mixr[i] = 0.8f * r;
        }
    } else if (fx & (FXB(FX_SHUF) | FXB(FX_GLITCH))) {
        int gl = (fx & FXB(FX_GLITCH)) != 0;
        if (on & (FXB(FX_SHUF) | FXB(FX_GLITCH))) cut_left = 0.0f;
        for (i = 0; i < CH; i++) {
            float e, w;
            if (cut_left <= 0.0f) {      /* another slice, some backwards, some at double speed */
                uint32_t z = xr(&rng) >> 8;
                cut_len = gl ? 260.0f + (float)(z % 2600u) : fm_minf(sf * (z & 16u ? 0.5f : 1.0f), 8000.0f);
                cut_left = cut_len;
                cut_rate = (z >> 6 & 3u) == 0u ? -1.0f : (z >> 6 & 3u) == 1u && gl ? 2.0f : (z >> 8 & 7u) == 0u ? 0.5f : 1.0f;
                cut_pos = (float)((rw + (gl ? z % RLEN : (z % 4u) * (RLEN / 4u))) & (RLEN - 1u));
            }
            e = cut_left < cut_len - cut_left ? cut_left : cut_len - cut_left;
            w = e < 40.0f ? e * (1.0f / 40.0f) : 1.0f;
            mixl[i] = ring_at(cut_pos, 0) * w; mixr[i] = ring_at(cut_pos, 1) * w;
            cut_pos += cut_rate;
            if (cut_pos >= (float)RLEN) cut_pos -= (float)RLEN;
            if (cut_pos < 0.0f) cut_pos += (float)RLEN;
            cut_left -= 1.0f;
        }
    } else if (fx & FXB(FX_UP)) fx_pitch(2.0f);
    else if (fx & FXB(FX_FIFTH)) {       /* the fifth on top of the music, in tune with any key */
        float l[CH], r[CH];
        for (i = 0; i < CH; i++) { l[i] = mixl[i]; r[i] = mixr[i]; }
        fx_pitch(1.4983f);
        for (i = 0; i < CH; i++) { mixl[i] = 0.62f * (mixl[i] + l[i]); mixr[i] = 0.62f * (mixr[i] + r[i]); }
    } else if (fx & FXB(FX_HOLE)) {      /* everything falls: slower, darker, further away */
        hole_t = on & FXB(FX_HOLE) ? 0.0f : fm_minf(hole_t + (float)CH / (sf * 16.0f), 1.0f);
        fx_pitch(1.0f - 0.8f * hole_t);
        for (i = 0; i < CH; i++) { rsnd[i] += 0.2f * hole_t * mixl[i]; mixl[i] *= 1.0f - 0.35f * hole_t; mixr[i] *= 1.0f - 0.35f * hole_t; }
    } else if (fx & (FXB(FX_SCRATCH) | FXB(FX_DOPP))) {
        int dop = (fx & FXB(FX_DOPP)) != 0;
        float x = osc_sin(wrap1(song_pos * (dop ? 0.0625f : 0.25f))), td = dop ? 80.0f + 4200.0f * fm_fabsf(x) : 80.0f + 3600.0f * (0.5f + 0.5f * x);
        float tg = dop ? 1.25f / (1.0f + 2.2f * fm_fabsf(x)) : 1.0f, gl, gr;
        if (on & (FXB(FX_SCRATCH) | FXB(FX_DOPP))) scr_d = 80.0f;
        dop_x = dop ? x : 0.0f;
        gl = 1.0f - fm_maxf(dop_x, 0.0f) * 0.8f; gr = 1.0f + fm_minf(dop_x, 0.0f) * 0.8f;
        for (i = 0; i < CH; i++) {
            float q;
            scr_d += (td - scr_d) * 0.0012f; dop_g += (tg - dop_g) * 0.002f;
            q = (float)((rw + (uint32_t)i) & (RLEN - 1u)) - scr_d;
            if (q < 0.0f) q += (float)RLEN;
            mixl[i] = ring_at(q, 0) * dop_g * gl; mixr[i] = ring_at(q, 1) * dop_g * gr;
        }
    }
}
/* what colours the music, or adds to it */
static void fx_color(uint32_t fx, uint32_t on, uint32_t off, float sf)
{
    int i, k, s;
    if (fx & FXB(FX_PHASE)) {
        float a = 0.25f + 0.6f * (0.5f + 0.5f * osc_sin(wrap1(song_pos * 0.0625f)));
        for (s = 0; s < 2; s++) {
            float *m = s ? mixr : mixl, aa = s ? 1.1f - a : a;
            for (i = 0; i < CH; i++) {
                float x = m[i] + 0.55f * (s ? ph_l : ap_z[0][3]), y = x;
                for (k = 0; k < 4; k++) { float z = ap_z[s][k], o = z - aa * y; ap_z[s][k] = fm_clampf(y + aa * o, -4.0f, 4.0f); y = o; }
                m[i] = 0.6f * (m[i] + y);
            }
            ph_l = fm_clampf(ap_z[s][3], -1.0f, 1.0f) * 0.5f;
        }
    }
    if (fx & FXB(FX_ROBOT)) {
        float d = note_hz((float)root_note() - 12.0f) / SRATE;
        for (i = 0; i < CH; i++) { float m = osc_sin(rob_p); m = m > 0.0f ? 1.0f : 0.15f; mixl[i] *= m; mixr[i] *= m; rob_p = wrap1(rob_p + d); }
    }
    if (fx & FXB(FX_COMB)) {             /* the music rings a string tuned to the key */
        static uint32_t cw;
        float len = SRATE / note_hz((float)root_note());
        uint32_t l0 = (uint32_t)fm_minf(len, 1000.0f), l1 = (uint32_t)fm_minf(len * 0.6674f, 1000.0f);
        for (i = 0; i < CH; i++) {
            float a = cmb[0][(cw - l0) & 1023u], b = cmb[1][(cw - l1) & 1023u];
            cmb[0][cw & 1023u] = fm_clampf(mixl[i] * 0.3f + a * 0.94f, -2.0f, 2.0f);
            cmb[1][cw & 1023u] = fm_clampf(mixr[i] * 0.3f + b * 0.94f, -2.0f, 2.0f);
            cw++;
            mixl[i] = 0.35f * mixl[i] + 0.7f * a; mixr[i] = 0.35f * mixr[i] + 0.7f * b;
        }
    }
    if (fx & FXB(FX_PUMP)) {
        float u = wrap1(song_pos * 0.25f), g = fm_minf(u * 1.7f, 1.0f);
        static float pg;
        g *= g;
        for (i = 0; i < CH; i++) { pg += (g - pg) * 0.03f; mixl[i] *= pg; mixr[i] *= pg; }
    }
    if (fx & FXB(FX_SIREN)) {
        float u = 1.0f - fm_fabsf(2.0f * wrap1(song_pos * 0.125f) - 1.0f), d = 420.0f * fm_exp2f(1.6f * u) / SRATE;
        for (i = 0; i < CH; i++) { float x = soft(2.0f * osc_sin(siren_p)) * 0.16f; mixl[i] += x; mixr[i] += x * 0.7f; rsnd[i] += x * 0.4f; siren_p = wrap1(siren_p + d); }
    }
    if (fx & FXB(FX_RAY) && ((on & FXB(FX_RAY)) || (int32_t)(song_pos * 1.0f) != (int32_t)((song_pos + (float)CH / sf) * 1.0f))) {
        ray_e = 1.0f; ray_f = note_hz((float)(root_note() + 24 + deg_semi((int)((xr(&rng) >> 9) % 10u))));
    }
    if (ray_e > 0.001f)
        for (i = 0; i < CH; i++) {
            float x = osc_sin(ray_p) * ray_e * 0.24f;
            mixl[i] += x; mixr[i] += x; dsnd[i] += x * 0.5f;
            ray_p = wrap1(ray_p + ray_f * (0.4f + 3.0f * ray_e * ray_e) / SRATE); ray_e *= 0.99945f;
        }
    if (fx & FXB(FX_NOVA)) {             /* it gathers while held, and goes off when let go */
        static float q[3];
        nova_t = on & FXB(FX_NOVA) ? 0.0f : fm_minf(nova_t + (float)CH / (sf * 32.0f), 1.0f);
        for (i = 0; i < CH; i++) {
            float x = 0.0f;
            for (k = 0; k < 3; k++) { x += 2.0f * q[k] - 1.0f; q[k] = wrap1(q[k] + (60.0f + 900.0f * nova_t * nova_t) * (1.0f + 0.013f * (float)k) / SRATE); }
            x = (x * 0.05f + nz() * 0.10f * nova_t) * (0.2f + nova_t);
            mixl[i] = mixl[i] * (1.0f - 0.6f * nova_t) + x; mixr[i] = mixr[i] * (1.0f - 0.6f * nova_t) + x;
        }
    }
    if (off & FXB(FX_NOVA)) { boom_e = 0.35f + 0.65f * nova_t; boom_p = 0.0f; mt.nova++; }
    if (boom_e > 0.001f)
        for (i = 0; i < CH; i++) {
            float x = soft(osc_sin(boom_p) * 1.6f) * boom_e * 0.7f, n = nz() * boom_e * boom_e * boom_e * 0.4f;
            mixl[i] += x + n; mixr[i] += x - n; rsnd[i] += 0.3f * n;
            boom_p = wrap1(boom_p + (27.0f + 130.0f * boom_e * boom_e * boom_e) / SRATE); boom_e *= 0.99996f;
        }
}

static void fx_live(void)
{
    uint32_t fx = fx_held, on, off, i;
    float sf = step_frames(), c, g, k, a, crush;
    if (fx & 1u << FX_MAYHEM) {          /* another effect every sixteenth */
        static const uint8_t PICK[20] = {FX_ST8, FX_ST16, FX_ST32, FX_ST64, FX_TAPE, FX_REV, FX_CRUSH, FX_GATE, FX_WARP, FX_OCT, FX_ST16, FX_HP,
                                         FX_ROBOT, FX_UP, FX_SCRATCH, FX_SHUF, FX_GLITCH, FX_GLITCH, FX_COMB, FX_RAY};
        static int32_t ms = -1;
        if ((int32_t)song_pos != ms) { ms = (int32_t)song_pos; mayhem = 1u << PICK[(xr(&rng) >> 9) % 20u] | ((xr(&rng) >> 9 & 3u) ? 0u : 1u << FX_CRUSH); }
        fx = (fx & ~(1u << FX_MAYHEM)) | mayhem;
    }
    mt.fx_now = fx != 0;
    on = fx & ~fx_prev;
    off = fx_prev & ~fx;
    fx_prev = fx;
    if (fx & 15u) {
        uint32_t s = fx & 8u ? 3u : fx & 4u ? 2u : fx & 2u ? 1u : 0u, len;
        float l = sf * 2.0f / (float)(1u << s);
        while (l > (float)(RLEN - 256u)) l *= 0.5f;
        len = (uint32_t)l;
        if (on & 15u || !st_len) {
            if (!st_len) st_start = (rw + RLEN - len) & (RLEN - 1u);
            st_len = len;
            st_pos = 0;
        }
        for (i = 0; i < CH; i++) {       /* the last slice again and again, its edges faded */
            uint32_t r = (st_start + st_pos) & (RLEN - 1u), e = st_len - st_pos < st_pos ? st_len - st_pos : st_pos;
            float w = e < 48u ? (float)e * (1.0f / 48.0f) : 1.0f;
            mixl[i] = (float)ring[r][0] * (1.0f / 24000.0f) * w;
            mixr[i] = (float)ring[r][1] * (1.0f / 24000.0f) * w;
            if (++st_pos >= st_len) st_pos = 0;
        }
    } else {
        int still = (fx & (FXB(FX_FREEZE) | FXB(FX_SHUF) | FXB(FX_GLITCH))) != 0;       /* these play what was, and it stays */
        st_len = 0;
        if (!still) for (i = 0; i < CH; i++) {
            ring[(rw + i) & (RLEN - 1u)][0] = (int16_t)sat16(mixl[i] * 24000.0f);
            ring[(rw + i) & (RLEN - 1u)][1] = (int16_t)sat16(mixr[i] * 24000.0f);
        }
        if (fx & 1u << FX_TAPE) {
            if (on & 1u << FX_TAPE) { tape_pos = (float)rw; tape_rate = 1.0f; }
            for (i = 0; i < CH; i++) {
                float gg = tape_rate < 0.15f ? tape_rate * 6.67f : 1.0f;
                mixl[i] = ring_at(tape_pos, 0) * gg; mixr[i] = ring_at(tape_pos, 1) * gg;
                tape_pos += tape_rate;
                if (tape_pos >= (float)RLEN) tape_pos -= (float)RLEN;
                tape_rate -= 1.0f / 30000.0f;
                if (tape_rate < 0.0f) tape_rate = 0.0f;
            }
        } else if (fx & 1u << FX_REV) {
            int32_t seg = (int32_t)(sf * 2.0f);
            while (seg * 2 > (int32_t)RLEN - 256) seg /= 2;
            if (on & 1u << FX_REV) rev_cnt = 0;
            for (i = 0; i < CH; i++) {
                int32_t e;
                float w;
                if (rev_cnt <= 0) { rev_cnt = seg; rev_pos = (float)((rw + i) & (RLEN - 1u)); }
                e = rev_cnt < seg - rev_cnt ? rev_cnt : seg - rev_cnt;
                w = e < 64 ? (float)e * (1.0f / 64.0f) : 1.0f;
                mixl[i] = ring_at(rev_pos, 0) * w; mixr[i] = ring_at(rev_pos, 1) * w;
                rev_pos -= 1.0f;
                if (rev_pos < 0.0f) rev_pos += (float)RLEN;
                rev_cnt--;
            }
        } else if (fx & 1u << FX_OCT) fx_pitch(0.5f);
        else fx_tape(fx, on, sf);
        if (fx & 1u << FX_WARP) {
            float dd = 60.0f + 420.0f * (0.5f + 0.5f * osc_sin(warp_ph));
            static float dnow = 200.0f;
            if ((warp_ph += (float)CH / (sf * 16.0f)) >= 1.0f) warp_ph -= 1.0f;
            for (i = 0; i < CH; i++) {
                float q;
                dnow += (dd - dnow) * 0.004f;
                q = (float)((rw + i) & (RLEN - 1u)) - dnow;
                if (q < 0.0f) q += (float)RLEN;
                mixl[i] = 0.7f * (mixl[i] - ring_at(q, 0)); mixr[i] = 0.7f * (mixr[i] + ring_at(q, 1));
            }
        }
        if (!still) rw = (rw + CH) & (RLEN - 1u);
    }
    fx_color(fx, on, off, sf);
    /* the DJ filter: FILTER left of the middle closes a low-pass, right of it opens a high-pass; LP / HP sweeps */
    if (fx & (1u << FX_LP | 1u << FX_HP)) sweep = fm_minf(sweep + (float)CH / (sf * 16.0f), 1.0f);
    else sweep = fm_maxf(sweep - (float)CH / (sf * 1.0f), 0.0f);
    c = ((float)sb.fxk[0] - 64.0f) * (1.0f / 63.0f);
    if (fx & 1u << FX_HOLE) c = -0.85f * hole_t;
    if (fx & 1u << FX_LP) c = -sweep;
    if (fx & 1u << FX_HP) c = 0.2f + 0.75f * sweep;
    {
        float lpt = c < -0.02f ? 1.0f + c : 1.0f, hpt = c > 0.02f ? c : 0.0f;
        mfc += (lpt - mfc) * 0.06f; hfc += (hpt - hfc) * 0.06f;
    }
    if (mfc < 0.985f || hfc > 0.015f) {
        int hp = hfc > 0.015f;
        float fc = hp ? 24.0f * fm_exp2f(hfc * 8.2f) : 90.0f * fm_exp2f(mfc * 7.7f);
        g = fm_tanf(FM_PI * fm_minf(fc, 17000.0f) / SRATE); k = 0.75f; a = 1.0f / (1.0f + g * (g + k));
        for (i = 0; i < CH; i++) {
            float v3 = mixl[i] - mf2l, v1 = a * mf1l + g * a * v3, v2 = mf2l + g * v1;
            mf1l = 2.0f * v1 - mf1l; mf2l = 2.0f * v2 - mf2l;
            mixl[i] = hp ? mixl[i] - k * v1 - v2 : v2;
            v3 = mixr[i] - mf2r; v1 = a * mf1r + g * a * v3; v2 = mf2r + g * v1;
            mf1r = 2.0f * v1 - mf1r; mf2r = 2.0f * v2 - mf2r;
            mixr[i] = hp ? mixr[i] - k * v1 - v2 : v2;
        }
    } else
        mf1l = mf2l = mf1r = mf2r = 0.0f;
    crush = fx & 1u << FX_CRUSH ? 0.85f : (float)sb.fxk[3] * (1.0f / 127.0f);
    if (crush > 0.01f) {
        float st = fm_exp2f(-4.5f * crush), q = fm_exp2f(12.0f - 8.5f * crush), iq = 1.0f / q;
        for (i = 0; i < CH; i++) {
            if ((crush_c += st) >= 1.0f) {
                crush_c -= 1.0f;
                crush_l = fm_floorf(mixl[i] * q + 0.5f) * iq; crush_r = fm_floorf(mixr[i] * q + 0.5f) * iq;
            }
            mixl[i] = crush_l; mixr[i] = crush_r;
        }
    }
    {
        static float gg = 1.0f;
        float t = fx & 1u << FX_GATE ? (wrap1(song_pos) < 0.5f ? 1.0f : 0.0f) : 1.0f;
        if (gg < 0.999f || t < 1.0f)
            for (i = 0; i < CH; i++) { gg += (t - gg) * 0.02f; mixl[i] *= gg; mixr[i] *= gg; }
    }
    if (fx & (1u << FX_RISE | 1u << FX_DROP)) {
        if (on & (1u << FX_RISE | 1u << FX_DROP)) rise_t = 0.0f;
        rise_t = fm_minf(rise_t + (float)CH / (sf * (fx & 1u << FX_RISE ? 32.0f : 8.0f)), 1.0f);
        for (i = 0; i < CH; i++) {
            float x;
            if (fx & 1u << FX_RISE) {
                x = (2.0f * rise_ph - 1.0f) * 0.10f * rise_t + nz() * 0.16f * rise_t * rise_t;
                rise_ph = wrap1(rise_ph + (110.0f + 1300.0f * rise_t * rise_t) / SRATE);
            } else {
                x = osc_sin(rise_ph) * 0.32f * (1.0f - rise_t);
                rise_ph = wrap1(rise_ph + (40.0f + 3200.0f * (1.0f - rise_t) * (1.0f - rise_t) * (1.0f - rise_t)) / SRATE);
            }
            mixl[i] += x; mixr[i] += x;
        }
    }
}

/* ------------------------------------------------------------- render --- */
static void chunk(int32_t *lr, float gain)
{
    float dp = (float)CH / step_frames(), p0 = song_pos, p1, pk = 0.0f, lg;
    int i, t, nv = 0;
    for (i = 0; i < CH; i++) mixl[i] = mixr[i] = dsnd[i] = rsnd[i] = 0.0f;
    if (want_off) { want_off = 0; all_off(); }
    if (want_play >= 0) {
        int w = want_play;
        want_play = -1;
        if (w && !mt.playing) {
            cur_step = 0; step_ph = 0.0f; song_pos = p0 = 0.0f; clk = 0;
            chain_pos = 0;
            if (want_pat >= 0) { cur_pat = want_pat; want_pat = -1; }
            else if (sb.chain_on && sb.chain_len) cur_pat = sb.chain[0] % NPAT;
            for (i = 0; i < NTRK; i++) skip_t[i] = 0;
            for (i = 0; i < NLANE; i++) skip_l[i] = 0;
            mt.playing = 1; mt.bar = 0;
            if (sb.midiout) eng_midi_out(0x0Fu | 0xFAu << 8);
        } else if (!w && mt.playing) {
            mt.playing = 0; mt.rec = 0;
            all_off();
            if (sb.midiout) eng_midi_out(0x0Fu | 0xFCu << 8);
        }
    }
    if (!mt.playing && want_pat >= 0) { cur_pat = want_pat; want_pat = -1; }
    while (ev_r != ev_w) { Ev e = evq[ev_r & 31u]; ev_r++; quiet = e.f >> 7; e.f &= 15u; live_event(&e); quiet = 0; }
    p1 = p0 + dp;
    if (mt.playing) {
        float a = step_ph, b = a + dp;
        if (a == 0.0f && sb.metro && !(cur_step & 3)) click(cur_step == 0);
        while ((float)clk * (1.0f / 6.0f) < b && clk < 6u) { if (sb.midiout) eng_midi_out(0x0Fu | 0xF8u << 8); clk++; }
        seq_span(a, b < 1.0f ? b : 1.0f);
        if (b >= 1.0f) {
            b -= 1.0f;
            clk = 0;
            if (++cur_step >= NSTEP) { cur_step = 0; bar_start(); }
            if (sb.metro && !(cur_step & 3)) click(cur_step == 0);
            seq_span(0.0f, b > 0.0f ? b : 1e-6f);
            if (b <= 0.0f) b = 1e-6f;
        }
        step_ph = b;
    }
    arps(p0, p1);
    if (p1 >= 128.0f) p1 -= 128.0f;
    song_pos = p1;
    for (i = 0; i < NLANE; i++) if (dr[i].on) drum_render(i);
    for (i = 0; i < NVOICE; i++) if (vo[i].stage) { voice_render(i); nv++; }
    pump *= fm_expf(-(float)CH / (step_frames() * 1.6f));
    if (fx_prev & 1u << FX_ECHO)
        for (i = 0; i < CH; i++) { dsnd[i] += 0.35f * (mixl[i] + mixr[i]); mixl[i] = mixr[i] = 0.0f; }
    fx_sends((fx_prev >> FX_ECHO) & 1);
    fx_live();
    if (click_e > 0.001f)
        for (i = 0; i < CH; i++) {
            float x = osc_sin(click_p) * click_e * 0.25f;
            mixl[i] += x; mixr[i] += x;
            click_p = wrap1(click_p + click_f / SRATE); click_e *= 0.997f;
        }
    {                                    /* no DC to the speaker: a 7 Hz high-pass */
        static float xl, xr_, yl, yr;
        for (i = 0; i < CH; i++) {
            float a = mixl[i], b = mixr[i];
            yl = a - xl + 0.999f * yl; yr = b - xr_ + 0.999f * yr; xl = a; xr_ = b;
            mixl[i] = yl; mixr[i] = yr;
        }
        yl = fm_flush(fm_clampf(yl, -8.0f, 8.0f)); yr = fm_flush(fm_clampf(yr, -8.0f, 8.0f));
    }
    /* a limiter that acts within the chunk, then a soft edge */
    for (i = 0; i < CH; i++) {
        float x = fm_fabsf(mixl[i]), y = fm_fabsf(mixr[i]);
        if (x > pk) pk = x;
        if (y > pk) pk = y;
    }
    if (!(pk < 1e6f)) {                  /* never let a bad number stay in a filter */
        for (i = 0; i < CH; i++) mixl[i] = mixr[i] = 0.0f;
        eng_init();
        pk = 0.0f;
    }
    lg = pk > 0.80f ? 0.80f / pk : 1.0f;
    if (lg > limg) lg = limg + (lg - limg) * 0.012f;
    for (i = 0; i < CH; i++) {
        float g, l, r;
        limg += (lg - limg) * 0.25f;
        out_gain += (gain - out_gain) * 0.004f;
        g = limg * 1.12f;
        l = soft(mixl[i] * g); r = soft(mixr[i] * g);
        lr[2 * i] = (int32_t)(l * out_gain);
        lr[2 * i + 1] = (int32_t)(r * out_gain);
        if (fm_fabsf(l) > fm_fabsf(scope_pk)) scope_pk = l;
        if (++scope_dec >= 8u) {
            scope_dec = 0;
            mt.scope[scope_i & 127u] = (int8_t)(scope_pk * 120.0f);
            scope_i++; scope_pk = 0.0f;
        }
    }
    for (t = 0; t < NTRK; t++) {
        float x = mt.lvl[t] * 0.988f;
        mt.lvl[t] = fm_minf(trk_pk[t] > x ? trk_pk[t] : x, 1.0f);
        trk_pk[t] = 0.0f;
    }
    for (t = 0; t < NLANE; t++) mt.lane[t] *= 0.985f;
    mt.kick *= 0.988f;
    { float x = mt.master * 0.99f; mt.master = pk > x ? fm_minf(pk, 1.0f) : x; }
    mt.pos = (float)cur_step + step_ph;
    mt.pat = (uint8_t)cur_pat;
    mt.next = want_pat >= 0 ? (uint8_t)want_pat : 255u;
    mt.chain_pos = (uint8_t)chain_pos;
    mt.voices = (uint8_t)nv;
}
void eng_render(int32_t *lr, uint32_t n, float gain)
{
    uint32_t i;
    for (i = 0; i + CH <= n; i += CH)
        chunk(lr + 2u * i, gain);
}

void eng_init(void)
{
    uint32_t i, j;
    for (i = 0; i < NVOICE; i++) { vo[i].stage = 0; vo[i].env = vo[i].amp = vo[i].ic1 = vo[i].ic2 = vo[i].s1 = vo[i].s2 = vo[i].s3 = 0.0f; }
    for (i = 0; i < NLANE; i++) { dr[i].on = 0; dr[i].env = dr[i].s1 = dr[i].s2 = dr[i].s3 = 0.0f; }
    for (i = 0; i < DLEN; i++) dl[i][0] = dl[i][1] = 0;
    for (i = 0; i < RLEN; i++) ring[i][0] = ring[i][1] = 0;
    for (i = 0; i < RV0; i++) rv0[i] = 0.0f;
    for (i = 0; i < RV1; i++) rv1[i] = 0.0f;
    for (i = 0; i < RV2; i++) rv2[i] = 0.0f;
    for (i = 0; i < RV3; i++) rv3[i] = 0.0f;
    for (i = 0; i < 1024u; i++) shb[i] = cmb[0][i] = cmb[1][i] = 0.0f;
    sh_lp = 0.0f;
    for (i = 0; i < 225u; i++) ap0[i] = 0.0f;
    for (i = 0; i < 556u; i++) ap1[i] = 0.0f;
    for (i = 0; i < NVOICE; i++) for (j = 0; j < 1024u; j++) kbuf[i][j] = 0;
    dlp0 = dlp1 = rl0 = rl1 = rl2 = rl3 = mf1l = mf2l = mf1r = mf2r = pump = 0.0f;
    limg = 1.0f;
}

/* ------------------------------------------------------------ content --- */
static void name_set(const char *s)
{
    int i;
    for (i = 0; i < 11 && s[i]; i++) sb.name[i] = s[i];
    for (; i < 12; i++) sb.name[i] = 0;
}
void eng_blank(void)
{
    uint8_t *q = (uint8_t *)&sa;
    uint32_t i, t;
    uint8_t theme = sb.theme, mo = sb.magic == SONG_MAGIC_B ? sb.midiout : 1;
    for (i = 0; i < sizeof sa; i++) q[i] = 0;
    q = (uint8_t *)&sb;
    for (i = 0; i < sizeof sb; i++) q[i] = 0;
    sa.magic = SONG_MAGIC_A; sb.magic = SONG_MAGIC_B;
    sb.bpm = 120; sb.key = 5; sb.lock = 1; sb.theme = theme; sb.midiout = mo;
    sb.fxk[0] = 64; sb.fxk[1] = 60; sb.fxk[2] = 70;
    for (t = 0; t < NTRK; t++) {
        eng_preset((int)t, TRK_PRESET0[t]);
        sb.patch[t][P_OCT] = 3; sb.patch[t][P_ARPR] = 3; sb.patch[t][P_ARPO] = 1; sb.patch[t][P_ARPG] = 70;
    }
    sb.patch[T_DRUM][P_LVL] = 110; sb.patch[T_DRUM][P_REV] = 20; sb.patch[T_DRUM][P_DLY] = 0;
    eng_kit(0);
    for (i = 0; i < NLANE; i++) { sb.lane[i][L_TUNE] = sb.lane[i][L_DEC] = sb.lane[i][L_TONE] = 64; sb.lane[i][L_LVL] = 100; }
    name_set("NEW GRID");
}
int eng_song_ok(void)                    /* a loaded song: everything the engine indexes by is in range */
{
    static const uint8_t MAXV[P_N] = {NENG - 1, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, NLRATE - 1, 127, 5, 4,
                                      127, 127, 127, 127, 127, 6, 5, NARPR - 1, 3, 127, NPRESET - 1, 255, 1};
    uint32_t t, i, j;
    if (sa.magic != SONG_MAGIC_A || sb.magic != SONG_MAGIC_B || sb.bpm < 60 || sb.bpm > 200 || sb.swing > 60 || sb.key > 11 ||
        sb.scale >= NSCALE || sb.chain_len > NCHAIN || sb.kit >= NKIT || sb.cur >= NTRK || sb.show > 17 || sb.theme > 7)
        return 0;
    for (i=0;i<sb.chain_len;i++) if(sb.chain[i]>=NPAT) return 0;
    for (t = 0; t < NTRK; t++)
        for (i = 0; i < P_N; i++)
            if (sb.patch[t][i] > MAXV[i]) return 0;
    for (t = 0; t < NPAT; t++)
        for (i = 0; i < NTRK - 1; i++)
            for (j = 0; j < NSTEP; j++)
                if (sa.pat[t].s[i][j].note > 127 || (sa.pat[t].s[i][j].lf >> 4) >= NFLAV) return 0;
    sb.name[11] = 0;
    return 1;
}

/* patterns written as text. Drums: x soft X normal ! accent, 2 3 4 ratchets. Notes: a scale degree 0-9 a-f, '-' holds,
 * '~' before nothing: slides are capital S after a degree string in the slide row */
static void drums(int pt, int l, const char *s)
{
    int i;
    for (i = 0; i < NSTEP && s[i]; i++)
        sa.pat[pt].d[l][i] = s[i] == 'x' ? 1 : s[i] == 'X' ? 2 : s[i] == '!' ? 3 : s[i] >= '2' && s[i] <= '4' ? (uint8_t)(2 | (s[i] - '1') << 2)
                             : s[i] == '?' ? 2 | 2 << 4 : 0;
}
static void notes(int pt, int t, const char *s, int oct, const char *fl, const char *sl)
{
    int i, last = -1;
    for (i = 0; i < NSTEP && s[i]; i++) {
        Step *q = &sa.pat[pt].s[t - 1][i];
        if (s[i] == '-') { if (last >= 0) sa.pat[pt].s[t - 1][last].lf = (uint8_t)((sa.pat[pt].s[t - 1][last].lf & 0xF0) | (i - last)); continue; }
        if (s[i] == '.') { last = -1; continue; }
        q->note = (uint8_t)clamp(64 + TRK_BASE[t] + 12 * oct + deg_semi(s[i] <= '9' ? s[i] - '0' : s[i] - 'a' + 10), 1, 127);
        q->vel = i & 3 ? 88 : 108;
        q->lf = fl ? (uint8_t)((fl[i] >= '0' && fl[i] <= '9' ? fl[i] - '0' : fl[i] == 'a' ? 10 : 0) << 4) : 0;
        q->rp = sl && sl[i] == 's' ? 16 : 0;
        last = i;
    }
}
static void copyp(int to, int from) { uint32_t i; const uint8_t *a = (const uint8_t *)&sa.pat[from]; uint8_t *b = (uint8_t *)&sa.pat[to]; for (i = 0; i < sizeof(Pattern); i++) b[i] = a[i]; }
static void chain(const char *s) { int i; for (i = 0; i < NCHAIN && s[i]; i++) sb.chain[i] = (uint8_t)(s[i] - 'A'); sb.chain_len = (uint8_t)i; sb.chain_on = 1; }

const char *const DEMO_NAME[NDEMO] = {"NEON TRAP", "GRID CLUB", "VOID RACER", "MAYHEM ENG", "EVENT HORZN", "HYPERDRIVE", "HYPERSPACE"};
void eng_demo(int n)
{
    eng_blank();
    name_set(DEMO_NAME[n % NDEMO]);
    switch (n % NDEMO) {
    case 0:                              /* trap, F minor, 140 */
        sb.theme = 0; sb.bpm = 140; sb.swing = 8; eng_kit(0);
        eng_preset(T_SUB, 1); eng_preset(T_CHORD, 17); eng_preset(T_LEAD, 26); eng_preset(T_COSMOS, 32);
        drums(0, 0, "!.....X...X....."); drums(0, 1, "........!......."); drums(0, 2, "........X......x");
        drums(0, 3, "X.X.X2X.X.X.X3X4"); drums(0, 4, "......X........."); drums(0, 6, "...?.......?....");
        notes(0, T_SUB, "0-----0-..3--5--", 0, 0, "............s.s.");
        notes(0, T_CHORD, "0-------5-------", 0, "1.......2.......", 0);
        notes(0, T_LEAD, "7..9..b.a..9..7.", 0, 0, 0);
        copyp(1, 0);
        drums(1, 0, "!..X......X..X.."); drums(1, 3, "X.X2X.X.X4X.X2X3"); drums(1, 5, ".............X.X");
        notes(1, T_SUB, "3-----3-..4--4--", 0, 0, "............s...");
        notes(1, T_CHORD, "3-------4-------", 0, "2.......1.......", 0);
        notes(1, T_LEAD, "a..9..7.6..7..4.", 0, 0, 0);
        copyp(2, 0); drums(2, 0, "!..............."); drums(2, 3, "X...X...X...X.4."); drums(2, 1, "");
        notes(2, T_COSMOS, "7-------e-------", 0, 0, 0);
        { int i; for (i = 0; i < NSTEP; i++) sa.pat[2].s[T_SUB - 1][i].note = 0; }
        copyp(3, 1); drums(3, 1, "........!...X234");
        chain("CCABABAD"); sb.cur = T_LEAD;
        break;
    case 1:                              /* house, 126 */
        sb.theme = 6; sb.bpm = 126; sb.swing = 14; sb.key = 9; sb.scale = 2; eng_kit(1);
        eng_preset(T_SUB, 4); eng_preset(T_BASS, 9); eng_preset(T_CHORD, 19); eng_preset(T_LEAD, 29); eng_preset(T_COSMOS, 36);
        drums(0, 0, "!...!...!...!..."); drums(0, 2, "....X.......X..."); drums(0, 3, "x.x.x.x.x.x.x.x."); drums(0, 4, "..X...X...X...X.");
        drums(0, 6, "...x..x....x..x.");
        notes(0, T_BASS, "..0..0.3..0..0.2", 0, 0, 0);
        notes(0, T_CHORD, "0..0..0...0..0..", 0, "1..1..1...2..1..", 0);
        copyp(1, 0);
        notes(1, T_BASS, "..3..3.5..4..4.2", 0, 0, 0); notes(1, T_CHORD, "3..3..3...4..4..", 0, "1..1..1...2..1..", 0);
        notes(1, T_LEAD, "....7...9..8..4.", 0, 0, 0);
        copyp(2, 1); drums(2, 1, "............X.23"); drums(2, 7, "!...............");
        chain("AABBAABC"); sb.cur = T_CHORD;
        break;
    case 2:                              /* synthwave, 100 */
        sb.theme = 7; sb.bpm = 100; sb.key = 4; eng_kit(2);
        eng_preset(T_BASS, 15); eng_preset(T_CHORD, 18); eng_preset(T_LEAD, 24); eng_preset(T_COSMOS, 33); eng_preset(T_SUB, 6);
        drums(0, 0, "!.......!.......");  drums(0, 1, "....!.......!..."); drums(0, 3, "X.x.X.x.X.x.X.x."); drums(0, 5, "..............X.");
        notes(0, T_BASS, "0000000000000000", 0, 0, 0); notes(0, T_CHORD, "0---------------", 0, "2", 0);
        notes(0, T_LEAD, "4---7---6-4-3---", 0, 0, "....s...s.......");
        copyp(1, 0); notes(1, T_BASS, "5555555555555555", -1, 0, 0); notes(1, T_CHORD, "5---------------", -1, "2", 0);
        notes(1, T_LEAD, "2---4---3-2-0---", 0, 0, "....s...s.......");
        copyp(2, 0); notes(2, T_BASS, "2222222222222222", 0, 0, 0); notes(2, T_CHORD, "2---------------", 0, "1", 0);
        notes(2, T_LEAD, "4-6-8---7---6---", 0, 0, "s.s.s...s.......");
        copyp(3, 0); notes(3, T_BASS, "6666666666666666", -1, 0, 0); notes(3, T_CHORD, "6---------------", -1, "4", 0);
        notes(3, T_LEAD, "8-------6-4-2---", 0, 0, 0); drums(3, 5, "..........X.X.XX"); drums(3, 1, "....!.......!.!!");
        chain("ABCD"); sb.cur = T_LEAD;
        break;
    case 4:                              /* the edge of a black hole, 84 */
        sb.bpm = 84; sb.key = 0; sb.scale = 6; sb.swing = 10; eng_kit(8); sb.theme = 5; sb.shimmer = 60; sb.fxk[2] = 100;
        eng_preset(T_SUB, 1); eng_preset(T_BASS, 60); eng_preset(T_CHORD, 40); eng_preset(T_LEAD, 50); eng_preset(T_COSMOS, 44);
        drums(0, 0, "!.........X....."); drums(0, 1, "........!......."); drums(0, 3, "x.xXx.2.x.xXx.3x"); drums(0, 5, "......X.......X.");
        notes(0, T_SUB, "0-------..5-4---", 0, 0, "............s..."); notes(0, T_CHORD, "0---------------", 0, "2", 0);
        notes(0, T_LEAD, "7..9..b...e..b..", 0, 0, 0); notes(0, T_COSMOS, "4-------7-------", 0, 0, 0);
        copyp(1, 0); notes(1, T_CHORD, "5-------4-------", -1, "1.......1.......", 0); notes(1, T_SUB, "5-------4---4---", -1, 0, 0);
        notes(1, T_LEAD, "9..7..c...b..8..", 0, 0, 0); drums(1, 7, "!..............."); drums(1, 1, "........!...2.34");
        copyp(2, 0); { int i; for (i = 0; i < NLANE; i++) drums(2, i, "................"); }
        chain("CABABABC"); sb.cur = T_LEAD;
        break;
    case 5:                              /* drum and bass past the speed of light, 174 */
        sb.bpm = 174; sb.key = 5; sb.scale = 0; eng_kit(9); sb.theme = 4; sb.shimmer = 30;
        eng_preset(T_SUB, 4); eng_preset(T_BASS, 53); eng_preset(T_CHORD, 41); eng_preset(T_LEAD, 48); eng_preset(T_COSMOS, 56);
        drums(0, 0, "!.........X....."); drums(0, 1, "....!.......!..."); drums(0, 3, "X.x.X.xxX.x.X.x2"); drums(0, 6, ".......?.....?..");
        notes(0, T_SUB, "0---------0-3---", 0, 0, 0); notes(0, T_BASS, "0..0.70...3.0.2.", 0, 0, "....s.......s...");
        notes(0, T_CHORD, "0---------------", 0, "1", 0); notes(0, T_LEAD, "7.9.b...a.9.7...", 0, 0, 0);
        copyp(1, 0); notes(1, T_BASS, "5..5.c5...4.4.6.", -1, 0, "....s.......s..."); notes(1, T_SUB, "5---------4-4---", -1, 0, 0);
        notes(1, T_CHORD, "5-------4-------", -1, "1.......4.......", 0); drums(1, 1, "....!..x.x..!.24"); drums(1, 7, "!...............");
        copyp(2, 0); notes(2, T_COSMOS, "0---------------", 0, 0, 0); drums(2, 0, "!..............."); drums(2, 1, "x.x.x.x.X.X.2234");
        chain("CABABABC"); sb.cur = T_BASS;
        break;
    case 6: /* original HYPERSPACE performance: 136 BPM, D minor */
        sb.bpm=136;sb.key=2;sb.scale=0;sb.swing=10;sb.theme=4;sb.shimmer=48;eng_kit(9);
        eng_preset(T_SUB,4);eng_preset(T_BASS,64);eng_preset(T_CHORD,71);eng_preset(T_LEAD,67);eng_preset(T_COSMOS,72);
        drums(0,0,"!..X..X.!..X....");drums(0,1,"....!.......!...");
        drums(0,3,"X.x.X2x.X.x.X.x2");drums(0,4,"..x...X...x...X.");drums(0,6,"...?...?.......?");
        notes(0,T_SUB,"0-----0-..0-5---",0,0,0);notes(0,T_BASS,"0..0.4..0..5.3..",0,0,0);
        notes(0,T_CHORD,"0-------5-------",0,"1.......1.......",0);
        notes(0,T_LEAD,"7..a..9.5..7..4.",0,0,0);notes(0,T_COSMOS,"4-------e-------",0,0,0);
        copyp(1,0);notes(1,T_SUB,"3-------4-------",-1,0,0);notes(1,T_BASS,"3..3.7..4..6.4..",-1,0,0);
        notes(1,T_CHORD,"3-------4-------",-1,"2.......1.......",0);notes(1,T_LEAD,"9..7..6.8..c..a.",0,0,0);
        copyp(2,0);drums(2,0,"!...............");drums(2,1,"................");drums(2,3,"x...x...x...x...");
        for(int j=0;j<NSTEP;j++){sa.pat[2].s[T_SUB-1][j].note=0;sa.pat[2].s[T_BASS-1][j].note=0;}
        copyp(3,1);drums(3,1,"....!.......!234");drums(3,7,"!...............");
        chain("CABABAD");sb.cur=T_LEAD;sb.show=12;
        break;
    default:                             /* everything at once, 150 */
        sb.theme = 4; sb.bpm = 150; sb.key = 2; sb.scale = 7; eng_kit(3);
        eng_preset(T_SUB, 5); eng_preset(T_BASS, 8); eng_preset(T_CHORD, 23); eng_preset(T_LEAD, 28); eng_preset(T_COSMOS, 39);
        drums(0, 0, "!..X..X.!..X..X."); drums(0, 1, "....!..?....!.2."); drums(0, 2, "..?...?...?...?."); drums(0, 3, "XxXxX2XxXxX3XxX4");
        drums(0, 5, "..........X.X..."); drums(0, 6, "?..?..?..?..?..?");
        notes(0, T_BASS, "0070030050040170", 0, 0, "..s..s..s..s..s.");
        notes(0, T_CHORD, "0-------1-------", 0, "a.......1.......", 0); notes(0, T_COSMOS, "7...5....9..2...", 0, 0, 0);
        sb.patch[T_LEAD][P_ARP] = 3; sb.patch[T_LEAD][P_ARPR] = 5; notes(0, T_LEAD, "0---4---1---5---", 0, 0, 0);
        copyp(1, 0); notes(1, T_BASS, "1181141161151281", 0, 0, "..s..s..s..s..s."); drums(1, 7, "!...............");
        copyp(2, 0); drums(2, 0, "!!!!X.X.4.3.2.X."); drums(2, 1, "........2.3.4.4.");
        chain("AAABAABC"); sb.cur = T_COSMOS;
        break;
    }
}

/* a new pattern for one track, in key */
void eng_dice(int pt, int trk)
{
    Pattern *p = &sa.pat[pt];
    int i, l, d, prev;
#define RND(n) ((int)(eng_rand() % (uint32_t)(n)))
    if (trk == T_DRUM) {
        int sty = RND(4);
        for (l = 0; l < NLANE; l++) for (i = 0; i < NSTEP; i++) p->d[l][i] = 0;
        for (i = 0; i < NSTEP; i++) {
            if (sty == 0 ? !(i & 3) : (i == 0 || (sty == 1 && i == 10) || RND(6) == 0)) p->d[0][i] = i ? 2 : 3;
            if (sty == 1 ? i == 8 : (i & 7) == 4) p->d[RND(3) ? 1 : 2][i] = 3;
            else if (RND(18) == 0) p->d[1][i] = 1;
            if (RND(10) < (i & 1 ? 4 : 9)) p->d[3][i] = (uint8_t)((i & 3 ? 1 : 2) | (RND(6) == 0 ? (1 + RND(3)) << 2 : 0));
            if ((i & 3) == 2 && RND(4) == 0) p->d[4][i] = 2;
            if (RND(12) == 0) p->d[5 + RND(2)][i] = (uint8_t)(2 | RND(2) << 4);
        }
        return;
    }
    for (i = 0; i < NSTEP; i++) { p->s[trk - 1][i].note = 0; p->s[trk - 1][i].rp = 0; }
    if (trk == T_CHORD) {
        static const uint8_t PROG[6][4] = {{0, 5, 2, 6}, {0, 3, 4, 0}, {0, 6, 5, 4}, {5, 6, 0, 0}, {0, 2, 3, 4}, {0, 4, 5, 3}};
        const uint8_t *g = PROG[RND(6)];
        int cut = RND(2) ? 8 : 4;
        for (i = 0; i < NSTEP; i += cut) {
            Step *s = &p->s[trk - 1][i];
            s->note = (uint8_t)(64 + deg_semi(g[i / 4]) - (g[i / 4] > 4 ? 12 : 0)); s->vel = 100;
            s->lf = (uint8_t)((cut - 1) | RND(5) << 4);
        }
        return;
    }
    prev = 0;
    for (i = 0; i < NSTEP; ) {
        int dens = trk == T_SUB ? 3 : trk == T_COSMOS ? 2 : 6, len = 1;
        if (i == 0 || RND(10) < dens) {
            Step *s = &p->s[trk - 1][i];
            d = RND(3) == 0 ? 0 : prev + RND(5) - 2;
            if (RND(7) == 0) d += SCALE_N[sb.scale];
            d = clamp(d, 0, trk == T_SUB ? 5 : 11);
            prev = d;
            len = trk == T_SUB ? 1 + RND(5) : trk == T_COSMOS ? 2 + RND(5) : 1 + (RND(4) == 0);
            if (i + len > NSTEP) len = NSTEP - i;
            s->note = (uint8_t)clamp(64 + TRK_BASE[trk] + deg_semi(d), 1, 127);
            s->vel = (uint8_t)(76 + RND(50));
            s->lf = (uint8_t)(len - 1);
            s->rp = (uint8_t)((RND(12) == 0 ? 1 + RND(3) : 0) | (RND(5) == 0 ? 16 : 0));
        }
        i += len;
    }
#undef RND
}

