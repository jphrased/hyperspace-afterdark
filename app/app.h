/* SPDX-License-Identifier: MIT
 * VOLTGRID on the FM-1: the app's half of fm1-base's contract. */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "AFTERDARK"
#define APP_VERSION "0.1.0"
#define APP_SPLASH_RGB RGB(0, 220, 255)
#define APP_CANVAS_PX (240u * 36u)       /* the platform's own screens (update, crash) draw in strips */
#define APP_BLOCK 256u
#define APP_TOUCH                        /* velocity from the keys */
#define APP_OVERLOAD
void app_overload(void);

/* the store: the panel's calibration, then eight songs and the autosave, two objects each. Never renumber. */
#define NSLOT 9
#define SLOT_AUTO 8
enum { OBJ_PANEL, OBJ_PAT0, OBJ_SND0 = OBJ_PAT0 + NSLOT, OBJ_NOBJ = OBJ_SND0 + NSLOT };
#define VG_O(i) (0x98000u + (i) * 0x2000u)
#define APP_STORE_MAP {0xDC000u, VG_O(0u), VG_O(1u), VG_O(2u), VG_O(3u), VG_O(4u), VG_O(5u), VG_O(6u), VG_O(7u), VG_O(8u), \
                       VG_O(9u), VG_O(10u), VG_O(11u), VG_O(12u), VG_O(13u), VG_O(14u), VG_O(15u), VG_O(16u), VG_O(17u)}

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
