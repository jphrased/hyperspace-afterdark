/* SPDX-License-Identifier: MIT
 * VOLTGRID's drawing: see vgfx.h. */
#include "vgfx.h"
#include "plat.h"
#include "fastmath.h"
#include "vfont.h"

uint8_t vfb[VW * VH] PLAT_POOL;
static int cy0, cy1 = VH;
void vg_clip(int y0, int y1) { cy0 = y0 < 0 ? 0 : y0; cy1 = y1 > VH ? VH : y1; }

static inline void addp(uint8_t *p, uint32_t ramp, uint32_t lv)
{
    uint32_t c = *p, l = c & 31u;
    if (c >> 5 == ramp || !l) {
        l += lv;
        *p = (uint8_t)(ramp << 5 | (l > 31u ? 31u : l));
    } else if (lv >= l)
        *p = (uint8_t)(ramp << 5 | lv);
}
void vg_dot(int x, int y, uint8_t c)
{
    if ((uint32_t)x < VW && y >= cy0 && y < cy1) addp(&vfb[y * VW + x], c >> 5, c & 31u);
}

/* ---- the palette: black, the neon, then white hot. Sixteen of them, each turned a little further round the colour
 * wheel; the screen is laid with them from top to bottom, and they flow ---- */
static void hue_turn(const uint8_t in[3], float a, uint32_t out[3])
{
    float c = fm_sin_turns(a + 0.25f), s = fm_sin_turns(a), k = (1.0f - c) * 0.33333f, q = 0.57735f * s, r = (float)in[0], g = (float)in[1], b = (float)in[2];
    float o[3];
    int i;
    o[0] = r * (c + k) + g * (k - q) + b * (k + q);
    o[1] = r * (k + q) + g * (c + k) + b * (k - q);
    o[2] = r * (k - q) + g * (k + q) + b * (c + k);
    for (i = 0; i < 3; i++) out[i] = o[i] < 0.0f ? 0u : o[i] > 255.0f ? 255u : (uint32_t)o[i];
}
void vg_palette(int theme, uint16_t out[16][256])
{
    static const uint8_t SPAN[8] = {30, 14, 26, 40, 128, 70, 56, 90};      /* how far round, 1/256 turns */
    static const uint8_t HUE[8][8][3] = {
        {{0, 220, 255}, {255, 30, 170}, {255, 120, 20}, {110, 70, 255}, {40, 255, 130}, {190, 225, 255}, {255, 40, 50}, {255, 215, 50}},   /* VOLT */
        {{255, 90, 20}, {255, 20, 60}, {255, 190, 40}, {170, 30, 60}, {255, 140, 0}, {255, 225, 190}, {255, 30, 20}, {255, 230, 90}},      /* EMBER */
        {{40, 255, 150}, {0, 190, 255}, {180, 255, 40}, {0, 110, 170}, {90, 255, 90}, {200, 255, 230}, {255, 80, 80}, {230, 255, 80}},     /* MATRIX */
        {{170, 90, 255}, {255, 60, 220}, {90, 200, 255}, {80, 50, 200}, {130, 255, 220}, {225, 210, 255}, {255, 60, 120}, {255, 170, 255}}, /* ULTRA */
        {{0, 230, 255}, {255, 0, 200}, {255, 140, 0}, {120, 40, 255}, {0, 255, 110}, {215, 235, 255}, {255, 20, 70}, {255, 240, 0}},       /* PRISM */
        {{30, 255, 190}, {170, 70, 255}, {60, 190, 255}, {30, 90, 220}, {120, 255, 80}, {205, 255, 240}, {255, 80, 160}, {190, 255, 90}},  /* AURORA */
        {{80, 230, 255}, {255, 90, 200}, {255, 170, 110}, {170, 120, 255}, {130, 255, 190}, {255, 235, 250}, {255, 80, 120}, {255, 235, 130}}, /* CANDY */
        {{90, 60, 255}, {255, 40, 120}, {255, 110, 0}, {180, 20, 255}, {0, 220, 200}, {235, 215, 255}, {255, 30, 30}, {255, 200, 40}}};    /* PLASMA */
    int n, r, l, k;
    theme &= 7;
    for (n = 0; n < 16; n++)
        for (r = 0; r < 8; r++) {
            uint32_t hc[3];
            hue_turn(HUE[theme][r], (float)(n - 4) * (float)SPAN[theme] * (1.0f / (256.0f * 16.0f)) * (r == R_ICE ? 0.4f : 1.0f), hc);
            for (l = 0; l < 32; l++) {
                uint32_t c[3], w;
                for (k = 0; k < 3; k++)
                    if (l < 23) c[k] = hc[k] * (uint32_t)(l * l + 6 * l) / (22u * 22u + 6u * 22u);
                    else c[k] = hc[k] + (255u - hc[k]) * (uint32_t)(l - 22) / 11u;
                w = (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3;
                out[n][r << 5 | l] = (uint16_t)(w >> 8 | w << 8);
            }
        }
}

void vg_fade(int amount, int y0, int y1)
{
    static uint8_t tab[256], have = 255;
    if (amount > 3) return;              /* the scene paints it all, or feeds on it */
    uint8_t *p = vfb + y0 * VW, *e = vfb + y1 * VW;
    if (have != (uint8_t)amount) {
        static const uint8_t MUL[4] = {26, 22, 16, 8};
        int i;
        have = (uint8_t)amount;
        for (i = 0; i < 256; i++) {
            int l = i & 31, n = (l * MUL[amount & 3]) >> 5;
            tab[i] = (uint8_t)(n ? (i & 0xE0) | n : 0);
        }
    }
    while (p < e) { p[0] = tab[p[0]]; p[1] = tab[p[1]]; p[2] = tab[p[2]]; p[3] = tab[p[3]]; p += 4; }
}
static int boxclip(int *x, int *y, int *w, int *h)
{
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < cy0) { *h += *y - cy0; *y = cy0; }
    if (*x + *w > VW) *w = VW - *x;
    if (*y + *h > cy1) *h = cy1 - *y;
    return *w > 0 && *h > 0;
}
void vg_fill(int x, int y, int w, int h, uint8_t c)
{
    int i;
    if (!boxclip(&x, &y, &w, &h)) return;
    for (; h--; y++) { uint8_t *p = vfb + y * VW + x; for (i = 0; i < w; i++) p[i] = c; }
}
void vg_add(int x, int y, int w, int h, uint8_t c)
{
    int i;
    if (!boxclip(&x, &y, &w, &h)) return;
    for (; h--; y++) { uint8_t *p = vfb + y * VW + x; for (i = 0; i < w; i++) addp(p + i, c >> 5, c & 31u); }
}
void vg_frame(int x, int y, int w, int h, uint8_t c)
{
    vg_fill(x, y, w, 1, c); vg_fill(x, y + h - 1, w, 1, c);
    vg_fill(x, y + 1, 1, h - 2, c); vg_fill(x + w - 1, y + 1, 1, h - 2, c);
}

void vg_line(float x0, float y0, float x1, float y1, uint8_t c)
{
    float dx = x1 - x0, dy = y1 - y0, m, g;
    uint32_t ramp = c >> 5, lv = c & 31u;
    int steep = fm_fabsf(dy) > fm_fabsf(dx), a, b, i, lim = steep ? cy1 : VW, lo = steep ? cy0 : 0;
    if (!lv || !(fm_fabsf(x0) < 4000.0f && fm_fabsf(x1) < 4000.0f && fm_fabsf(y0) < 4000.0f && fm_fabsf(y1) < 4000.0f)) return;
    if (steep) { float t = x0; x0 = y0; y0 = t; t = x1; x1 = y1; y1 = t; t = dx; dx = dy; dy = t; }
    if (x0 > x1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; dx = -dx; dy = -dy; }
    g = dx > 0.01f ? dy / dx : 0.0f;
    a = (int)fm_floorf(x0 + 0.5f); b = (int)fm_floorf(x1 + 0.5f);
    if (a < lo) a = lo;
    if (b >= lim) b = lim - 1;
    m = y0 + ((float)a - x0) * g;
    for (i = a; i <= b; i++, m += g) {
        int f = (int)fm_floorf(m), o;
        uint32_t fr = (uint32_t)((m - (float)f) * 16.0f);
        uint32_t w[4];
        w[0] = (lv * (16u - fr)) >> 7; w[1] = (lv * (16u - fr)) >> 4; w[2] = (lv * fr) >> 4; w[3] = (lv * fr) >> 7;
        for (o = 0; o < 4; o++) {
            int q = f - 1 + o;
            if (!w[o]) continue;
            if (steep) { if ((uint32_t)q < VW) addp(&vfb[i * VW + q], ramp, w[o]); }
            else if (q >= cy0 && q < cy1) addp(&vfb[q * VW + i], ramp, w[o]);
        }
    }
}

