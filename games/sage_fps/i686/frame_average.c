/* The game's speed in a match: DAISY's own edit to C&C 3 Tiberium Wars and Kane's Wrath (bake.py
   frame_average_site), baked with or without the FPS patch.

   In a match SAGE sets its frame rate, and with it the game speed, from the average of the last 64 frame times,
   between 15 and 30 fps; in a network game the slowest player's rate is everyone's. Its frame limiter then waits to
   that rate, so the waits keep the average where it is: one long frame (a shader or pipeline made the first time
   an effect is seen, 100-600 ms) lowered the speed to 23-27 fps and it took about 30 s to climb back, though every
   frame after it was fast. Here each frame time is capped at 100 ms before it enters the average: one long frame
   moves the average by less than 1 fps, which the game ignores (it changes the rate only beyond 0.8 fps). A
   machine that is really slow still lowers the speed (its frames stay under 100 ms down to 10 fps, below the 15 fps
   floor). Only the pacing changes: every game frame computes the same, so replays and network games keep in sync.

   sage_frame_time_capped: called in place of "mov [eax], ecx; mov eax, [esi+0x160]" (ecx = this frame's time in
   ms, eax = its slot in the 64-frame ring); does the same with ecx capped. Flags are not live there. */
__attribute__((naked)) void sage_frame_time_capped(void) {
    __asm__ volatile(
        "cmpl $100, %ecx\n\t"
        "jbe 1f\n\t"
        "movl $100, %ecx\n\t"
        "1:\n\t"
        "movl %ecx, (%eax)\n\t"
        "movl 0x160(%esi), %eax\n\t"
        "ret");
}
