/* SPDX-License-Identifier: MIT
 * VOLTGRID's screen: a 240 x 240 phosphor. A pixel is a ramp (3 bits: the neon it glows in) and a level (5 bits).
 * Light adds up and fades a little every frame, so everything that moves leaves a trail. */
#pragma once
#include <stdint.h>
#define VW 240
#define VH 240
enum { R_CYAN, R_MAG, R_ORG, R_VIO, R_GRN, R_ICE, R_RED, R_YEL };
#define COL(r, l) ((uint8_t)((r) << 5 | (l)))
typedef struct { uint8_t h, first, last; const uint8_t *adv, *wid; const uint16_t *off; const uint8_t *data; } VFont;
extern const VFont F_T, F_S, F_B, F_L;
extern uint8_t vfb[VW * VH];
void vg_palette(int theme, uint16_t out[16][256]);     /* RGB565, high byte first in memory */
void vg_fade(int amount, int y0, int y1);              /* 0 slow trails .. 3 fast */
void vg_fill(int x, int y, int w, int h, uint8_t c);
void vg_add(int x, int y, int w, int h, uint8_t c);
void vg_frame(int x, int y, int w, int h, uint8_t c);
void vg_dot(int x, int y, uint8_t c);
void vg_line(float x0, float y0, float x1, float y1, uint8_t c);     /* antialiased, with a halo */
int vg_text(int x, int y, const VFont *f, const char *s, uint8_t c);
int vg_textw(const VFont *f, const char *s);
/* the scenes; t: seconds, spd: how fast, clip: the rows they keep to */
void vg_clip(int y0, int y1);
void sc_stars(float dt, float warp, uint8_t ramp);
void sc_sun(float r, float hy);
void sc_terrain(float phase, int newrow, const float lvl[6], float hy, uint8_t ramp, float kick);
void sc_orb(int shape, float a, float b, float cx, float cy, float r, uint8_t ramp, int lev);
void sc_tunnel(float t, float twist, float cx, float cy, uint8_t ramp, float punch);
void sc_ring(const volatile int8_t *scope, float cx, float cy, float r, float amp, uint8_t c);
void sc_city(const volatile int8_t *sc, int hy, uint8_t ramp, float master);
void sc_comet(int trk, uint8_t ramp);
void sc_shock(void);
void sc_events(float dt, float hy);
#define NSHAPE 6
/* solid 3D, and the full-screen show */
void sc_solid(int kind, float a, float b, float cx, float cy, float r, uint8_t ramp, float burst, float glow);
#define NSHOW 17
void dark_stage(int mode,float t,const float *lv,int detail);
void sc_nebula(float t, float amp, uint8_t r0, uint8_t r1);
void sh_wormhole(float t, float twist, const volatile int8_t *sc, float kick);
void sh_planet(float t, float kick, float lvl);
void sh_crystal(float t, float kick, const float lvl[6], int shape);
void sh_city(float ph, int newrow, const float lvl[6], float kick, float sway);
void sh_hole(float t, float kick, float lvl);
void sh_melt(float t, const volatile int8_t *sc, float kick, const float lvl[6]);
void sh_galaxy(float t, float kick, const float lvl[6]);
void sh_cubes(float t, const volatile int8_t *sc, float kick);
void vg_flash(float a);

void sh_hyperspace(int kind,float t,float kick,const float lv[6],float warp,float melt);