int vg_textw(const VFont *f, const char *s)
{
    int w = 0;
    for (; *s; s++) { int c = *s >= 'a' && *s <= 'z' ? *s - 32 : *s; if (c < f->first || c > f->last) c = ' '; w += f->adv[c - f->first]; }
    return w;
}
int vg_text(int x, int y, const VFont *f, const char *s, uint8_t c)
{
    uint32_t lv = c & 31u, r = c & 0xE0u;
    for (; *s; s++) {
        int ch = *s >= 'a' && *s <= 'z' ? *s - 32 : *s, gx, gy, w;
        const uint8_t *d;
        if (ch < f->first || ch > f->last) ch = ' ';
        ch -= f->first;
        w = f->wid[ch];
        d = f->data + f->off[ch];
        if (ch)
            for (gy = 0; gy < f->h; gy++, d += (w + 1) / 2) {
                int py = y + gy;
                if (py < cy0 || py >= cy1) continue;
                for (gx = 0; gx < w; gx++) {
                    uint32_t a = gx & 1 ? d[gx >> 1] & 15u : d[gx >> 1] >> 4, v;
                    int px = x - 1 + gx;
                    if (!a || (uint32_t)px >= VW) continue;
                    v = (lv * a + 8u) / 15u;
                    {
                        uint8_t *p = &vfb[py * VW + px];
                        if (a > 7u || v > (*p & 31u)) *p = (uint8_t)(r | v);
                    }
                }
            }
        x += f->adv[ch];
    }
    return x;
}

/* ------------------------------------------------------------- scenes --- */
static float s1(float t) { return fm_sin_turns(t); }
static float c1(float t) { return fm_sin_turns(t + 0.25f); }
static uint32_t gr = 77u;
static float rnd(void) { gr = gr * 1664525u + 1013904223u; return (float)(gr >> 8) * 5.9604645e-8f; }

#define NSTAR 56
void sc_stars(float dt, float warp, uint8_t ramp)
{
    static float st[NSTAR][3];
    static uint8_t have;
    int i;
    for (i = 0; i < NSTAR; i++) {
        float *s = st[i], z0, x, y, x2, y2;
        if (!have || s[2] < 0.06f) { s[0] = rnd() * 2.0f - 1.0f; s[1] = rnd() * 2.0f - 1.0f; s[2] = have ? 1.0f : 0.1f + rnd() * 0.9f; }
        z0 = s[2];
        s[2] -= dt * (0.12f + 1.4f * warp);
        if (s[2] < 0.05f) continue;
        x = 120.0f + s[0] * 60.0f / z0; y = 96.0f + s[1] * 60.0f / z0;
        x2 = 120.0f + s[0] * 60.0f / s[2]; y2 = 96.0f + s[1] * 60.0f / s[2];
        if (x2 < 0.0f || x2 > 239.0f || y2 < 0.0f || y2 > 239.0f) { s[2] = 0.0f; continue; }
        vg_line(x, y, x2, y2, COL(i & 3 ? R_ICE : ramp, (int)(5.0f + 20.0f * (1.0f - s[2]))));
    }
    have = 1;
}
void sc_sun(float r, float hy)
{
    int y, y0 = (int)(hy - r * 1.25f), cy = (int)(hy - r * 0.32f);
    for (y = y0; y < (int)hy; y++) {
        float d = (float)(y - cy), w2 = r * r - d * d, k = d / r;
        int w;
        if (w2 <= 0.0f) continue;
        if (k > -0.25f) { int band = (int)((k + 0.25f) * 12.0f * 4.0f); if ((band & 3) < 1 + (int)((k + 0.25f) * 2.0f)) continue; }
        w = (int)fm_sqrtf(w2);
        vg_add(120 - w, y, 2 * w, 1, COL(k < -0.45f ? R_YEL : k < 0.05f ? R_ORG : R_MAG, 17));
    }
}

#define TC 13
#define TR 14
static float hgt[TR + 1][TC];
void sc_terrain(float phase, int newrow, const float lvl[6], float hy, uint8_t ramp, float kick)
{
    static float px[TC], py[TC];
    int r, c;
    if (newrow) {
        for (r = 0; r < TR; r++) for (c = 0; c < TC; c++) hgt[r][c] = hgt[r + 1][c];
        for (c = 0; c < TC; c++) {
            int d = c < 6 ? 6 - c : c - 6;
            hgt[TR][c] = d < 2 ? 0.0f : (0.14f + 1.7f * lvl[d - 1]) * (0.55f + 0.6f * rnd()) * (0.4f + 0.16f * (float)d);
        }
    }
    for (r = TR; r >= 0; r--) {          /* far to near */
        float z = 0.62f + ((float)r + 1.0f - phase) * 0.42f, iz = 1.0f / z, lx = 0.0f, ly = 0.0f;
        int lv = (int)(30.0f * iz * 0.75f + 1.5f + 5.0f * kick);
        if (z < 0.5f) continue;
        if (lv > 26) lv = 26;
        for (c = 0; c < TC; c++) {
            float x = 120.0f + (float)(c - 6) * 46.0f * iz, y = hy + (56.0f - 44.0f * hgt[r][c]) * iz - 5.0f;
            uint8_t cc = COL(hgt[r][c] > 0.55f ? R_MAG : ramp, lv);
            if (c) vg_line(lx, ly, x, y, cc);
            if (r < TR) vg_line(px[c], py[c], x, y, COL(ramp, lv * 2 / 3));
            lx = px[c] = x; ly = py[c] = y;
        }
    }
}

/* a skyline on the horizon: towers as tall as the last moments of sound were loud */
void sc_city(const volatile int8_t *sc, int hy, uint8_t ramp, float master)
{
    int i, j;
    for (i = 0; i < 30; i++) {
        int d = i < 15 ? 15 - i : i - 14, v = sc[(i * 9) & 127], h;
        if (v < 0) v = -v;
        h = 3 + ((i * 7919) >> 3 & 15) * (d + 4) / 14 + v * (d + 2) / 44;
        if (d < 4) continue;
        vg_fill(i * 8, hy - h, 7, h, 0);
        vg_fill(i * 8, hy - h, 7, 1, COL(ramp, 20));
        vg_fill(i * 8, hy - h, 1, h, COL(ramp, 12));
        for (j = 3; j < h - 1; j += 3) vg_fill(i * 8 + 2 + ((i * j) & 1) * 2, hy - h + j, 2, 1, COL((i + j) & 3 ? R_ICE : R_YEL, 8 + (int)(14.0f * master)));
    }
}
/* comets: a note anywhere sends one down the grid in its track's colour; a kick sends a ring */
#define NCOM 20
static struct { float z, x; uint8_t r; } com[NCOM];
static float shock[3];
static uint32_t com_i, shk_i;
void sc_comet(int trk, uint8_t ramp)
{
    com[com_i].z = 6.4f; com[com_i].x = ((float)trk - 2.5f) * 1.7f + rnd() - 0.5f; com[com_i].r = ramp;
    com_i = (com_i + 1u) % NCOM;
}
void sc_shock(void) { shock[shk_i] = 0.02f; shk_i = (shk_i + 1u) % 3u; }
void sc_events(float dt, float hy)
{
    int i, k;
    for (i = 0; i < NCOM; i++) {
        float z = com[i].z, z2, a, b;
        if (z < 0.55f) continue;
        com[i].z -= dt * 5.5f;
        if (com[i].z < 0.55f) { com[i].z = 0.0f; continue; }
        z2 = z + 0.9f;
        a = 120.0f + com[i].x * 46.0f / z; b = 120.0f + com[i].x * 46.0f / z2;
        vg_line(b, hy + 56.0f / z2 - 5.0f, a, hy + 56.0f / z - 5.0f, COL(com[i].r, 31));
        vg_line(a, hy + 56.0f / z - 5.0f, a, hy + 56.0f / z - 5.0f - 30.0f / z, COL(com[i].r, 24));
        vg_add((int)a - 1, (int)(hy + 56.0f / z - 6.0f - 30.0f / z), 3, 3, COL(R_ICE, 31));
    }
    for (i = 0; i < 3; i++) {
        float q = shock[i], lx = 0.0f, ly = 0.0f;
        if (q <= 0.0f) continue;
        for (k = 0; k <= 20; k++) {
            float u = (float)k * 0.05f, x = 120.0f + 190.0f * q * c1(u), y = hy + 6.0f + 46.0f * q + 46.0f * q * s1(u);
            if (k) vg_line(lx, ly, x, y, COL(R_MAG, (int)(28.0f * (1.0f - q))));
            lx = x; ly = y;
        }
        shock[i] = q + dt * 1.9f > 1.0f ? 0.0f : q + dt * 1.9f;
    }
}

