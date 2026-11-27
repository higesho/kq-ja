/* 試験版だけ: KQJP\cmd.txt の命令でマウスとキーを送る（窓へのメッセージ。カーソルの位置は GetCursorPos を偽る）
   move x y / click x y / rclick x y / key vk  （x y は 640x480 の座標） */
#ifdef KQJP_TEST
#include <windows.h>
#include <stdio.h>
void klog(const char *fmt, ...);
void *iat_hook(const char *dll, const char *name, void *fn);
extern char g_dir[MAX_PATH];

static volatile int g_fake, g_fx, g_fy;
static HWND g_hw;

static BOOL CALLBACK enum_cb(HWND h, LPARAM l)
{
    DWORD pid; char t[64];
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h) && GetWindowTextA(h, t, 64) && !strcmp(t, "Window")) { g_hw = h; return FALSE; }
    (void)l;
    return TRUE;
}

static POINT to_client(int x, int y)
{
    /* ゲームは窓の中の座標をそのまま 640x480 の座標として使う */
    POINT p;
    p.x = x; p.y = y;
    return p;
}

static BOOL (WINAPI *o_getcur)(LPPOINT);
static BOOL WINAPI my_getcur(LPPOINT p)
{
    if (g_fake && g_hw) { POINT c = to_client(g_fx, g_fy); ClientToScreen(g_hw, &c); *p = c; return TRUE; }
    return o_getcur(p);
}
static BOOL WINAPI my_setcur(int x, int y) { (void)x; (void)y; return TRUE; }

/* 他の窓が前に出ても止まらない・最小化しないようにする（試験の間だけ） */
static HWND WINAPI my_getfg(void) { return g_hw ? g_hw : GetForegroundWindow(); }
static WNDPROC o_proc;
typedef LRESULT (CALLBACK *HOOKP)(int, WPARAM, LPARAM);
#define WM_KQ_MOUSE (WM_APP + 0x51)
#define WM_KQ_KEY (WM_APP + 0x52)
static LRESULT CALLBACK my_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    /* 送ったメッセージはゲームのフック（WH_MOUSE 0x4c2340 / WH_KEYBOARD 0x4c1250）を通らないので、ゲームの手続きを直に呼ぶ */
    if (m == WM_KQ_MOUSE) {
        MOUSEHOOKSTRUCT mh;
        POINT c; c.x = g_fx; c.y = g_fy; ClientToScreen(h, &c);
        mh.pt = c; mh.hwnd = h; mh.wHitTestCode = HTCLIENT; mh.dwExtraInfo = 0;
        ((HOOKP)0x4c2340)(HC_ACTION, w, (LPARAM)&mh);
        return 0;
    }
    if (m == WM_KQ_KEY) {
        ((HOOKP)0x4c1250)(HC_ACTION, w, l);
        return 0;
    }
    if ((m == WM_ACTIVATEAPP && !w) || (m == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) || m == WM_KILLFOCUS) return 0;
    if (m == WM_NCACTIVATE && !w) return TRUE;
    if (m == WM_SYSCOMMAND && (w & 0xfff0) == SC_MINIMIZE) return 0;
    if (m == WM_SIZE && w == SIZE_MINIMIZED) return 0;
    return CallWindowProcA(o_proc, h, m, w, l);
}

static void post_mouse(UINT m, WPARAM w)
{
    POINT c = to_client(g_fx, g_fy);
    (void)w;
    if (m == WM_MOUSEMOVE) PostMessageA(g_hw, m, w, MAKELPARAM(c.x, c.y));
    else PostMessageA(g_hw, WM_KQ_MOUSE, m, 0);
}

