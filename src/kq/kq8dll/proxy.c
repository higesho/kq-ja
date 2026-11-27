/* dsound.dll の全関数を System の dsound.dll へ渡す */
#include <windows.h>

#define FUNCS(X) \
    X(DirectSoundCreate) X(DirectSoundEnumerateA) X(DirectSoundEnumerateW) X(DllCanUnloadNow) \
    X(DllGetClassObject) X(DirectSoundCaptureCreate) X(DirectSoundCaptureEnumerateA) X(DirectSoundCaptureEnumerateW) \
    X(GetDeviceID) X(DirectSoundFullDuplexCreate) X(DirectSoundCreate8) X(DirectSoundCaptureCreate8)

#define DECL(n) void *pf_##n;
FUNCS(DECL)

static HMODULE g_real;

void proxy_init(void)
{
    char path[MAX_PATH];
    UINT n = GetSystemDirectoryA(path, MAX_PATH);
    lstrcpyA(path + n, "\\dsound.dll");
    g_real = LoadLibraryA(path);
    if (!g_real) return;
#define LOAD(n) pf_##n = (void*)GetProcAddress(g_real, #n);
    FUNCS(LOAD)
}

#define STUB(n) __declspec(naked) void p_##n(void) { __asm { jmp dword ptr [pf_##n] } }
FUNCS(STUB)