/* ---- wireframes: an engine's own shape ---- */
static const int8_t ICO[12][3] = {{-31, 50, 0}, {31, 50, 0}, {-31, -50, 0}, {31, -50, 0}, {0, -31, 50}, {0, 31, 50}, {0, -31, -50}, {0, 31, -50},
                                  {50, 0, -31}, {50, 0, 31}, {-50, 0, -31}, {-50, 0, 31}};
static const uint8_t ICE[30][2] = {{0, 1}, {0, 5}, {0, 7}, {0, 10}, {0, 11}, {1, 5}, {1, 7}, {1, 8}, {1, 9}, {2, 3}, {2, 4}, {2, 6}, {2, 10}, {2, 11}, {3, 4},
                                   {3, 6}, {3, 8}, {3, 9}, {4, 5}, {4, 9}, {4, 11}, {5, 9}, {5, 11}, {6, 7}, {6, 8}, {6, 10}, {7, 8}, {7, 10}, {8, 9}, {10, 11}};
static const int8_t CUB[8][3] = {{-34, -34, -34}, {34, -34, -34}, {34, 34, -34}, {-34, 34, -34}, {-34, -34, 34}, {34, -34, 34}, {34, 34, 34}, {-34, 34, 34}};
static const uint8_t CUE[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
static const int8_t OCT[6][3] = {{59, 0, 0}, {-59, 0, 0}, {0, 59, 0}, {0, -59, 0}, {0, 0, 59}, {0, 0, -59}};
static const uint8_t OCE[12][2] = {{0, 2}, {0, 3}, {0, 4}, {0, 5}, {1, 2}, {1, 3}, {1, 4}, {1, 5}, {2, 4}, {2, 5}, {3, 4}, {3, 5}};
static float ra, rb, rs, rcx, rcy;
static float sA, cA, sB, cB;
static void proj(float x, float y, float z, float *ox, float *oy, float *oz)
{
    float x2 = x * cA - z * sA, z2 = x * sA + z * cA, y2 = y * cB - z2 * sB, z3 = y * sB + z2 * cB, w = 1.0f / (2.6f + z3 * 0.017f);
    *ox = rcx + x2 * rs * w; *oy = rcy + y2 * rs * w; *oz = z3;
}
static void solid(const int8_t (*v)[3], int nv, const uint8_t (*e)[2], int ne, float k, uint8_t ramp, int lev)
{
    static float X[12], Y[12], Z[12];
    int i;
    for (i = 0; i < nv; i++) proj((float)v[i][0] * k, (float)v[i][1] * k, (float)v[i][2] * k, &X[i], &Y[i], &Z[i]);
    for (i = 0; i < ne; i++) {
        int l = lev - (int)((Z[e[i][0]] + Z[e[i][1]]) * 0.09f);
        vg_line(X[e[i][0]], Y[e[i][0]], X[e[i][1]], Y[e[i][1]], COL(ramp, l < 3 ? 3 : l > 31 ? 31 : l));
    }
}
void sc_orb(int shape, float a, float b, float cx, float cy, float r, uint8_t ramp, int lev)
{
    int i, j;
    ra = a; rb = b; rcx = cx; rcy = cy; rs = r * 0.045f;
    sA = s1(ra); cA = c1(ra); sB = s1(rb); cB = c1(rb);
    switch (shape % NSHAPE) {
    case 0: solid(ICO, 12, ICE, 30, 1.0f, ramp, lev); break;
    case 1: solid(CUB, 8, CUE, 12, 1.0f, ramp, lev); solid(CUB, 8, CUE, 12, 0.5f, R_ICE, lev - 6); break;
    case 2: solid(OCT, 6, OCE, 12, 1.0f, ramp, lev); solid(ICO, 12, ICE, 30, 0.45f, R_MAG, lev - 4); break;
    case 3:                              /* a torus */
        for (i = 0; i < 14; i++) {
            float lx = 0.0f, ly = 0.0f, u = (float)i / 14.0f;
            for (j = 0; j <= 6; j++) {
                float v = (float)j / 6.0f, q = 42.0f + 17.0f * c1(v), x, y, z;
                proj(q * c1(u), 17.0f * s1(v), q * s1(u), &x, &y, &z);
                if (j) vg_line(lx, ly, x, y, COL(ramp, clamp(lev - (int)(z * 0.2f), 3, 31)));
                lx = x; ly = y;
            }
        }
        break;
    case 4:                              /* a gyroscope: three rings, each turning its own way */
        for (i = 0; i < 3; i++) {
            float lx = 0.0f, ly = 0.0f, q = 58.0f - 14.0f * (float)i;
            sA = s1(a * (float)(i + 1)); cA = c1(a * (float)(i + 1)); sB = s1(b * (float)(3 - i) + 0.17f * (float)i); cB = c1(b * (float)(3 - i) + 0.17f * (float)i);
            for (j = 0; j <= 20; j++) {
                float x, y, z;
                proj(q * c1((float)j / 20.0f), q * s1((float)j / 20.0f), 0.0f, &x, &y, &z);
                if (j) vg_line(lx, ly, x, y, COL(i == 1 ? R_MAG : ramp, clamp(lev - (int)(z * 0.15f), 3, 31)));
                lx = x; ly = y;
            }
        }
        break;
    default:                             /* a double helix */
        for (i = 0; i < 2; i++) {
            float lx = 0.0f, ly = 0.0f;
            for (j = 0; j <= 24; j++) {
                float u = (float)j / 12.0f + 0.5f * (float)i, x, y, z;
                proj(26.0f * c1(u), (float)(j - 12) * 5.0f, 26.0f * s1(u), &x, &y, &z);
                if (j) vg_line(lx, ly, x, y, COL(i ? R_MAG : ramp, clamp(lev - (int)(z * 0.25f), 3, 31)));
                if (!i && !(j & 1)) { float x2, y2; proj(-26.0f * c1(u), (float)(j - 12) * 5.0f, -26.0f * s1(u), &x2, &y2, &z); vg_line(x, y, x2, y2, COL(R_ICE, 7)); }
                lx = x; ly = y;
            }
        }
    }
}
void sc_tunnel(float t, float twist, float cx, float cy, uint8_t ramp, float punch)
{
    static float ox[8], oy[8];
    int r, k;
    float f = t - fm_floorf(t);
    for (r = 9; r >= 0; r--) {
        float z = ((float)r + 1.0f - f) * 0.34f + 0.12f, q = (34.0f + 14.0f * punch) / z, rot = twist * z + t * 0.04f, wx = 14.0f * z * s1(t * 0.05f + z * 0.1f);
        float px = 0.0f, py = 0.0f, fx = 0.0f, fy = 0.0f;
        int lv = clamp((int)(34.0f / (0.6f + z)) - 5, 3, 28), nr = r + (int)t;
        for (k = 0; k < 8; k++) {
            float a = (float)k * 0.125f + rot, x = cx + wx + q * c1(a), y = cy + q * s1(a);
            if (k) vg_line(px, py, x, y, COL(nr & 3 ? ramp : R_MAG, lv)); else { fx = x; fy = y; }
            if (r < 9 && !(k & 1)) vg_line(ox[k], oy[k], x, y, COL(ramp, lv / 2));
            ox[k] = px = x; oy[k] = py = y;
        }
        vg_line(px, py, fx, fy, COL(nr & 3 ? ramp : R_MAG, lv));
    }
}
void sc_ring(const volatile int8_t *sc, float cx, float cy, float r, float amp, uint8_t c)
{
    float lx = 0.0f, ly = 0.0f;
    int i;
    for (i = 0; i <= 64; i++) {
        float a = (float)i * (1.0f / 64.0f), q = r + amp * (float)sc[(i * 2) & 127] * (1.0f / 120.0f), x = cx + q * c1(a), y = cy + q * s1(a);
        if (i) vg_line(lx, ly, x, y, c);
        lx = x; ly = y;
    }
}

/* ============================================================ solid 3D === */
/* a flat triangle; the level is dithered so that a face shades without steps */
static void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t ramp, float lev)
{
    float t;
    int y, ya, yb, l16 = (int)(lev * 4.0f);
    if (l16 < 4) l16 = 4;
    if (l16 > 124) l16 = 124;
    if (!(fm_fabsf(x0) + fm_fabsf(x1) + fm_fabsf(x2) + fm_fabsf(y0) + fm_fabsf(y1) + fm_fabsf(y2) < 9000.0f)) return;
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y1 > y2) { t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y2 - y0 < 0.5f) return;
    ya = (int)fm_floorf(y0 + 0.5f); yb = (int)fm_floorf(y2 + 0.5f);
    if (ya < cy0) ya = cy0;
    if (yb > cy1) yb = cy1;
    for (y = ya; y < yb; y++) {
        float fy = (float)y + 0.5f, a = x0 + (x2 - x0) * (fy - y0) / (y2 - y0), b;
        int xa, xb;
        uint8_t *p, c0, c1_;
        if (fy < y1) b = y1 - y0 > 0.01f ? x0 + (x1 - x0) * (fy - y0) / (y1 - y0) : x1;
        else b = y2 - y1 > 0.01f ? x1 + (x2 - x1) * (fy - y1) / (y2 - y1) : x1;
        if (a > b) { t = a; a = b; b = t; }
        xa = (int)fm_floorf(a + 0.5f); xb = (int)fm_floorf(b + 0.5f);
        if (xa < 0) xa = 0;
        if (xb > VW) xb = VW;
        c0 = (uint8_t)(ramp << 5 | (uint32_t)(l16 + (y & 1 ? 3 : 0)) >> 2); c1_ = (uint8_t)(ramp << 5 | (uint32_t)(l16 + (y & 1 ? 1 : 2)) >> 2);
        p = vfb + y * VW;
        for (; xa < xb; xa++) p[xa] = xa & 1 ? c0 : c1_;
    }
}
static void quad(const float *X, const float *Y, int a, int b, int c, int d, uint32_t r, float l)
{
    tri(X[a], Y[a], X[b], Y[b], X[c], Y[c], r, l); tri(X[a], Y[a], X[c], Y[c], X[d], Y[d], r, l);
}