static DWORD WINAPI cmd_thread(LPVOID a)
{
    char p[MAX_PATH], line[128];
    (void)a;
    lstrcpyA(p, g_dir); lstrcatA(p, "cmd.txt");
    for (;;) {
        FILE *f;
        Sleep(50);
        if (!g_hw) EnumWindows(enum_cb, 0);
        if (g_hw && !o_proc) {
            static int wait;
            if (++wait > 100) o_proc = (WNDPROC)SetWindowLongPtrA(g_hw, GWLP_WNDPROC, (LONG_PTR)my_proc);
        }
        f = fopen(p, "r");
        if (!f) continue;
        while (fgets(line, sizeof line, f)) {
            int x, y, v;
            if (sscanf(line, "move %d %d", &x, &y) == 2) { g_fx = x; g_fy = y; g_fake = 1; post_mouse(WM_MOUSEMOVE, 0); }
            else if (sscanf(line, "click %d %d", &x, &y) == 2) {
                g_fx = x; g_fy = y; g_fake = 1;
                post_mouse(WM_MOUSEMOVE, 0); Sleep(80);
                post_mouse(WM_LBUTTONDOWN, MK_LBUTTON); Sleep(80);
                post_mouse(WM_LBUTTONUP, 0);
            } else if (sscanf(line, "rclick %d %d", &x, &y) == 2) {
                g_fx = x; g_fy = y; g_fake = 1;
                post_mouse(WM_MOUSEMOVE, 0); Sleep(80);
                post_mouse(WM_RBUTTONDOWN, MK_RBUTTON); Sleep(80);
                post_mouse(WM_RBUTTONUP, 0);
            } else if (!strncmp(line, "front", 5)) {
                ShowWindow(g_hw, SW_RESTORE);
                SetForegroundWindow(g_hw);
            } else if (sscanf(line, "hold %x %d", &v, &x) == 2) {
                UINT sc = MapVirtualKeyA(v, 0);
                int t;
                for (t = 0; t < x; t += 50) { PostMessageA(g_hw, WM_KQ_KEY, v, 1 | (sc << 16) | (t ? (1u << 30) : 0)); Sleep(50); }
                PostMessageA(g_hw, WM_KQ_KEY, v, 1 | (sc << 16) | (3u << 30));
            } else if (sscanf(line, "key %x", &v) == 1) {
                UINT sc = MapVirtualKeyA(v, 0);
                PostMessageA(g_hw, WM_KQ_KEY, v, 1 | (sc << 16)); Sleep(80);
                PostMessageA(g_hw, WM_KQ_KEY, v, 1 | (sc << 16) | (3u << 30));
            }
            Sleep(100);
        }
        fclose(f);
        DeleteFileA(p);
    }
}


/* 描画の不具合を調べる時用: GPU の一覧を記録し、KQJP\adapter.txt（「番号 作り方の旗(16進)」）があれば
   その設定で D3D9 の装置を作る（nGlide の Direct3DCreate9 を包む） */
