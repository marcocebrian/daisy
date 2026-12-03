/* Program entry: map the game, set up its Windows view (command line, its folder as cwd), run its entry point.
   (A plug-in build has its own entry: plughost.c.) */
#ifndef PE2_PLUGIN
#include "pe2.h"
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <libgen.h>
#include <sys/mman.h>
#include <sys/stat.h>
/* A converted program opened from the Finder (its parent is launchd) has nowhere to print: its messages go to
   ~/Library/Logs/DAISY/<program>.log, newest run only, where DAISY's Send logs button collects them. Started from a
   terminal or by the converter's own checks, it prints as before. */
static void daisy_log_to_file_as(const char *argv0, int force) {
    const char *h = getenv("HOME"); if ((!force && (getppid() != 1 || isatty(2))) || !h || !argv0) return;
    char d[1024], p[1400], n[512]; snprintf(n, sizeof n, "%s", argv0); snprintf(d, sizeof d, "%s/Library/Logs", h); mkdir(d, 0755);
    snprintf(d, sizeof d, "%s/Library/Logs/DAISY", h); mkdir(d, 0755); snprintf(p, sizeof p, "%s/%s.log", d, basename(n));
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (fd >= 0) { dup2(fd, 2); close(fd); }
}
static void daisy_log_to_file(const char *argv0) { daisy_log_to_file_as(argv0, 0); }
/* A console program (PE subsystem 3) opened from the Finder has no terminal: nothing it writes is seen and it cannot
   read a key (Crawl's console build stopped at its first screen-buffer call). It is started again inside Terminal;
   there its messages go to the log, so they do not land on the program's screen. */
