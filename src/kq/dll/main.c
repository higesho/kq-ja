/* King's Quest 日本語化: scummvm.exe と同じフォルダの winmm.dll として読まれる */
#include "kqjp.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

void proxy_init(void);

char g_dir[MAX_PATH];
unsigned char *g_font16;

#ifdef KQJP_TEST
static FILE *g_log;
void klog(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) {
        char p[MAX_PATH];
        lstrcpyA(p, g_dir); lstrcatA(p, "kqjp_test.log");
        g_log = fopen(p, "w");
        if (!g_log) return;
    }
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}
#else
void klog(const char *fmt, ...) { (void)fmt; }
#endif

/* addr の中身が hex（空白区切り可, ?? は何でも）と一致するか */
int bytes_match(DWORD addr, const char *hex)
{
    const unsigned char *p = (const unsigned char *)addr;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return 0;
    while (*hex) {
        unsigned v;
        if (*hex == ' ') { hex++; continue; }
        if (hex[0] == '?' && hex[1] == '?') { hex += 2; p++; continue; }
        if (sscanf(hex, "%2x", &v) != 1) return 0;
        if (*p != (unsigned char)v) return 0;
        p++; hex += 2;
    }
    return 1;
}

/* addr の先頭 n バイト（命令の切れ目）を写した戻り口を作り、fn へ飛ばす */
BYTE *hook_install(DWORD addr, void *fn, int n)
{
    BYTE *t = (BYTE *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    BYTE *p = (BYTE *)addr;
    DWORD old;
    int i;
    if (!t) return NULL;
    memcpy(t, p, n);
    t[n] = 0xE9;
    *(DWORD *)(t + n + 1) = (DWORD)(p + n) - (DWORD)(t + n + 5);
    VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE9;
    *(DWORD *)(p + 1) = (DWORD)fn - (DWORD)(p + 5);
    for (i = 5; i < n; i++) p[i] = 0x90;
    VirtualProtect(p, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, n);
    return t;
}

static void *read_file(const char *path, DWORD *size)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD sz, rd;
    void *buf;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    sz = GetFileSize(h, NULL);
    buf = malloc(sz + 1);
    if (buf && (!ReadFile(h, buf, sz, &rd, NULL) || rd != sz)) { free(buf); buf = NULL; }
    CloseHandle(h);
    if (buf && size) *size = sz;
    return buf;
}

static void kq_init(HINSTANCE inst)
{
    char p[MAX_PATH];
    char *s;
    DWORD sz = 0;
    GetModuleFileNameA(inst, g_dir, MAX_PATH);
    s = strrchr(g_dir, '\\');
    if (s) s[1] = 0;
    lstrcatA(g_dir, "KQJP\\");

    lstrcpyA(p, g_dir); lstrcatA(p, "font16.bin");
    g_font16 = (unsigned char *)read_file(p, &sz);
    if (!g_font16 || sz != 94 * 94 * 32) { klog("font16.bin missing"); return; }
    if (dict_load_dir(g_dir) <= 0) { klog("no dictionary"); return; }
    klog("dict %d entries", dict_count());
    {
        /* 起動の引数の最後（GOG の起動では -c "..\kq1.ini" kq1） */
        const char *c = GetCommandLineA(), *last = c, *p = c;
        int q = 0, n;
        while (*p) {
            if (*p == '"') q = !q;
            if (*p == ' ' && !q) { while (*p == ' ') p++; last = p; continue; }
            p++;
        }
        n = (int)strlen(last);
        if (n > 63) n = 63;
        memcpy(g_target, last, n); g_target[n] = 0;
        klog("target %s", g_target);
    }
    if (agi_init()) klog("AGI hooks installed");
    if (sci_init(g_target)) klog("SCI hooks installed");
}

char g_target[64];

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        proxy_init();
        kq_init(inst);
    }
    return TRUE;
}

/* 読み込み直後の 1 度だけ使う */
void *kq_read_file(const char *path, DWORD *size) { return read_file(path, size); }
