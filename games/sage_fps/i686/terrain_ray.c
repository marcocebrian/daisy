/* Terrain ray cast in SSE: DAISY's own edit to C&C 3 Tiberium Wars and Kane's Wrath (bake.py terrain_ray_sites),
   baked with or without the FPS patch.

   While the camera moves, the game casts rays at the terrain every frame (which point of the ground is under the
   cursor and the screen): the height map's Cast_Ray walks the cells along the ray and, for two triangles per cell,
   builds the triangle's normal (x87 inverse square root) and its plane value (an x87 dot product) before the ray
   test. Rosetta runs x87 code slowly: on an M1 Max these two helpers took 25-45% of the game's main thread while
   scrolling and the game fell to 17-22 fps (every LAN player slows with it). The bake points only those four calls
   inside Cast_Ray at the SSE versions below; every other caller keeps the game's own code. Picking only: the hit
   point a click sends is the same for every player, so game logic and multiplayer do not change.

   sage_triangle_normal_sse: thiscall, ECX = the triangle (vertex pointers at +0xc, +0x10, +0x14); writes the
   normalized normal cross(p1 - p0, p2 - p0) at +0, +4, +8, left as is when its length is 0 (as the game does). The
   game uses an approximate inverse square root; this one is exact.
   sage_triangle_plane_sse: cdecl (ray, triangle, arg3): d = dot(normal, p0), then the game's own ray-triangle test
   (ray, triangle, d, arg3), whose result it returns. */
#include <stdint.h>
#include "baked_layout.h"

/* the game's ray-triangle test (0 when the sites were not found: the hooks are then never called) */
const uint32_t sage_ray_triangle_test = SAGE_RAY_TRIANGLE_TEST;

__attribute__((naked)) void sage_triangle_normal_sse(void) {
    __asm__ volatile(
        "movl 0x0c(%ecx), %edx\n\t"            /* p0 */
        "movl 0x10(%ecx), %eax\n\t"            /* p1: a = p1 - p0 */
        "movss 0(%eax), %xmm3\n\t"  "subss 0(%edx), %xmm3\n\t"
        "movss 4(%eax), %xmm4\n\t"  "subss 4(%edx), %xmm4\n\t"
        "movss 8(%eax), %xmm5\n\t"  "subss 8(%edx), %xmm5\n\t"
        "movl 0x14(%ecx), %eax\n\t"            /* p2: b = p2 - p0 */
        "movss 0(%eax), %xmm0\n\t"  "subss 0(%edx), %xmm0\n\t"
        "movss 4(%eax), %xmm1\n\t"  "subss 4(%edx), %xmm1\n\t"
        "movss 8(%eax), %xmm2\n\t"  "subss 8(%edx), %xmm2\n\t"
        "movaps %xmm4, %xmm6\n\t"  "mulss %xmm2, %xmm6\n\t"     /* nx = ay*bz - az*by */
        "movaps %xmm5, %xmm7\n\t"  "mulss %xmm1, %xmm7\n\t"  "subss %xmm7, %xmm6\n\t"
        "movaps %xmm5, %xmm7\n\t"  "mulss %xmm0, %xmm7\n\t"     /* ny = az*bx - ax*bz */
        "mulss %xmm3, %xmm2\n\t"   "subss %xmm2, %xmm7\n\t"
        "mulss %xmm3, %xmm1\n\t"   "mulss %xmm4, %xmm0\n\t"  "subss %xmm0, %xmm1\n\t"   /* nz = ax*by - ay*bx */
        "movaps %xmm6, %xmm0\n\t"  "mulss %xmm6, %xmm0\n\t"     /* length squared */
        "movaps %xmm7, %xmm2\n\t"  "mulss %xmm7, %xmm2\n\t"  "addss %xmm2, %xmm0\n\t"
        "movaps %xmm1, %xmm2\n\t"  "mulss %xmm1, %xmm2\n\t"  "addss %xmm2, %xmm0\n\t"
        "xorps %xmm2, %xmm2\n\t"
        "ucomiss %xmm2, %xmm0\n\t"
        "jp 1f\n\t"
        "je 2f\n\t"                              /* exactly 0: keep the normal as it is */
        "1:\n\t"
        "sqrtss %xmm0, %xmm0\n\t"
        "movl $0x3f800000, %eax\n\t"
        "movd %eax, %xmm2\n\t"
        "divss %xmm0, %xmm2\n\t"
        "mulss %xmm2, %xmm6\n\t"  "mulss %xmm2, %xmm7\n\t"  "mulss %xmm2, %xmm1\n\t"
        "2:\n\t"
        "movss %xmm6, 0(%ecx)\n\t"
        "movss %xmm7, 4(%ecx)\n\t"
        "movss %xmm1, 8(%ecx)\n\t"
        "ret");
}

__attribute__((naked)) void sage_triangle_plane_sse(void) {
    __asm__ volatile(
        "movl 8(%esp), %eax\n\t"                /* triangle: normal at +0, p0 pointer at +0xc */
        "movl 0x0c(%eax), %ecx\n\t"
        "movss 8(%ecx), %xmm0\n\t"  "mulss 8(%eax), %xmm0\n\t"
        "movss 4(%ecx), %xmm1\n\t"  "mulss 4(%eax), %xmm1\n\t"  "addss %xmm1, %xmm0\n\t"
        "movss 0(%ecx), %xmm1\n\t"  "mulss 0(%eax), %xmm1\n\t"  "addss %xmm1, %xmm0\n\t"
        "pushl 0x0c(%esp)\n\t"                  /* arg3 */
        "subl $4, %esp\n\t"
        "movss %xmm0, (%esp)\n\t"               /* d */
        "pushl %eax\n\t"                        /* triangle */
        "pushl 0x10(%esp)\n\t"                  /* ray */
        "call *_sage_ray_triangle_test\n\t"
        "addl $0x10, %esp\n\t"
        "ret");
}
