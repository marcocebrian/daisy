/* Camera zoom-out for big screens: DAISY's own edit to C&C 3 Tiberium Wars and Kane's Wrath, baked with or without
   the FPS patch (sage_fps.py bake, bake.py camera_max_height_site). Self-contained: Windows calls go through the
   game's own import slots (baked_layout.h).

   C&C 3 shows the same piece of map on every screen: the camera's highest point does not follow the screen, and on a
   27" screen units look twice the size they do on a laptop. The camera asks the map for cameraMaxHeight (most maps set
   one) and otherwise takes GameData.ini DefaultCameraMaxHeight (GlobalData + SAGE_GD_CAMERA_MAX_HEIGHT, found in the
   game's own field table). The hook replaces "fstp dword [esi+8]; cmp byte [ebp-1], 0" right after the map lookup:
   the map's value is stored scaled, or, when the map has none, GlobalData's value is scaled before the game's own
   fallback reads it. The scale is the screen's width against a 16" MacBook Pro (345 mm), never below 1, at most
   SAGE_ZOOM_MAX: 13-16" laptops keep the game's view, a 27" 5K gets 1.25x (1.5x made panning too slow on an
   M1 Max at 5K: 2.25x the map area to draw). The width is gdi32
   GetDeviceCaps(HORZSIZE), the display's real size under DAISY (PE2_SCREEN_MM=<w>x<h> tries another screen). Only the
   local camera changes: game logic and multiplayer do not. */
#include <stdint.h>
#include "baked_layout.h"

typedef uint8_t u8; typedef uint32_t u32;
#define WINAPI __stdcall
#define SAGE_ZOOM_REFERENCE_MM 345.0f
#ifndef SAGE_ZOOM_MAX
#define SAGE_ZOOM_MAX 1.25f
#endif
typedef void *(WINAPI *GetModuleHandleAFn)(const char *);
typedef void *(WINAPI *GetProcAddressFn)(void *, const char *);
typedef int(WINAPI *GetDeviceCapsFn)(void *, int);
typedef void(WINAPI *OutputDebugStringAFn)(const char *);

static float g_zoom_factor, g_retail_max_height, g_applied_max_height;

static void say(const char *label, u32 v) {   /* "sage_camera: <label><v>" (PE2_TRACE prints it) */
    char b[128]; u32 n = 0; const char *p = "sage_camera: "; char d[12]; int i = 11;
    while (*p && n < 100) b[n++] = *p++;
    while (*label && n < 110) b[n++] = *label++;
    d[i] = 0; do { d[--i] = (char)('0' + v % 10u); v /= 10u; } while (v);
    for (p = d + i; *p; ) b[n++] = *p++;
    b[n++] = '\n'; b[n] = 0;
    (*(OutputDebugStringAFn *)SAGE_IAT_OutputDebugStringA)(b);
}

static float zoom_factor(void) {
    void *gdi; GetDeviceCapsFn caps; int mm; float f;
    if (g_zoom_factor > 0.0f) return g_zoom_factor;
    g_zoom_factor = 1.0f;
    if (!SAGE_IAT_GetModuleHandleA || !SAGE_IAT_GetProcAddress) return g_zoom_factor;
    gdi = (*(GetModuleHandleAFn *)SAGE_IAT_GetModuleHandleA)("gdi32.dll");
    caps = gdi ? (GetDeviceCapsFn)(*(GetProcAddressFn *)SAGE_IAT_GetProcAddress)(gdi, "GetDeviceCaps") : 0;
    mm = caps ? caps(0, 4 /* HORZSIZE */) : 0;
    say("screen width (mm)=", (u32)(mm > 0 ? mm : 0));
    if (mm <= 0) return g_zoom_factor;
    f = (float)mm / SAGE_ZOOM_REFERENCE_MM;
    g_zoom_factor = f < 1.0f ? 1.0f : f > SAGE_ZOOM_MAX ? SAGE_ZOOM_MAX : f;
    say("camera max height (percent of the game's)=", (u32)(g_zoom_factor * 100.0f + 0.5f));
    return g_zoom_factor;
}

static u32 bits(const float *p) { u32 v; __builtin_memcpy(&v, p, 4); return v; }

/* frame: the camera function's EBP (byte [ebp-1]: the map had the value); limits: its ESI (max height at +8) */
void __cdecl sage_camera_fix(const u8 *frame, u8 *limits) {
    float k = zoom_factor();
    if (frame[-1]) { *(float *)(limits + 8) *= k; return; }
    if (SAGE_GD_CAMERA_MAX_HEIGHT) {
        u8 *gd = *(u8 **)SAGE_GLOBAL_DATA_POINTER;
        float *h;
        if (!gd) return;
        h = (float *)(gd + SAGE_GD_CAMERA_MAX_HEIGHT);
        /* a settings reload may put the authored value back: take it as the new base, not our own value */
        if (bits(h) != bits(&g_applied_max_height)) g_retail_max_height = *h;
        if (!(g_retail_max_height > 0.0f)) return;
        g_applied_max_height = g_retail_max_height * k;
        *h = g_applied_max_height;
    }
}

/* the 7 replaced bytes, then the fix; the compare's flags reach the game's jne */
__attribute__((naked)) void sage_camera_max_height_hook(void) {
    __asm__ volatile(
        "fstps 8(%esi)\n\t"
        "pushal\n\t"
        "pushl %esi\n\t"
        "pushl %ebp\n\t"
        "call _sage_camera_fix\n\t"
        "addl $8, %esp\n\t"
        "popal\n\t"
        "cmpb $0, -1(%ebp)\n\t"
        "ret");
}