typedef struct { float x, y, z; } V3;
static uint8_t icf[20][3], ocf[8][3];
static void faces_init(void)             /* the faces of the solids, from their edges */
{
    static uint8_t have;
    int s, a, b, c, i;
    if (have) return;
    have = 1;
    for (s = 0; s < 2; s++) {
        const int8_t (*v)[3] = s ? OCT : ICO;
        const uint8_t (*e)[2] = s ? OCE : ICE;
        int nv = s ? 6 : 12, ne = s ? 12 : 30, n = 0;
        uint8_t (*f)[3] = s ? ocf : icf;
        static uint16_t adj[12];
        for (i = 0; i < 12; i++) adj[i] = 0;
        for (i = 0; i < ne; i++) { adj[e[i][0]] |= (uint16_t)(1u << e[i][1]); adj[e[i][1]] |= (uint16_t)(1u << e[i][0]); }
        for (a = 0; a < nv; a++) for (b = a + 1; b < nv; b++) for (c = b + 1; c < nv; c++)
            if ((adj[a] >> b & 1) && (adj[b] >> c & 1) && (adj[a] >> c & 1) && n < (s ? 8 : 20)) {
                int ux = v[b][0] - v[a][0], uy = v[b][1] - v[a][1], uz = v[b][2] - v[a][2], wx = v[c][0] - v[a][0], wy = v[c][1] - v[a][1], wz = v[c][2] - v[a][2];
                int d = (uy * wz - uz * wy) * (v[a][0] + v[b][0] + v[c][0]) + (uz * wx - ux * wz) * (v[a][1] + v[b][1] + v[c][1]) + (ux * wy - uy * wx) * (v[a][2] + v[b][2] + v[c][2]);
                f[n][0] = (uint8_t)a; f[n][1] = (uint8_t)(d > 0 ? b : c); f[n][2] = (uint8_t)(d > 0 ? c : b); n++;
            }
    }
}
/* a lit solid. kind 0 icosahedron, 1 octahedron, 2 star; burst: its faces fly apart; ramp 255: every face its own */
void sc_solid(int kind, float a, float b, float cx, float cy, float r, uint8_t ramp, float burst, float glow)
{
    static struct { float x[3], y[3], z, l; uint8_t r; } f[60];
    static uint8_t ord[60];
    int n = 0, i, k, q, nf = kind == 1 ? 8 : 20;
    float sa = s1(a), ca = c1(a), sb = s1(b), cb = c1(b), sc = r / 59.0f;
    faces_init();
    for (i = 0; i < nf; i++) {
        V3 p[4], m = {0.0f, 0.0f, 0.0f};
        const uint8_t *fc = kind == 1 ? ocf[i] : icf[i];
        for (k = 0; k < 3; k++) {
            const int8_t *w = kind == 1 ? OCT[fc[k]] : ICO[fc[k]];
            float x = (float)w[0], y = (float)w[1], z = (float)w[2], x2 = x * ca - z * sa, z2 = x * sa + z * ca;
            p[k].x = x2; p[k].y = y * cb - z2 * sb; p[k].z = y * sb + z2 * cb;
            m.x += p[k].x / 3.0f; m.y += p[k].y / 3.0f; m.z += p[k].z / 3.0f;
        }
        p[3].x = m.x * (1.5f + 1.3f * burst); p[3].y = m.y * (1.5f + 1.3f * burst); p[3].z = m.z * (1.5f + 1.3f * burst);
        for (q = 0; q < (kind == 2 ? 3 : 1) && n < 60; q++) {
            V3 t[3], u, w, nn;
            float il, z = 0.0f, e = kind == 2 ? 0.0f : burst;
            if (kind == 2) { t[0] = p[q]; t[1] = p[(q + 1) % 3]; t[2] = p[3]; } else { t[0] = p[0]; t[1] = p[1]; t[2] = p[2]; }
            u.x = t[1].x - t[0].x; u.y = t[1].y - t[0].y; u.z = t[1].z - t[0].z; w.x = t[2].x - t[0].x; w.y = t[2].y - t[0].y; w.z = t[2].z - t[0].z;
            nn.x = u.y * w.z - u.z * w.y; nn.y = u.z * w.x - u.x * w.z; nn.z = u.x * w.y - u.y * w.x;
            il = 1.0f / fm_sqrtf(nn.x * nn.x + nn.y * nn.y + nn.z * nn.z + 0.01f);
            for (k = 0; k < 3; k++) {
                float X = t[k].x + m.x * e, Y = t[k].y + m.y * e, Z = t[k].z + m.z * e, pw = 260.0f / (260.0f + Z) * sc;
                f[n].x[k] = cx + X * pw; f[n].y[k] = cy + Y * pw; z += Z;
            }
            if (e < 0.05f && (f[n].x[1] - f[n].x[0]) * (f[n].y[2] - f[n].y[0]) - (f[n].x[2] - f[n].x[0]) * (f[n].y[1] - f[n].y[0]) >= 0.0f && nn.z >= 0.0f) continue;
            {
                float li = (-0.45f * nn.x - 0.62f * nn.y - 0.64f * nn.z) * il, sp;
                if (li < 0.0f) li = e >= 0.05f ? -0.6f * li : 0.0f;
                sp = li * li; sp *= sp; sp *= sp;
                f[n].l = 8.0f + 14.0f * li + 11.0f * sp + 5.0f * glow;
            }
            f[n].z = z; f[n].r = ramp == 255u ? (uint8_t)((i * 5 + q) & 7) : ramp;
            n++;
        }
    }
    for (i = 0; i < n; i++) { for (k = i; k && f[ord[k - 1]].z < f[i].z; k--) ord[k] = ord[k - 1]; ord[k] = (uint8_t)i; }
    for (i = 0; i < n; i++) {
        k = ord[i];
        tri(f[k].x[0], f[k].y[0], f[k].x[1], f[k].y[1], f[k].x[2], f[k].y[2], f[k].r, f[k].l);
        vg_line(f[k].x[0], f[k].y[0], f[k].x[1], f[k].y[1], COL(f[k].r, 8 + (int)(8.0f * glow)));
        vg_line(f[k].x[1], f[k].y[1], f[k].x[2], f[k].y[2], COL(f[k].r, 8 + (int)(8.0f * glow)));
    }
}