static int console_program(const char *exe_win) {
    char *h = win2host(exe_win); if (!h) return 0;
    char hp[1024]; snprintf(hp, sizeof hp, "%s", h);
    int fd = open(h, O_RDONLY); free(h); if (fd < 0) return 0;
    uint8_t b[512]; ssize_t n = read(fd, b, sizeof b); close(fd);
    if (n < 0x40 || b[0] != 'M' || b[1] != 'Z') return 0;
    uint32_t o; memcpy(&o, b + 0x3c, 4); if (o + 24 + 70 > (uint32_t)n) return 0;
    uint16_t sub; memcpy(&sub, b + o + 24 + 68, 2); if (sub != 3) return 0;
    /* A console-subsystem GAME (Teeworlds' client, many SDL games) opens its own window and keeps the console only
       for its log; reopening it in Terminal lost it entirely. It names a window or graphics library somewhere in its
       file (its import table), a plain console program does not. */
    static const char *gui[] = { "sdl2.dll", "sdl.dll", "opengl32.dll", "d3d9.dll", "d3d11.dll", "ddraw.dll", "glfw3.dll", 0 };
    struct stat st; if (stat(hp, &st) || st.st_size <= 0) return 1;
    fd = open(hp, O_RDONLY); if (fd < 0) return 1;
    const char *m = mmap(0, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0); close(fd); if (m == MAP_FAILED) return 1;
    int con = 1;
    for (off_t i = 0; con && i < st.st_size; i++) {
        char c = m[i] | 0x20; if (c != 's' && c != 'o' && c != 'd' && c != 'g') continue;
        for (int k = 0; gui[k]; k++) { size_t l = strlen(gui[k]); if (i + (off_t)l <= st.st_size && !strncasecmp(m + i, gui[k], l)) { con = 0; break; } }
    }
    munmap((void *)m, (size_t)st.st_size); return con;
}
static void console_terminal(const char *exe_win, char **argv) {
    if (getenv("DAISY_NO_TERMINAL") || !console_program(exe_win)) return;
    if (isatty(1)) { daisy_log_to_file_as(argv[0], 1); return; }
    if (getppid() != 1) return;                 /* started by a script or a pipe: it wanted the output there */
    char self[1024]; if (!realpath(argv[0], self)) return;
    execl("/usr/bin/open", "open", "-a", "Terminal", self, (char *)0);
}
extern const char *pe2_program_exe;            /* generated */
void pe2_set_cmdline(const char *exe_win, int argc, char **argv);
void pe2_set_cwd_win(const char *w);
static void start(int argc, char **argv) {
    /* the program's own path: below the game's folder when it lives in a sub-folder (RetailExe\1.2\cnc3ep1.dat,
       bin_win32\ac_client.exe), with any extension */
    char exe_win[300]; snprintf(exe_win, sizeof exe_win, "%s", pe2_program_path_win());
    console_terminal(exe_win, argv);
    /* opened without arguments (from the Finder): the ones the game's own launcher passes, if the build named any */
    /* %GAMEDIR% in one of them is the game folder as the program sees it (C:\data): a launcher passes full paths */
    int n = 0; while (pe2_program_args[n]) n++;
    char *def[64]; if (n > 64) n = 64;
    for (int i = 0; i < n; i++) {
        const char *s = pe2_program_args[i], *g = strstr(s, "%GAMEDIR%");
        if (!g) { def[i] = (char *)s; continue; }
        size_t k = strlen(s) + strlen(pe2_gamedir_win); def[i] = malloc(k);
        snprintf(def[i], k, "%.*s%s%s", (int)(g - s), s, pe2_gamedir_win, g + 9);
    }
    char **av = argv + 1; int ac = argc - 1; char **nav = 0;
    if (argc <= 1 && n) { av = def; ac = n; }
    /* An id Tech 3 game (Quake III, OpenArena, Urban Terror...) compiles its game scripts to x86 while it runs and
       jumps into that code, which DAISY cannot run (only code rewritten ahead of time runs). Every one of them has an
       interpreter for the scripts: the command line chooses it, and it overrides the saved settings. */
    { char *h = win2host(exe_win); int fd = h ? open(h, O_RDONLY) : -1; free(h); struct stat st;
      if (fd >= 0 && !fstat(fd, &st) && st.st_size > 0) {
          void *m = mmap(0, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
          if (m != MAP_FAILED) {
              if (memmem(m, (size_t)st.st_size, "vm_cgame", 8) && memmem(m, (size_t)st.st_size, "VM_Compile", 10)) {
                  static char *q3[] = { "+set", "vm_game", "1", "+set", "vm_cgame", "1", "+set", "vm_ui", "1" };   /* 0 = a native DLL, 1 = the interpreter, 2 = the compiler */
                  nav = calloc((size_t)ac + 10, sizeof *nav); memcpy(nav, q3, sizeof q3); memcpy(nav + 9, av, (size_t)ac * sizeof *nav);
                  av = nav; ac += 9;
                  if (getenv("PE2_TRACE")) fprintf(stderr, "pe2: an id Tech 3 game: its scripts run in its interpreter\n");
              }
              munmap(m, (size_t)st.st_size);
          }
      }
      if (fd >= 0) close(fd); }
    pe2_set_cmdline(exe_win, ac, av);
    pe2_set_cwd_win(pe2_gamedir_win);
    pe2_run(pe2_program_exe);
}
#ifdef PE2_GUI32
/* A program with a window interface runs on a thread of its own; the Mac main thread serves its windows (Cocoa
   works on the main thread only). The main thread waits until the loader has claimed the low address ranges, so
   nothing the system maps meanwhile lands where a module goes. */
#include <pthread.h>
#include <pthread/qos.h>
#include <dispatch/dispatch.h>
void w64_main_loop(void);
static int g_argc; static char **g_argv; static dispatch_semaphore_t g_ready;
void pe2_prof_main(void);
static void *program(void *x) {
    (void)x; pe2_prof_main(); pe2_init(g_argc, g_argv); dispatch_semaphore_signal(g_ready);
    start(g_argc, g_argv); fflush(0); exit(0);
}
int main(int argc, char **argv) {
    daisy_log_to_file(argv[0]);
    g_argc = argc; g_argv = argv; g_ready = dispatch_semaphore_create(0);
    pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 64 << 20);
    if (!getenv("PE2_QOS") || *getenv("PE2_QOS") != '0') pthread_attr_set_qos_class_np(&at, QOS_CLASS_USER_INTERACTIVE, 0);   /* the game's frame loop: performance cores (PE2_QOS=0: default) */
    if (pthread_create(&t, &at, program, 0)) { fprintf(stderr, "pe2: cannot start the program thread\n"); return 1; }
    dispatch_semaphore_wait(g_ready, DISPATCH_TIME_FOREVER);
    w64_main_loop();
    return 0;
}
#else
int main(int argc, char **argv) {
    daisy_log_to_file(argv[0]);
    pe2_init(argc, argv);
    start(argc, argv);
    return 0;
}
#endif
#endif