static void *iat_hook_mod(HMODULE m, const char *dll, const char *name, void *fn)
{
    BYTE *b = (BYTE *)m;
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

static int g_adapter = -1, g_flags = -1;
typedef HRESULT (WINAPI *CDEV)(void *, UINT, int, HWND, DWORD, void *, void **);
static CDEV o_cdev;
static HRESULT WINAPI my_cdev(void *self, UINT ad, int type, HWND w, DWORD fl, void *pp, void **dev)
{
    HRESULT r;
    if (g_adapter >= 0) ad = (UINT)g_adapter;
    if (g_flags >= 0) fl = (DWORD)g_flags;
    r = o_cdev(self, ad, type, w, fl, pp, dev);
    klog("CreateDevice adapter %u type %d flags %x -> %08x", ad, type, fl, r);
    return r;
}
typedef void *(WINAPI *D3DC)(UINT);
static D3DC o_d3dc;
static void *WINAPI my_d3dc(UINT sdk)
{
    void *d = o_d3dc(sdk);
    if (d) {
        void **vt = *(void ***)d;
        UINT n = ((UINT (WINAPI *)(void *))vt[4])(d), i;
        static BYTE id[2048];
        for (i = 0; i < n; i++) {
            ((HRESULT (WINAPI *)(void *, UINT, DWORD, void *))vt[5])(d, i, 0, id);
            klog("adapter %u: %s vendor %04x", i, (char *)id + 512, *(DWORD *)(id + 1064));
        }
        if (!o_cdev) {
            DWORD old;
            o_cdev = (CDEV)vt[16];
            VirtualProtect(&vt[16], 4, PAGE_READWRITE, &old);
            vt[16] = (void *)my_cdev;
            VirtualProtect(&vt[16], 4, old, &old);
        }
    }
    return d;
}
static HMODULE (WINAPI *o_loadlib)(LPCSTR);
static HMODULE WINAPI my_loadlib(LPCSTR n)
{
    HMODULE m = o_loadlib(n);
    if (m && n && strstr(n, "glide") && !o_d3dc) {
        o_d3dc = (D3DC)iat_hook_mod(m, "d3d9.dll", "Direct3DCreate9", (void *)my_d3dc);
        klog("glide %s: d3d9 hook %p", n, o_d3dc);
    }
    return m;
}

/* 長いパスで落ちる所を探す: 長い文字列を作る呼び出しを呼び出し元と共に記録する */
#include <stdarg.h>
#include <intrin.h>
static int (__cdecl *o_vsp)(char *, const char *, va_list);
static int __cdecl my_sprintf(char *b, const char *f, ...)
{
    va_list ap; int n;
    va_start(ap, f); n = o_vsp(b, f, ap); va_end(ap);
    if (n >= 90) klog("sprintf %d from %p: %s", n, _ReturnAddress(), b);
    return n;
}
static int __cdecl my_vsprintf(char *b, const char *f, va_list ap)
{
    int n = o_vsp(b, f, ap);
    if (n >= 90) klog("vsprintf %d from %p: %s", n, _ReturnAddress(), b);
    return n;
}
static void (__cdecl *o_mkp)(char *, const char *, const char *, const char *, const char *);
static void __cdecl my_makepath(char *p, const char *d, const char *dir, const char *f, const char *e)
{
    o_mkp(p, d, dir, f, e);
    if (strlen(p) >= 90) klog("makepath %d from %p: %s", (int)strlen(p), _ReturnAddress(), p);
}
static char *(__cdecl *o_ncat)(char *, const char *, size_t);
static char *__cdecl my_ncat(char *d, const char *s2, size_t n)
{
    char *r = o_ncat(d, s2, n);
    if (strlen(d) >= 90) klog("strncat %d (n %u) from %p: %s", (int)strlen(d), (unsigned)n, _ReturnAddress(), d);
    return r;
}
static FILE *(__cdecl *o_fopen)(const char *, const char *);
static FILE *__cdecl my_fopen(const char *p, const char *m)
{
    if (strlen(p) >= 90) klog("fopen %d from %p: %s", (int)strlen(p), _ReturnAddress(), p);
    return o_fopen(p, m);
}
static void len_hooks(void)
{
    o_vsp = (int (__cdecl *)(char *, const char *, va_list))GetProcAddress(GetModuleHandleA("msvcrt.dll"), "vsprintf");
    iat_hook("MSVCRT.dll", "sprintf", (void *)my_sprintf);
    iat_hook("MSVCRT.dll", "vsprintf", (void *)my_vsprintf);
    o_mkp = (void (__cdecl *)(char *, const char *, const char *, const char *, const char *))iat_hook("MSVCRT.dll", "_makepath", (void *)my_makepath);
    o_ncat = (char *(__cdecl *)(char *, const char *, size_t))iat_hook("MSVCRT.dll", "strncat", (void *)my_ncat);
    o_fopen = (FILE *(__cdecl *)(const char *, const char *))iat_hook("MSVCRT.dll", "fopen", (void *)my_fopen);
}

void testcmd_init(void)
{
    len_hooks();
    o_getcur = (BOOL (WINAPI *)(LPPOINT))iat_hook("USER32.dll", "GetCursorPos", (void *)my_getcur);
    iat_hook("USER32.dll", "SetCursorPos", (void *)my_setcur);
    iat_hook("USER32.dll", "GetForegroundWindow", (void *)my_getfg);
    o_loadlib = (HMODULE (WINAPI *)(LPCSTR))iat_hook("KERNEL32.dll", "LoadLibraryA", (void *)my_loadlib);
    {
        char p[MAX_PATH]; FILE *f;
        lstrcpyA(p, g_dir); lstrcatA(p, "adapter.txt");
        f = fopen(p, "r");
        if (f) { if (fscanf(f, "%d %x", &g_adapter, &g_flags) < 1) g_adapter = -1; fclose(f); }
    }
    CreateThread(NULL, 0, cmd_thread, NULL, 0, NULL);
}
#else
void testcmd_init(void) {}
#endif