/* ------------------------------------------------- the show: full screen --- */
static uint8_t lut[2][120 * 120] PLAT_POOL;
static uint8_t back[VW * VH] PLAT_POOL;
static int lut_is = -1;
static inline uint32_t mix(uint32_t x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ x >> 16; }
static float atan_t(float y, float x)    /* in turns, 0..1 */
{
    float ax = fm_fabsf(x), ay = fm_fabsf(y), mx = ax > ay ? ax : ay, mn = ax > ay ? ay : ax, a = mx > 0.0f ? mn / mx : 0.0f, s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    r *= 0.15915494f;
    if (ay > ax) r = 0.25f - r;
    if (x < 0.0f) r = 0.5f - r;
    return y < 0.0f ? 1.0f - r : r;
}
static void lut_polar(void)
{
    int x, y;
    if (lut_is == 0) return;
    for (y = 0; y < 120; y++) for (x = 0; x < 120; x++) {
        float fx = (float)x - 59.5f, fy = (float)y - 59.5f, d = fm_sqrtf(fx * fx + fy * fy);
        lut[0][y * 120 + x] = (uint8_t)(int)(atan_t(fy, fx) * 255.9f);
        lut[1][y * 120 + x] = (uint8_t)(int)fm_minf(2600.0f / (d + 4.0f), 255.0f);
    }
    lut_is = 0;
}
/* gas between the stars: two slow fields, blended across the screen and dithered, only where it is dark */
void sc_nebula(float t, float amp, uint8_t r0, uint8_t r1)
{
    static int16_t g[2][32][32];
    static const uint8_t BAY[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    int i, j, x, y;
    for (j = 0; j < 32; j++)
        for (i = 0; i < 32; i++) {
            float fx = (float)i * 0.043f, fy = (float)j * 0.043f, w = 0.35f * s1(fy * 0.9f + t * 0.013f), n;
            n = s1(fx + w + t * 0.011f) + s1(fy * 1.3f - t * 0.009f + 0.5f * fx) + 0.7f * s1((fx + fy) * 1.9f + w + t * 0.017f) + 0.4f * s1(fx * 4.1f - fy * 3.3f + w * 2.0f);
            g[0][j][i] = (int16_t)(fm_maxf(n + 0.5f, 0.0f) * amp * 16.0f);
            g[1][j][i] = (int16_t)((s1(fx * 0.8f - t * 0.01f + w) + s1(fy * 0.7f + 0.3f)) * 128.0f);
        }
    for (y = cy0; y < cy1; y++) {
        int gy = y >> 3, fy = y & 7;
        uint8_t *p = vfb + y * VW;
        for (x = 0; x < VW; x += 8, p += 8) {
            int gx = x >> 3, l0 = g[0][gy][gx] * (8 - fy) + g[0][gy + 1][gx] * fy, l1 = g[0][gy][gx + 1] * (8 - fy) + g[0][gy + 1][gx + 1] * fy;
            int c0 = g[1][gy][gx] * (8 - fy) + g[1][gy + 1][gx] * fy, c1_ = g[1][gy][gx + 1] * (8 - fy) + g[1][gy + 1][gx + 1] * fy;
            if (!(l0 | l1)) continue;
            for (i = 0; i < 8; i++) {
                int b = BAY[y & 3][i & 3], l = (((l0 * (8 - i) + l1 * i) >> 6) + b) >> 4;
                if (l > (p[i] & 31)) p[i] = COL(((c0 * (8 - i) + c1_ * i) >> 6) + b * 8 - 60 > 0 ? r1 : r0, l > 31 ? 31 : l);
            }
        }
    }
}
/* WORMHOLE: every pixel looks down the tube, its walls made of light */
void sh_wormhole(float t, float twist, const volatile int8_t *sc, float kick)
{
    int x, y, sx = (int)(18.0f * s1(t * 0.07f)), sy = (int)(18.0f * s1(t * 0.05f + 0.2f)), du = (int)(t * twist * 40.0f), dv = (int)(t * 90.0f), pw = (int)(10.0f * kick);
    lut_polar();
    for (y = 0; y < 120; y++) {
        int ly = y + sy;
        uint8_t *o = vfb + y * 2 * VW;
        ly = ly < 0 ? 0 : ly > 119 ? 119 : ly;
        for (x = 0; x < 120; x++, o += 2) {
            int lx = x + sx, u, v_, d, l, w;
            uint8_t c;
            lx = lx < 0 ? 0 : lx > 119 ? 119 : lx;
            d = lut[1][ly * 120 + lx];
            u = (lut[0][ly * 120 + lx] + du + (d >> 1)) & 255; v_ = (d * 2 + dv) & 255;
            w = sc[(v_ >> 1) & 127]; if (w < 0) w = -w;
            l = (u & 31) < 3 || (v_ & 63) < 6 ? 28 : (((u >> 5) ^ (v_ >> 6)) & 1 ? 15 : 7) + ((u ^ v_) & 8 ? 3 : 0) + (w >> 3);
            l = l * (150 - d) / 110 + (d > 120 ? 0 : pw * (150 - d) / 150);
            if (l < 0) l = 0;
            if (l > 31) l = 31;
            c = (uint8_t)(((u >> 5) + (v_ >> 6)) & 7) << 5 | (uint8_t)l;
            o[0] = o[1] = o[VW] = o[VW + 1] = c;
        }
    }
}
/* PLANET: a lit ball with weather, a ring of dust and a moon */
static void dust_ring(float cx, float cy, float t, int front, float kick)
{
    int i;
    for (i = 0; i < 900; i++) {
        uint32_t hs = mix((uint32_t)i + 1u);
        int bd = (int)(hs >> 26);        /* 0..63 across the ring, with a gap in it */
        float q = 78.0f + 0.7f * (float)bd, a = (float)(hs >> 8 & 4095u) * (1.0f / 4096.0f) + t * 5.0f / q, z = s1(a), x, y;
        if ((z > 0.0f) != front || (bd > 34 && bd < 41)) continue;
        x = cx + q * c1(a); y = cy + q * 0.24f * z + 0.18f * q * c1(a);
        vg_dot((int)x, (int)y, COL(bd < 16 ? R_YEL : bd < 35 ? R_ORG : bd < 52 ? R_MAG : R_CYAN, 18 + (int)(10.0f * kick) + (i & 3)));
        vg_dot((int)x + 1, (int)y, COL(bd < 16 ? R_YEL : bd < 35 ? R_ORG : bd < 52 ? R_MAG : R_CYAN, 13));
    }
}
void sh_planet(float t, float kick, float lvl)
{
    static int8_t wav[256];
    int x, y, rot = (int)(t * 11.0f), R = 58;
    float cx = 120.0f, cy = 116.0f, ma = t * 0.09f;
    if (!wav[64]) for (x = 0; x < 256; x++) wav[x] = (int8_t)(34.0f * s1((float)x * (1.0f / 256.0f)));
    if (lut_is != 1) {                   /* where on the ball a pixel falls, and how lit it is */
        for (y = 0; y < 120; y++) for (x = 0; x < 120; x++) {
            float fx = ((float)x - 59.5f) / 58.0f, fy = ((float)y - 59.5f) / 58.0f, z2 = 1.0f - fx * fx - fy * fy, z, li;
            lut[1][y * 120 + x] = 0; lut[0][y * 120 + x] = 0;
            if (z2 <= 0.0f) continue;
            z = fm_sqrtf(z2);
            li = fm_maxf(-0.55f * fx - 0.45f * fy + 0.70f * z, 0.0f);
            lut[0][y * 120 + x] = (uint8_t)(int)(atan_t(z, fx) * 255.0f);
            lut[1][y * 120 + x] = (uint8_t)(3 + (int)(24.0f * li) + (z < 0.35f ? (int)(14.0f * (0.35f - z) * (li + 0.4f)) : 0));
        }
        lut_is = 1;
    }
    dust_ring(cx, cy, t, 0, kick);
    if (s1(ma) < 0.0f) sc_solid(0, t * 0.1f, 0.1f, cx + 104.0f * c1(ma), cy + 34.0f * s1(ma), 9.0f, R_ICE, 0.0f, lvl);
    for (y = 0; y < 2 * R + 4; y++) {
        uint8_t *o = vfb + ((int)cy - R - 2 + y) * VW + (int)cx - 60;
        for (x = 0; x < 120; x++) {
            int li = lut[1][y * 120 + x], u, w, h;
            if (!li) continue;
            u = (lut[0][y * 120 + x] + rot) & 255;
            w = y * 8 + wav[(u * 2 + y * 3) & 255] + wav[(u * 5 - y * 7) & 255] / 2 + (((x ^ y) & 1) << 3);
            h = w >> 6;     /* bands of weather, torn by the wind */
            if (((u - 90) * (u - 90) + (y - 76) * (y - 76) * 3) < 260) { h = 6; li += 4; }      /* the great storm */
            li += (h & 1) * -3;
            o[x] = COL((uint32_t)(h & 7), li < 1 ? 1 : li > 31 ? 31 : li);
        }
    }
    dust_ring(cx, cy, t, 1, kick);
    if (s1(ma) >= 0.0f) sc_solid(0, t * 0.1f, 0.1f, cx + 104.0f * c1(ma), cy + 34.0f * s1(ma), 13.0f, R_ICE, 0.0f, lvl);
}
/* CRYSTAL: solids that burst on the kick */
void sh_crystal(float t, float kick, const float lvl[6], int shape)
{
    int i;
    for (i = 0; i < 5; i++) {
        float a = t * 0.06f + (float)i * 0.2f, z = s1(a);
        if (z < 0.0f) sc_solid(i & 1, t * 0.2f + (float)i, t * 0.13f, 120.0f + 92.0f * c1(a), 118.0f + 40.0f * z, 14.0f + 20.0f * lvl[i + 1] + 4.0f * z, (uint8_t)(i + 1), lvl[i + 1], lvl[i + 1]);
    }
    sc_solid(shape % 3, t * 0.12f, t * 0.083f, 120.0f, 118.0f, 62.0f + 12.0f * kick, 255, kick * kick * 1.1f, kick);
    for (i = 0; i < 5; i++) {
        float a = t * 0.06f + (float)i * 0.2f, z = s1(a);
        if (z >= 0.0f) sc_solid(i & 1, t * 0.2f + (float)i, t * 0.13f, 120.0f + 92.0f * c1(a), 118.0f + 40.0f * z, 16.0f + 24.0f * lvl[i + 1] + 8.0f * z, (uint8_t)(i + 1), lvl[i + 1], lvl[i + 1]);
    }
}
/* HYPERCITY: solid towers fly past, as tall as the sound that made them */
void sh_city(float ph, int newrow, const float lvl[6], float kick, float sway)
{
    static uint8_t ht[10][6];
    static float X[8], Y[8];
    int r, c, k;
    float hy = 112.0f;
    if (!ht[0][0]) for (r = 0; r < 10; r++) for (c = 0; c < 6; c++) ht[r][c] = (uint8_t)(60 + (int)(rnd() * 150.0f));
    if (newrow)
        for (r = 0; r < 10; r++) for (c = 0; c < 6; c++) ht[r][c] = r < 9 ? ht[r + 1][c] : (uint8_t)clamp(50 + (int)(rnd() * 90.0f + 190.0f * lvl[c]), 0, 250);
    for (r = 0; r < 22; r++) { float z = 0.5f + 22.0f / (float)(r + 1) * 0.2f; vg_add(0, (int)(hy + 74.0f / (z * 2.2f)), 240, 1, COL(R_VIO, 4 + r / 4)); }
    for (r = 9; r >= 0; r--) {
        float z0 = 0.55f + ((float)r + 1.0f - ph) * 0.62f, z1 = z0 + 0.34f;
        for (k = 0; k < 6; k++) {
            float x0, x1, h, fg = 1.0f / (0.55f + 0.30f * z0);
            int in;
            c = k & 1 ? 5 - k / 2 : k / 2;     /* from the outside in */
            x0 = ((float)c - 3.0f) * 1.25f + (c < 3 ? -0.55f : 0.75f) + sway; x1 = x0 + 0.85f;
            h = 0.3f + (float)ht[r][c] * 0.0105f;
            for (in = 0; in < 4; in++) {
                float x = in == 1 || in == 2 ? x1 : x0, z = in > 1 ? z1 : z0;
                X[in] = 120.0f + x * 62.0f / z; Y[in] = hy + 62.0f / z;
                X[in + 4] = X[in]; Y[in + 4] = hy + (62.0f - 78.0f * h) / z;
            }
            if (x0 > 0.0f) quad(X, Y, 0, 3, 7, 4, ((uint32_t)c + 1u) & 7u, 15.0f * fg);
            if (x1 < 0.0f) quad(X, Y, 1, 2, 6, 5, ((uint32_t)c + 1u) & 7u, 15.0f * fg);
            if (Y[4] > hy) quad(X, Y, 4, 5, 6, 7, R_ICE, 20.0f * fg);
            quad(X, Y, 0, 1, 5, 4, ((uint32_t)c + 1u) & 7u, (20.0f + 9.0f * kick) * fg);
            vg_line(X[4], Y[4], X[5], Y[5], COL(R_ICE, clamp((int)(24.0f * fg), 2, 31)));
            if (X[1] - X[0] > 9.0f && X[1] - X[0] < 200.0f) {       /* windows */
                float wy, st = (X[1] - X[0]) * 0.28f;
                for (wy = Y[4] + st * 0.6f; wy < Y[0] - st * 0.4f; wy += st) for (in = 0; in < 3; in++)
                    if (((int)(wy * 0.31f) * 7 + in * 3 + r + c) % 5 < 3)
                        vg_fill((int)(X[0] + st * (0.45f + (float)in * 1.1f)), (int)wy, (int)(st * 0.5f) + 1, (int)(st * 0.4f) + 1, COL(R_YEL, clamp((int)(30.0f * fg), 6, 31)));
            }
        }
    }
}
/* BLACK HOLE: a disc of light, and its far side bent over the top by the gravity */
static inline int plasma(int an, int d, int spin, int near)      /* d: 0 at the inner edge .. 255 outside */
{
    int s = (an * 3 + d * 2 + spin) & 255, q = (an * 7 - d * 3 + spin * 2) & 255, l;
    s = s > 127 ? 255 - s : s; q = q > 127 ? 255 - q : q;
    l = (s + (q >> 1)) >> 3;
    return ((31 - (d * 25 >> 8)) * (14 + l) >> 5) * near >> 5;
}
static uint32_t heat(int d) { return d < 34 ? R_ICE : d < 84 ? R_YEL : d < 140 ? R_ORG : d < 200 ? R_MAG : R_VIO; }
void sh_hole(float t, float kick, float lvl)
{
    int x, y, R = 32 + (int)(5.0f * kick), spin = (int)(-t * 60.0f), cx = 120, cy = 118, out = 104 + (int)(12.0f * lvl), pass;
    lut_polar();
    for (y = -64; y < 64; y++)           /* the bent light, all round the shadow */
        for (x = -64; x < 64; x++) {
            int k = lut[1][(59 + (y >> 1)) * 120 + 59 + (x >> 1)], rr, d, l;
            uint8_t *p = &vfb[(cy + y) * VW + cx + x];
            rr = 5200 / (k + 1) - 8;     /* the radius again, in pixels */
            if (rr < R) { *p = 0; continue; }
            d = (rr - R - 2) * 256 / (y < 0 ? 30 : 13);
            if (d < 0 || d > 255) continue;
            l = plasma(lut[0][(59 + (y >> 1)) * 120 + 59 + (x >> 1)], d, spin, 34 + (x >> 2)) + (d < 26 ? 9 : 0);
            l -= (x * x) >> 8;
            if (l > (*p & 31)) *p = COL(heat(d), l > 31 ? 31 : l);
        }
    for (pass = 0; pass < 2; pass++)     /* the disc itself, edge on: behind, then in front */
        for (y = pass ? 0 : -23; y < (pass ? 24 : 0); y++)
            for (x = -out; x < out; x++) {
                int ly = 59 + y * 5 / 2, lx = 59 + (x >> 1), k, rr, d, l;
                uint8_t *p = &vfb[(cy + y) * VW + cx + x];
                if (!pass && x * x + y * y < R * R) continue;
                if (ly < 0 || ly > 119) continue;
                k = lut[1][ly * 120 + lx]; rr = 5200 / (k + 1) - 8;
                d = (rr - R - 10) * 256 / (out - R - 10);
                if (d < 0 || d > 255) continue;
                l = plasma(lut[0][ly * 120 + lx], d, spin, 40 + x / 5) + (int)(6.0f * kick);
                l -= (24 - (y < 0 ? -y : y)) < 3 ? 6 : 0;
                if (l > (*p & 31) || pass) *p = COL(heat(d), l < 0 ? 0 : l > 31 ? 31 : l);
            }
    for (y = 0; y < 14; y++) {           /* two jets, from the poles */
        float q = (float)y * 6.5f, w = 1.5f + 0.22f * q;
        int l = (int)((24.0f - 1.6f * (float)y) * (0.35f + lvl));
        vg_add((int)(120.0f - w), cy - R - 6 - (int)q - 6, (int)(2.0f * w), 6, COL(R_CYAN, l)); vg_add((int)(120.0f - w), cy + R + 14 + (int)q, (int)(2.0f * w), 6, COL(R_CYAN, l));
    }
}
/* MIND MELT: the picture feeds on itself, turned and grown a little every time */
void sh_melt(float t, const volatile int8_t *sc, float kick, const float lvl[6])
{
    float z = 0.955f - 0.03f * kick, a = 0.011f * s1(t * 0.043f), ca = c1(a) * z, sa = s1(a) * z;
    int32_t ux = (int32_t)(ca * 65536.0f), uy = (int32_t)(sa * 65536.0f), x, y;
    int i;
    for (i = 0; i < VW * VH / 4; i++) ((uint32_t *)(void *)back)[i] = ((uint32_t *)(void *)vfb)[i];
    for (y = 0; y < VH; y++) {
        int32_t fx = (120 << 16) - 120 * ux + (y - 120) * uy + 32768, fy = (120 << 16) + 120 * uy + (y - 120) * ux + 32768;
        uint8_t *o = vfb + y * VW;
        int dith = y & 1;
        for (x = 0; x < VW; x++, fx += ux, fy -= uy) {
            uint32_t px = (uint32_t)fx >> 16, py = (uint32_t)fy >> 16, c;
            if (px >= VW || py >= VH) { o[x] = 0; continue; }
            c = back[py * VW + px];
            if ((c & 31u) && ((x + dith) & 3)) c--;
            if (!(c & 31u)) c = 0;
            o[x] = (uint8_t)c;
        }
    }
    for (i = 0; i < 3; i++) sc_ring(sc, 120.0f, 120.0f, 22.0f + 9.0f * (float)i, 34.0f, COL(((int)(t * 1.3f) + i * 3) & 7, 25));
    for (i = 0; i < 6; i++) {
        float b = t * 0.11f + (float)i / 6.0f, q = 60.0f + 36.0f * s1(t * 0.07f);
        if (lvl[i] > 0.12f) sc_solid(i & 1, t * 0.4f, t * 0.3f + (float)i, 120.0f + q * c1(b), 120.0f + q * s1(b), 5.0f + 18.0f * lvl[i], (uint8_t)(i + 1), 0.0f, 1.0f);
    }
}
/* GALAXY: two arms, seven hundred stars, seen from a ship that circles it */
void sh_galaxy(float t, float kick, const float lvl[6])
{
    int i;
    float tl = 0.16f + 0.07f * s1(t * 0.031f), st = s1(tl), ct = c1(tl), z = 1.0f + 0.25f * s1(t * 0.021f);
    for (i = 0; i < 1300; i++) {
        uint32_t hs = mix((uint32_t)i + 1u), h2 = mix((uint32_t)i + 9999u);
        float u = (float)(hs >> 20) * (1.0f / 4096.0f), q, sp = ((float)(h2 >> 24) + (float)(h2 >> 16 & 255u) - 255.0f) * (1.0f / 255.0f);
        float a, x, y, h = (float)(h2 >> 11 & 31u) - 15.5f, w;
        int l, tr;
        static const uint8_t RC[6] = {R_ICE, R_YEL, R_ORG, R_MAG, R_VIO, R_CYAN};
        float yy, zz;
        u = u * (0.35f + 0.65f * u); tr = (int)(u * 5.99f);
        q = (6.0f + 112.0f * u) * z * (1.0f + 0.10f * kick);
        a = (float)(i & 1) * 0.5f + u * 1.05f + sp * 0.13f * (1.3f - u) + t * (0.10f - 0.05f * u); x = q * c1(a); y = q * s1(a);
        yy = y * st - h * 0.7f * (1.0f - u) * ct; zz = y * ct;
        w = 260.0f / (260.0f + zz);
        l = 12 + (int)(20.0f * lvl[tr]) + (i & 7);
        vg_dot((int)(120.0f + x * w), (int)(118.0f + yy * w), COL(RC[tr], l > 31 ? 31 : l));
        if (!(i & 3)) { vg_dot((int)(121.0f + x * w), (int)(118.0f + yy * w), COL(RC[tr], l / 2)); vg_dot((int)(120.0f + x * w), (int)(119.0f + yy * w), COL(RC[tr], l / 2)); }
    }
    for (i = 0; i < 7; i++) { int r = 14 - 2 * i + (int)(5.0f * kick), y; for (y = -r; y <= r; y++) { int ww = (int)fm_sqrtf((float)(r * r - y * y)); vg_add(120 - ww, 118 + y * 3 / 4, 2 * ww, 1, COL(R_YEL, 4)); } }
}
/* CUBE WAVE: a sea of blocks that the sound moves */
void sh_cubes(float t, const volatile int8_t *sc, float kick)
{
    static float X[8], Y[8];
    int i, j;
    for (j = 0; j < 11; j++)
        for (i = 0; i < 11; i++) {
            float dx = (float)i - 5.0f, dy = (float)j - 5.0f, d = fm_sqrtf(dx * dx + dy * dy), cx = 120.0f + (dx - dy) * 10.6f, cy = 128.0f + (dx + dy) * 5.6f, h, b = 30.0f;
            int s = sc[(int)(d * 9.0f) & 127], tone;
            h = 20.0f + 17.0f * s1(d * 0.13f - t * 0.55f) + (float)(s < 0 ? -s : s) * 0.42f + 14.0f * kick * fm_maxf(1.0f - d * 0.2f, 0.0f);
            X[0] = cx; Y[0] = cy - 5.4f - h; X[1] = cx + 10.2f; Y[1] = cy - h; X[2] = cx; Y[2] = cy + 5.4f - h; X[3] = cx - 10.2f; Y[3] = cy - h;
            if (i < 10 && j < 10) b = fm_minf(b, 34.0f - h);           /* the blocks in front hide the rest */
            X[4] = cx + 10.2f; Y[4] = cy + b; X[5] = cx; Y[5] = cy + b + 5.4f; X[6] = cx - 10.2f; Y[6] = cy + b;
            tone = (int)(h * 0.115f + d * 0.5f + t * 0.4f) & 7;
            quad(X, Y, 3, 2, 5, 6, (uint32_t)tone, 15.0f); quad(X, Y, 2, 1, 4, 5, (uint32_t)tone, 9.0f);
            quad(X, Y, 0, 1, 2, 3, (uint32_t)tone, 19.0f + h * 0.18f);
        }
}
/* light over everything: a flash that fades */
void vg_flash(float a)
{
    uint32_t add = (uint32_t)(a * 26.0f), i;
    if (!add) return;
    for (i = 0; i < VW * VH; i++) { uint32_t l = (vfb[i] & 31u) + add; vfb[i] = (uint8_t)((l > 28u && a > 0.5f ? (uint32_t)R_ICE << 5 : vfb[i] & 0xE0u) | (l > 31u ? 31u : l)); }
}

/* HYPERSPACE: coherent 3D meshes using the base phosphor rasterizer.
 * Fixed storage. Each mesh is 20x8 vertices, 160 quads, back-to-front.
 * Stage direction: room around object; light trails respond to the actual track meters. */
#define HX_U 20
#define HX_V 8
typedef struct { float x,y,z,px,py; } HxPt;
typedef struct { float z,lit; uint16_t a,b,c,d; uint8_t ramp; } HxFace;
static HxPt hx_pt[HX_U*HX_V];
static HxFace hx_f[HX_U*HX_V];
static uint8_t hx_order[HX_U*HX_V];
static HxPt hx_project(float x,float y,float z,float t,float power){
    float ca=c1(t*0.055f),sa=s1(t*0.055f), cb=c1(0.1f+s1(t*0.035f)*0.035f),ss=s1(0.1f+s1(t*0.035f)*0.035f);
    HxPt p;float z1=x*sa+z*ca;
    p.x=x*ca-z*sa;p.y=y*cb-z1*ss;p.z=y*ss+z1*cb;
    float f=(215.0f+power*22.0f)/(3.9f+p.z);
    p.px=120.0f+p.x*f;p.py=120.0f+p.y*f;return p;
}
static unsigned hx_index(unsigned i,unsigned j){return (i%HX_U)*HX_V+(j%HX_V);}
static void hx_mesh(int kind,float t,float kick,const float lv[6],float warp,float melt){
    unsigned i,j,k,n=0; float en=fm_clampf((lv[2]+lv[3]+lv[4]+lv[5])*0.36f,0,1);
    for(i=0;i<HX_U;i++)for(j=0;j<HX_V;j++){
        float u=(float)i/HX_U,v=(float)j/HX_V,x,y,z;
        if(kind==0){ /* trefoil cable with a real 3D cross section */
            float rr=0.76f+0.31f*c1(3*u),r=0.17f+0.07f*warp+0.07f*kick;
            x=(rr+r*c1(v))*c1(2*u);z=(rr+r*c1(v))*s1(2*u);y=0.49f*s1(3*u)+r*s1(v);
        }else{ /* serrated, breathing metallic torus with turning petal lobes */
            float rad=0.72f+0.19f*c1(5*u+t*0.09f),q=0.35f+0.12f*s1(3*u+t*0.12f)+0.1f*warp;
            float vv=v+0.09f*s1(5*u+t*0.2f);
            x=(rad+q*c1(vv))*c1(u);z=(rad+q*c1(vv))*s1(u);y=q*s1(vv)+0.35f*s1(5*u)*melt;
        }
        hx_pt[hx_index(i,j)]=hx_project(x*(1.12f+0.13f*en),y*(1.12f+0.13f*en),z,t,kick);
    }
    for(i=0;i<HX_U;i++)for(j=0;j<HX_V;j++){
        unsigned a=hx_index(i,j), b=hx_index(i+1,j),c=hx_index(i+1,j+1),d=hx_index(i,j+1);
        HxPt A=hx_pt[a],B=hx_pt[b],D=hx_pt[d];float ux=B.x-A.x,uy=B.y-A.y,uz=B.z-A.z,wx=D.x-A.x,wy=D.y-A.y,wz=D.z-A.z;
        float nx=uy*wz-uz*wy,ny=uz*wx-ux*wz,nz=ux*wy-uy*wx,nl=fm_sqrtf(nx*nx+ny*ny+nz*nz+0.00001f);
        float l=fm_fabsf((-0.48f*nx-0.62f*ny-0.6f*nz)/nl), spec=l*l;l=0.35f+0.65f*l;spec*=spec;spec*=spec;
        hx_f[n]=(HxFace){(A.z+B.z+hx_pt[c].z+D.z)*0.25f,4+15*l+8*spec+3*kick,(uint16_t)a,(uint16_t)b,(uint16_t)c,(uint16_t)d,(uint8_t)(kind?((i/4+j/2)%2?R_MAG:R_VIO):((i/5)%2?R_CYAN:R_ICE))};
        for(k=n;k&&hx_f[hx_order[k-1]].z<hx_f[n].z;k--)hx_order[k]=hx_order[k-1];
        hx_order[k]=(uint8_t)n;n++;
    }
    for(k=0;k<n;k++){
        HxFace q=hx_f[hx_order[k]];HxPt a=hx_pt[q.a],b=hx_pt[q.b],c=hx_pt[q.c],d=hx_pt[q.d];
        tri(a.px,a.py,b.px,b.py,c.px,c.py,q.ramp,q.lit);tri(a.px,a.py,c.px,c.py,d.px,d.py,q.ramp,q.lit);
        if(q.lit>18)vg_line(a.px,a.py,b.px,b.py,COL(q.ramp,10+(int)(kick*8)));
    }
}
void sh_hyperspace(int kind,float t,float kick,const float lv[6],float warp,float melt){
    int i,j;float pow=fm_clampf(kick,0,1),en=fm_clampf(lv[4]+lv[5],0,1);
    sc_nebula(t*0.7f,2.0f+2.2f*en,kind==0?R_CYAN:R_VIO,kind==1?R_MAG:R_ORG);
    /* orbit field perspective and meter-coupled excursions */
    for(i=0;i<92;i++){
        float a=(float)i*0.618034f+t*0.029f,r=1.4f+0.83f*s1(i*0.147f),y=0.75f*s1(i*0.381f+t*0.045f);
        HxPt p=hx_project(r*c1(a),y,r*s1(a),t*0.8f,pow);
        int lev=5+(int)(14*lv[i%6])+((i%7==0)?7:0);vg_dot((int)p.px,(int)p.py,COL(i%2?R_CYAN:R_VIO,clamp(lev,0,30)));
        if(pow>0.4f&&i%8==0)vg_line(p.px,p.py,120+(p.px-120)*1.10f,120+(p.py-120)*1.10f,COL(R_ICE,12));
    }
    if(kind<2){
        hx_mesh(kind,t,pow,lv,warp,melt);
        for(j=0;j<2;j++){
            HxPt prev={0};for(i=0;i<=48;i++){float a=i/48.0f,rr=1.46f+j*0.12f+pow*0.15f;HxPt p=hx_project(rr*c1(a),0.3f*s1(a*2.0f+j*0.2f),rr*s1(a),t+j*0.9f,pow);
                if(i){vg_line(prev.px,prev.py,p.px,p.py,COL(j?R_MAG:R_CYAN,9+(int)(10*en)));}prev=p;}
        }
    }else{ /* time-slice lattice: 6 spirals braid along a moving depth axis */
        for(j=0;j<6;j++){
            HxPt prev={0};
            for(i=0;i<=64;i++){
                float u=i/64.0f,a=u*2.15f+j/6.0f+t*0.075f,rr=0.76f+0.24f*c1(3*u-t*0.08f)+0.30f*lv[j];
                HxPt p=hx_project(rr*c1(a),(u-0.5f)*2.7f,rr*s1(a),t,pow);
                if(i)vg_line(prev.px,prev.py,p.px,p.py,COL(j%2?R_CYAN:R_MAG,clamp(11+(int)(14*lv[j])+i%5,3,31)));
                if(i%8==0)vg_add((int)p.px-1,(int)p.py-1,3,3,COL(R_ICE,15+(int)(pow*10)));
                prev=p;
            }
        }
        sc_solid(1,t*.14f,t*.09f,120,120,19+16*pow,R_YEL,0.3f*pow,en);
    }
}

#include "stage.h"
