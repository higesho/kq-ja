/* King's Quest 8 日本語化: Mask.exe と同じフォルダの dsound.dll として読まれる
   （winmm.dll は GOG の互換性設定で System のものが先に読まれるため使えない）
   - CD の確かめを通す（CD ドライブのない PC でも動くように）
   - 文（*\English\NNNN.MSG）に KQJP\kq8.dat の訳を当てた MSG を作って読ませる（msg.c）
   - 描画の設定を 3Dfx に読み替え、長いフォルダで落ちる不具合を直す
   - 文字の描画に日本語の字形を足す（text.c） */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

void proxy_init(void);
int text_init(void);
void testcmd_init(void);
char g_dir[MAX_PATH];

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
    va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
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

void *kq_read_file(const char *path, DWORD *size)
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

/* Mask.exe の取り込み表の 1 項目を差し替える */
void *iat_hook(const char *dll, const char *name, void *fn)
{
    BYTE *b = (BYTE *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + nt->OptionalHeader.DataDirectory[1].VirtualAddress);
    for (; d->Name; d++) {
        IMAGE_THUNK_DATA *o, *t;
        if (_stricmp((char *)(b + d->Name), dll)) continue;
        o = (IMAGE_THUNK_DATA *)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        t = (IMAGE_THUNK_DATA *)(b + d->FirstThunk);
        for (; o->u1.AddressOfData; o++, t++) {
            if (o->u1.Ordinal & IMAGE_ORDINAL_FLAG) continue;
            if (!strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(b + o->u1.AddressOfData))->Name, name)) {
                DWORD old; void *prev = (void *)t->u1.Function;
                VirtualProtect(&t->u1.Function, 4, PAGE_READWRITE, &old);
                t->u1.Function = (DWORD)fn;
                VirtualProtect(&t->u1.Function, 4, old, &old);
                return prev;
            }
        }
    }
    return NULL;
}

/* 空きの計算が 32 ビットで溢れて「空きがない」になるのを防ぐ（1GB と答える） */
static BOOL WINAPI my_free(LPCSTR root, LPDWORD spc, LPDWORD bps, LPDWORD freec, LPDWORD total)
{
    (void)root;
    if (spc) *spc = 8;
    if (bps) *bps = 512;
    if (freec) *freec = 0x40000;
    if (total) *total = 0x80000;
    return TRUE;
}

/* CD を探す所（Mask.exe の 0x496790）は種類が CD-ROM のドライブしか見ない。
   CD のない PC でも動くよう、ゲームのあるドライブを CD-ROM と答える */
static UINT (WINAPI *o_drivetype)(LPCSTR);
static UINT WINAPI my_drivetype(LPCSTR root)
{
    UINT t = o_drivetype(root);
    char exe[MAX_PATH];
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    if (root && (root[0] | 0x20) == (exe[0] | 0x20) && t != DRIVE_CDROM) t = DRIVE_CDROM;
    return t;
}

/* 文の読み替え: ...\English\NNNN.MSG → KQJP\cache\NNNN.MSG（msg.c が訳を当てて作る） */
int msg_init(void);
const char *cache_dir(void);
int msg_make(const char *path, const char *basename, char *out);
static int msg_redirect(const char *p, char *out)
{
    int n = lstrlenA(p), i;
    const char *base;
    if (n < 12 || lstrcmpiA(p + n - 4, ".MSG")) return 0;
    for (i = n - 1; i >= 0 && p[i] != '\\' && p[i] != '/'; i--) ;
    base = p + i + 1;
    if (i < 8 || _strnicmp(p + i - 7, "english", 7)) return 0;
    if (lstrlenA(base) > 16) return 0;
    return msg_make(p, base, out);
}

/* GOG 版の Options.cs は描画が D3D-display になっているが、今の Windows ではこの方式の装置が見つからず
   起動直後に落ちる（0x481f5f）。読むときだけ 3Dfx（Glide = 同梱の nGlide）に読み替えた写しを KQJP\cache に作って渡す */
static int options_redirect(const char *p, char *out)
{
    int n = lstrlenA(p);
    char *buf, *q;
    DWORD sz;
    HANDLE h;
    if (n < 10 || lstrcmpiA(p + n - 10, "Options.cs") || (p[n - 11] != '\\' && p[n - 11] != '/')) return 0;
    buf = (char *)kq_read_file(p, &sz);
    if (!buf) return 0;
    buf[sz] = 0;
    q = strstr(buf, "assignGModeName D3D-display");
    if (!q) { free(buf); return 0; }
    lstrcpyA(out, cache_dir()); lstrcatA(out, "Options.cs");
    h = CreateFileA(out, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD wr, a = (DWORD)(q - buf) + 16;     /* "assignGModeName " まで */
        WriteFile(h, buf, a, &wr, NULL);
        WriteFile(h, "Glide", 5, &wr, NULL);
        WriteFile(h, q + 27, sz - (DWORD)(q - buf) - 27, &wr, NULL);
        CloseHandle(h);
    }
    free(buf);
    return h != INVALID_HANDLE_VALUE;
}

/* 同じ所で CD の根に n5.tmp を書けたら「CD ではない」とされるので、書けないと答える */
static HANDLE (WINAPI *o_create)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static HANDLE WINAPI my_create(LPCSTR p, DWORD acc, DWORD sh, LPSECURITY_ATTRIBUTES sa, DWORD cd, DWORD fl, HANDLE t)
{
    int n = p ? lstrlenA(p) : 0;
    char alt[MAX_PATH];
    if ((acc & GENERIC_WRITE) && n >= 9 && n <= 10 && p[1] == ':' && !lstrcmpiA(p + n - 7, "\\n5.tmp")) {
        SetLastError(ERROR_WRITE_PROTECT);
        return INVALID_HANDLE_VALUE;
    }
    if (n > 3 && !lstrcmpiA(p + n - 3, ".cs")) klog("open cs %s acc %x", p, acc);
    if (p && !(acc & GENERIC_WRITE) && options_redirect(p, alt)) {
        klog("Options %s -> %s", p, alt);
        p = alt;
    } else if (p && !(acc & GENERIC_WRITE) && msg_redirect(p, alt)) {
        klog("MSG %s -> %s", p, alt);
        p = alt;
    }
    return o_create(p, acc, sh, sa, cd, fl, t);
}

/* 「ハードディスクにコピー中」の関数（0x499520）は、コピー先のフォルダとファイル名を
   スタックの 60 バイトの欄につなげるため、インストール先のパスが長いとあふれて落ちる。
   つなげる所（0x4996e5〜0x49973e）を下の関数呼び出しに差し替え、長い時は今のフォルダからの相対パスにする */
static void __cdecl join_path(const char *dir, const char *name, char *dst)
{
    char full[MAX_PATH * 2], cwd[MAX_PATH];
    const char *p = full;
    int n;
    lstrcpynA(full, dir, MAX_PATH);
    lstrcatA(full, name);
    if (lstrlenA(full) > 56) {
        n = (int)GetCurrentDirectoryA(MAX_PATH, cwd);
        if (n > 0 && n < MAX_PATH && !_strnicmp(full, cwd, n) && (full[n] == '\\' || full[n] == '/')) p = full + n + 1;
    }
    if (lstrlenA(p) > 56) {
        char sh[MAX_PATH];
        DWORD k = GetShortPathNameA(dir, sh, MAX_PATH);
        if (k > 0 && k < MAX_PATH) { lstrcpynA(full, sh, MAX_PATH); lstrcatA(full, name); p = full; }
    }
    klog("copy dest %s%s -> %s", dir, name, p);
    lstrcpynA(dst, p, 60);
}

static void fix_copy_path(void)
{
    BYTE *p = (BYTE *)0x4996e5, c[30];
    DWORD old;
    int i = 0;
    if (!bytes_match(0x4996e5, "8b 7c 24 28 83 c4 10 b9 ff ff ff ff 2b c0 f2 ae") || !bytes_match(0x49973e, "be 01 00 00 00")) {
        klog("copy fix: bytes differ");
        return;
    }
    c[i++] = 0x83; c[i++] = 0xc4; c[i++] = 0x10;                       /* add esp,10h */
    c[i++] = 0x8d; c[i++] = 0x44; c[i++] = 0x24; c[i++] = 0x44;        /* lea eax,[esp+44h]  出力の欄 */
    c[i++] = 0x50;
    c[i++] = 0x8d; c[i++] = 0x44; c[i++] = 0x24; c[i++] = 0x2c;        /* lea eax,[esp+2ch]  ファイル名 */
    c[i++] = 0x50;
    c[i++] = 0xff; c[i++] = 0x74; c[i++] = 0x24; c[i++] = 0x20;        /* push [esp+20h]     フォルダ */
    c[i] = 0xe8; *(DWORD *)(c + i + 1) = (DWORD)join_path - (DWORD)(p + i + 5); i += 5;
    c[i++] = 0x83; c[i++] = 0xc4; c[i++] = 0x0c;
    c[i] = 0xe9; *(DWORD *)(c + i + 1) = 0x49973e - (DWORD)(p + i + 5); i += 5;
    VirtualProtect(p, i, PAGE_EXECUTE_READWRITE, &old);
    memcpy(p, c, i);
    VirtualProtect(p, i, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, i);
}

static void kq8_init(HINSTANCE inst)
{
    char *s;
    GetModuleFileNameA(inst, g_dir, MAX_PATH);
    s = strrchr(g_dir, '\\');
    if (s) s[1] = 0;
    lstrcatA(g_dir, "KQJP\\");
    klog("KQ8 start");
    iat_hook("KERNEL32.dll", "GetDiskFreeSpaceA", (void *)my_free);
    o_create = (HANDLE (WINAPI *)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE))iat_hook("KERNEL32.dll", "CreateFileA", (void *)my_create);
    o_drivetype = (UINT (WINAPI *)(LPCSTR))iat_hook("KERNEL32.dll", "GetDriveTypeA", (void *)my_drivetype);
    fix_copy_path();
    msg_init();
    text_init();
    testcmd_init();
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        proxy_init();
        kq8_init(inst);
    }
    return TRUE;
}
