// src/nfs5_internal.cpp
// x86 (32-bit) Internal DLL v10 (Windows 11 Ultimate Edition) for Need for Speed: Porsche Unleashed
//
// Complete Windows 11 Engine Fixes (active from frame 0 via nfs5_loader.exe):
//  1. Single-Core CPU Affinity (eliminates multi-core Win11 crashes, audio glitches & LAN desyncs!)
//  2. High-Resolution 1ms Timer (timeBeginPeriod(1) for silky-smooth frame pacing)
//  3. True Requested Backbuffer Sizing in dx7z.dll (0x33AB/0x33AF NOPed -> 640x480 backbuffer for
//     Intro Movies, Loading Screen Animation & Menu, native resolution for Race, hardware-stretched
//     to full 1920x1080 borderless window by _THRASH_pageflip!)
//  4. Intro / Era / Chronicle .mad Video Playback Fix (forces THRASH 3D quad renderer at 0x004DC1CC
//     instead of broken Win11 DirectDraw YUV Overlay -> ALL 12 .mad movies + loading animation visible!)
//  5. High-DPI Awareness (fixes 125%/150% laptop scaling cropping 1920x1080)
//  6. GlobalMemoryStatus 512MB cap (fixes >2GB RAM blurry textures / crashes)
//  7. gimme.dll crash blocker (fixes classic Win10/11 crash at gimme.dll+0x1055E0 on Menu Continue!)
//  8. FEComboBox NULL-accessor crash guard (fixes 0x004C50DA crash in FE menus!)
//  9. dx7z.dll _THRASH_readrect/_THRASH_writerect bounds guard (fixes 0x600150DD sun lens flare crash!)
// 10. Eliminates black letterbox bars (WIDESCREEN=0) + fixed Noclip FPU-pop addresses (0x494299/A9/B9)
//
// Mod Features:
//  - F1: Mouse-Steered Smooth Car Flight | F2: Noclip | F3: 360 Mouse Freecam
//  - F4: On-Rails 3D Track Spline Autopilot (zero drift, automatic overtaking, curvature-adaptive max speed)
//  - X (hold) / F8 (toggle): Safe Turbo Nitro / Speed Boost (moved off 'V' to avoid NFS5 camera key conflict!)
//  - PgUp/PgDn: Boost power | F5/F6/F7: Teleport | INSERT: Compact Double-Buffered HUD | F10: Clean Unload

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cstring>

namespace {

// ---------------------------------------------------------------------------
// Live-verified static addresses & offsets (Porsche.exe PowerUpdate v3.5+)
// ---------------------------------------------------------------------------
constexpr uintptr_t ADDR_LOCAL_CAR_IDX       = 0x0065741C;
constexpr uintptr_t ADDR_CARS_TOTAL_NUM      = 0x005E8B58;
constexpr uintptr_t ADDR_CARS_LIST           = 0x005E8B34;
constexpr uintptr_t ADDR_TRACK_SLICE_PTR     = 0x00628BC0;
constexpr uintptr_t ADDR_SCREEN_WIDTH        = 0x00619784;
constexpr uintptr_t ADDR_SCREEN_HEIGHT       = 0x00619788;
constexpr uintptr_t ADDR_OPT_WIDTH           = 0x00657A48;
constexpr uintptr_t ADDR_OPT_HEIGHT          = 0x00657A4C;
constexpr uintptr_t ADDR_OPT_DEPTH           = 0x00657A50;
constexpr uintptr_t ADDR_OPT_WIDESCREEN      = 0x00657D5C;

constexpr uintptr_t ADDR_AIHIGH_HUMAN_VT0    = 0x005B2544;
constexpr uintptr_t ADDR_AIHIGH_HUMAN_EXEC   = 0x00405690;

// Car_tObj live-verified offsets
constexpr uintptr_t OFF_CAR_POS              = 0x330;
constexpr uintptr_t OFF_CAR_VEL              = 0x33C;
constexpr uintptr_t OFF_CAR_ORIENT           = 0x364;
constexpr uintptr_t OFF_CAR_PREV_POS         = 0x7F8;
constexpr uintptr_t OFF_CAR_GAS              = 0xD7C;
constexpr uintptr_t OFF_CAR_BRAKE            = 0xD7D;
constexpr uintptr_t OFF_CAR_STEER            = 0xD90;

// View* live-verified offsets
constexpr uintptr_t OFF_VIEW_CAM_MAT         = 0xE8;
constexpr uintptr_t OFF_VIEW_CAM_POS         = 0x10C;

// Hook target: RenderEngine::SetCamera(View* view) __thiscall
constexpr uintptr_t ADDR_SET_CAMERA          = 0x00467230;
constexpr uintptr_t ADDR_SET_CAMERA_CALL     = 0x0044A150;
constexpr size_t    HOOK_LEN                 = 9;

// Hook target: FEComboBox::Init (0x004C4E30) -> 5-byte call 0x004BCF90 at 0x004C4E3A
// Guards [esi+0x144] (FEPositionableAccessor*) against NULL deref at 0x004C50DA!
constexpr uintptr_t ADDR_COMBO_BASEINIT_CALL = 0x004C4E3A;
constexpr uintptr_t ADDR_FE_ACCESSOR_INIT    = 0x004BCF90;
constexpr uint8_t   ORIG_COMBO_CALL[5]       = { 0xE8, 0x51, 0x81, 0xFF, 0xFF };

// Patch target: initrender (0x004DC180) movie render mode load at 0x004DC1CC
// Original: 8B 4C 24 34 (mov ecx, [esp+34h]) -> 0 = broken Win11 DirectDraw YUV Overlay (black screen!)
// Patched:  31 C9 41 90 (xor ecx, ecx; inc ecx; nop) -> 1 = THRASH 3D quad renderer (full 1080p video!)
constexpr uintptr_t ADDR_MOVIE_MODE_LOAD     = 0x004DC1CC;
constexpr uint8_t   ORIG_MOVIE_MODE[4]       = { 0x8B, 0x4C, 0x24, 0x34 };
constexpr uint8_t   PATCH_MOVIE_THRASH[4]    = { 0x31, 0xC9, 0x41, 0x90 };

struct PatchSite {
    uintptr_t addr;
    uint8_t   orig[6];
};
// Live-verified exact addresses of fstp dword ptr [ebx+330h/334h/338h] in Porsche.exe!
constexpr PatchSite NOCLIP_SITES[3] = {
    { 0x00494299, { 0xD9, 0x9B, 0x30, 0x03, 0x00, 0x00 } },
    { 0x004942A9, { 0xD9, 0x9B, 0x34, 0x03, 0x00, 0x00 } },
    { 0x004942B9, { 0xD9, 0x9B, 0x38, 0x03, 0x00, 0x00 } },
};
bool g_noclipPatched[3] = { false, false, false };

// dx7z.dll relative offsets (verified byte-for-byte from Drivers\dx7z.dll)
constexpr uintptr_t DX7_OFF_IS_WINDOWED      = 0x18728;
constexpr uintptr_t DX7_OFF_SET_WIN_MOV      = 0x5998;  // 8B 9C 24 7C 01 00 00 -> mov ebx, 1; nop; nop
constexpr uintptr_t DX7_OFF_BACKBUF_JNE1     = 0x33AB;  // 75 26 -> 90 90 (use requested [esi] width/height!)
constexpr uintptr_t DX7_OFF_BACKBUF_JNE2     = 0x33AF;  // 75 22 -> 90 90 (fixes off-screen movies & loading!)
constexpr uintptr_t DX7_OFF_BLT_BRANCH       = 0x9B36;  // 75 57 -> 90 90 (always stretch-blit to GetClientRect!)
constexpr uintptr_t DX7_OFF_SURF_WIDTH       = 0x5A660;
constexpr uintptr_t DX7_OFF_SURF_HEIGHT      = 0x5A4D4;
constexpr uintptr_t DX7_OFF_READRECT_CALL    = 0x1E7B;  // e8 50 2a 00 00 -> call +0x48D0 (_THRASH_readrect@24)
constexpr uintptr_t DX7_OFF_READRECT24       = 0x48D0;
constexpr uintptr_t DX7_OFF_WRITERECT_CALL   = 0x1EAB;  // e8 c0 2a 00 00 -> call +0x4970 (_THRASH_writerect@24)
constexpr uintptr_t DX7_OFF_WRITERECT24      = 0x4970;
constexpr uintptr_t DX7_OFF_WIN_RESETS[4]    = { 0x3A88, 0x3AB7, 0x3AC2, 0x3B7C };

struct Vec3 { float x, y, z; };
struct Mat3 { Vec3 r, u, f; };

#pragma pack(push, 1)
struct TrackSlice {
    uint32_t pad0;
    Vec3     center;
    Vec3     normal;
    Vec3     forward;
    Vec3     right;
    uint8_t  pad1[0x0C];
    float    leftWidth;
    float    rightWidth;
    uint8_t  pad2[0x08];
};
#pragma pack(pop)
static_assert(sizeof(TrackSlice) == 0x50, "TrackSlice size must be 0x50");

// ---------------------------------------------------------------------------
// Math & memory helpers
// ---------------------------------------------------------------------------
static bool is_finite3(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
static float dot3(const Vec3& a, const Vec3& b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static float len3(const Vec3& v) { return std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z); }
static Vec3 norm3(const Vec3& v, const Vec3& fb = { 0, 0, 1 }) {
    float l = len3(v);
    if (l < 1e-5f || !std::isfinite(l)) return fb;
    return { v.x / l, v.y / l, v.z / l };
}
static Vec3 cross3(const Vec3& a, const Vec3& b) {
    return { a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x };
}
static Vec3 lerp3(const Vec3& a, const Vec3& b, float t) {
    return { a.x + (b.x - a.x)*t, a.y + (b.y - a.y)*t, a.z + (b.z - a.z)*t };
}
static float clampf(float v, float lo, float hi) { return (v < lo) ? lo : ((v > hi) ? hi : v); }
static Mat3 make_basis_yp(float yaw, float pitch) {
    float cy = std::cos(yaw),   sy = std::sin(yaw);
    float cp = std::cos(pitch), sp = std::sin(pitch);
    return { { cy, 0.0f, -sy }, { -sy * sp, cp, -cy * sp }, { sy * cp, sp, cy * cp } };
}

static bool write_mem(uintptr_t addr, const void* src, size_t len, bool flush = true) {
    DWORD oldProt = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(addr), len, PAGE_EXECUTE_READWRITE, &oldProt))
        return false;
    std::memcpy(reinterpret_cast<void*>(addr), src, len);
    if (flush) FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(addr), len);
    DWORD dummy = 0;
    VirtualProtect(reinterpret_cast<void*>(addr), len, oldProt, &dummy);
    return true;
}

static bool hook_iat(HMODULE mod, const char* dllName, const char* funcName, void* newFn, void** outOrig) {
    if (!mod) return false;
    auto* base = reinterpret_cast<uint8_t*>(mod);
    auto* dos  = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt   = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    auto& dir  = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;

    auto* imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; imp->Name; ++imp) {
        const char* name = reinterpret_cast<const char*>(base + imp->Name);
        if (_stricmp(name, dllName) != 0) continue;

        auto* origThunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* iatThunk  = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
        for (; origThunk->u1.AddressOfData; ++origThunk, ++iatThunk) {
            if (IMAGE_SNAP_BY_ORDINAL(origThunk->u1.Ordinal)) continue;
            auto* ibn = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            if (std::strcmp(reinterpret_cast<const char*>(ibn->Name), funcName) == 0) {
                if (outOrig && !*outOrig) *outOrig = reinterpret_cast<void*>(iatThunk->u1.Function);
                uintptr_t fnVal = reinterpret_cast<uintptr_t>(newFn);
                return write_mem(reinterpret_cast<uintptr_t>(&iatThunk->u1.Function), &fnVal, sizeof(fnVal), false);
            }
        }
    }
    return false;
}

static bool is_down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

struct KeyEdge {
    bool prev[256] = {};
    bool pressed(int vk) {
        bool now = is_down(vk);
        bool p = now && !prev[vk & 0xFF];
        prev[vk & 0xFF] = now;
        return p;
    }
};

struct ToneReq { DWORD f1, m1, f2, m2; };
static DWORD WINAPI ToneThread(LPVOID param) {
    auto* r = static_cast<ToneReq*>(param);
    if (r->f1) Beep(r->f1, r->m1);
    if (r->f2) Beep(r->f2, r->m2);
    delete r;
    return 0;
}
static void play_tone(DWORD f1, DWORD m1, DWORD f2 = 0, DWORD m2 = 0) {
    auto* r = new ToneReq{ f1, m1, f2, m2 };
    HANDLE h = CreateThread(nullptr, 0, ToneThread, r, 0, nullptr);
    if (h) CloseHandle(h); else delete r;
}

// ---------------------------------------------------------------------------
// Global State
// ---------------------------------------------------------------------------
HMODULE  g_hModule = nullptr;
HMODULE  g_hDx7 = nullptr;
uint8_t* g_trampoline = nullptr;
uint8_t  g_origPrologue[HOOK_LEN] = {};
bool     g_setCamHooked = false;
bool     g_aiHooked = false;
bool     g_comboHooked = false;
bool     g_moviePatched = false;
bool     g_timerActive = false;
bool     g_hooksOk = false;
bool     g_dx7Patched = false;
volatile bool g_unloading = false;

// Safe static fallback FEPositionableAccessor (exact 28-slot __thiscall vtable matching 0x005B518C)
static int __fastcall dummy_ret0_0(void*, void*) { return 0; }
static const char* __fastcall dummy_str_0(void*, void*) { return ""; }
static int __fastcall dummy_ret0_1(void*, void*, uint32_t) { return 0; }
static const char* __fastcall dummy_str_1(void*, void*, uint32_t) { return ""; }
static int __fastcall dummy_rowh_1(void*, void*, uint32_t) { return 14; }
static int __fastcall dummy_ret0_8(void*, void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) { return 0; }

static void* g_dummyAccVtable[28] = {
    reinterpret_cast<void*>(&dummy_ret0_1), //  0: dtor(flag)        ret 4
    reinterpret_cast<void*>(&dummy_ret0_1), //  1:                   ret 4
    reinterpret_cast<void*>(&dummy_ret0_0), //  2: Update            ret
    reinterpret_cast<void*>(&dummy_ret0_0), //  3:                   ret
    reinterpret_cast<void*>(&dummy_str_0),  //  4: GetCurText        ret
    reinterpret_cast<void*>(&dummy_ret0_1), //  5:                   ret 4
    reinterpret_cast<void*>(&dummy_ret0_1), //  6:                   ret 4
    reinterpret_cast<void*>(&dummy_ret0_1), //  7:                   ret 4
    reinterpret_cast<void*>(&dummy_ret0_1), //  8:                   ret 4
    reinterpret_cast<void*>(&dummy_ret0_0), //  9: GetCount -> 0     ret
    reinterpret_cast<void*>(&dummy_ret0_0), // 10: GetIndex -> 0     ret
    reinterpret_cast<void*>(&dummy_ret0_1), // 11:                   ret 4
    reinterpret_cast<void*>(&dummy_str_1),  // 12: GetItemText       ret 4
    reinterpret_cast<void*>(&dummy_str_1),  // 13: GetItemShortText  ret 4
    reinterpret_cast<void*>(&dummy_str_0),  // 14: GetCurShortText   ret
    reinterpret_cast<void*>(&dummy_ret0_8), // 15: Draw/Format       ret 32
    reinterpret_cast<void*>(&dummy_ret0_0), // 16: Reset             ret
    reinterpret_cast<void*>(&dummy_ret0_0), // 17:                   ret
    reinterpret_cast<void*>(&dummy_ret0_0), // 18:                   ret
    reinterpret_cast<void*>(&dummy_ret0_1), // 19: Step              ret 4
    reinterpret_cast<void*>(&dummy_ret0_0), // 20:                   ret
    reinterpret_cast<void*>(&dummy_ret0_0), // 21:                   ret
    reinterpret_cast<void*>(&dummy_ret0_0), // 22: Prev              ret
    reinterpret_cast<void*>(&dummy_ret0_0), // 23: Next              ret
    reinterpret_cast<void*>(&dummy_ret0_1), // 24: SetCount          ret 4
    reinterpret_cast<void*>(&dummy_ret0_0), // 25: GetTotalHeight    ret
    reinterpret_cast<void*>(&dummy_rowh_1), // 26: GetRowHeight ->14 ret 4
    reinterpret_cast<void*>(&dummy_ret0_0), // 27:                   ret
};
struct DummyFEAccessor {
    void**   vtable;
    uint32_t pad[12];
};
static DummyFEAccessor g_dummyAccessor = { g_dummyAccVtable, {} };

using FEAccessorBaseInitFn = void(__thiscall*)(void* thisPtr);
static FEAccessorBaseInitFn g_origFEAccessorBaseInit = reinterpret_cast<FEAccessorBaseInitFn>(ADDR_FE_ACCESSOR_INIT);

void __fastcall hkComboBoxBaseInit(uint8_t* comboBox, void* /*edx*/) {
    g_origFEAccessorBaseInit(comboBox);
    if (!g_unloading && comboBox) {
        void** pAcc144 = reinterpret_cast<void**>(comboBox + 0x144);
        if (*pAcc144 == nullptr) {
            *pAcc144 = &g_dummyAccessor;
            void** pAcc140 = reinterpret_cast<void**>(comboBox + 0x140);
            if (*pAcc140 == nullptr) *pAcc140 = &g_dummyAccessor;
        }
    }
}

// Live Blt source dimensions read directly by patched dx7z.dll!
// Stretches 640x480 Menu/Loading cleanly to full 1920x1080, and 1920x1080 Race 1:1!
int  g_deskW = 1920, g_deskH = 1080;
bool g_dx7BackbufPatched  = false;
bool g_dx7ReadRectHooked  = false;
bool g_dx7WriteRectHooked = false;

using ThrashRect24Fn = int(__stdcall*)(int x, int y, int w, int h, void* buf, int flag);
ThrashRect24Fn g_origThrashReadRect24  = nullptr;
ThrashRect24Fn g_origThrashWriteRect24 = nullptr;

int __stdcall hkThrashReadRect24(int x, int y, int w, int h, void* dst, int flag) {
    if (!g_origThrashReadRect24) return 0;
    if (g_unloading) return g_origThrashReadRect24(x, y, w, h, dst, flag);
    if (!dst || w <= 0 || h <= 0 || x < 0 || y < 0) return 0;
    int surfW = g_hDx7 ? *reinterpret_cast<volatile int*>(reinterpret_cast<uintptr_t>(g_hDx7) + DX7_OFF_SURF_WIDTH)  : g_deskW;
    int surfH = g_hDx7 ? *reinterpret_cast<volatile int*>(reinterpret_cast<uintptr_t>(g_hDx7) + DX7_OFF_SURF_HEIGHT) : g_deskH;
    if (surfW <= 0 || surfH <= 0 || x + w > surfW || y + h > surfH) return 0;
    return g_origThrashReadRect24(x, y, w, h, dst, flag);
}

int __stdcall hkThrashWriteRect24(int x, int y, int w, int h, void* src, int flag) {
    if (!g_origThrashWriteRect24) return 0;
    if (g_unloading) return g_origThrashWriteRect24(x, y, w, h, src, flag);
    if (!src || w <= 0 || h <= 0 || x < 0 || y < 0) return 0;
    int surfW = g_hDx7 ? *reinterpret_cast<volatile int*>(reinterpret_cast<uintptr_t>(g_hDx7) + DX7_OFF_SURF_WIDTH)  : g_deskW;
    int surfH = g_hDx7 ? *reinterpret_cast<volatile int*>(reinterpret_cast<uintptr_t>(g_hDx7) + DX7_OFF_SURF_HEIGHT) : g_deskH;
    if (surfW <= 0 || surfH <= 0 || x + w > surfW || y + h > surfH) return 0;
    return g_origThrashWriteRect24(x, y, w, h, src, flag);
}

using SetCameraFn  = void(__thiscall*)(void* thisPtr, uint8_t* view);
using AIHighExecFn = void(__thiscall*)(void* thisPtr);

SetCameraFn  g_origSetCamera   = nullptr;
AIHighExecFn g_origAIHumanExec = reinterpret_cast<AIHighExecFn>(ADDR_AIHIGH_HUMAN_EXEC);

using GlobalMemoryStatusFn = VOID(WINAPI*)(LPMEMORYSTATUS);
using LoadLibraryAFn       = HMODULE(WINAPI*)(LPCSTR);
using CreateWindowExAFn    = HWND(WINAPI*)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
using SetWindowPosFn       = BOOL(WINAPI*)(HWND, HWND, int, int, int, int, UINT);
using MoveWindowFn         = BOOL(WINAPI*)(HWND, int, int, int, int, BOOL);
using SetWindowLongAFn     = LONG(WINAPI*)(HWND, int, LONG);
using GetCursorPosFn       = BOOL(WINAPI*)(LPPOINT);

GlobalMemoryStatusFn g_origGlobalMemStatus = nullptr;
LoadLibraryAFn       g_origLoadLibraryA    = nullptr;
CreateWindowExAFn    g_origCreateWindowExA = nullptr;
SetWindowPosFn       g_origSetWindowPos    = nullptr;
MoveWindowFn         g_origMoveWindow      = nullptr;
SetWindowLongAFn     g_origSetWindowLongA  = nullptr;
GetCursorPosFn       g_origGetCursorPos    = nullptr;
SetWindowPosFn       g_origDx7SetWindowPos = nullptr;
MoveWindowFn         g_origDx7MoveWindow   = nullptr;
WNDPROC              g_origGameWndProc     = nullptr;

HWND g_gameHwnd = nullptr;
HWND g_overlayHwnd = nullptr;
bool g_borderlessEnabled = true;

volatile bool  g_menuOpen    = true;
volatile bool  g_fly         = false;
volatile bool  g_noclip      = false;
volatile bool  g_freecam     = false;
volatile bool  g_autopilot   = false;
volatile bool  g_speedBoost  = false;
volatile bool  g_nitroHeld   = false;
volatile float g_boostPower  = 1.40f;

volatile bool  g_reqInitFly    = false;
volatile bool  g_reqInitCam    = false;
volatile bool  g_reqInitAuto   = false;
volatile bool  g_reqTpSave     = false;
volatile bool  g_reqTpLoad     = false;
volatile bool  g_reqTpCamOrHop = false;

volatile bool  g_inRace      = false;
volatile float g_hudKmh      = 0.0f;
volatile bool  g_hasSavedTp  = false;
char g_lastMsg[72] = "Win11 HD + Movies + Fixes OK!";

bool  g_wasInRace = false;
Vec3  g_savedPos = {};
Mat3  g_savedMat = {};

float g_flyYaw = 0.0f, g_flyPitch = 0.0f;
Vec3  g_flyVel = { 0, 0, 0 };

Vec3  g_camPos = {};
float g_camYaw = 0.0f, g_camPitch = 0.0f;
float g_mouseSens = 0.0026f;
int   g_cx = 960, g_cy = 540;

int   g_autoSlice = -1;
int   g_autoDir = 1;
float g_autoLane = 0.0f;
float g_autoSpeedMs = 0.0f;

LARGE_INTEGER g_qpcFreq = {}, g_qpcLast = {};
HFONT g_fontTitle = nullptr, g_fontBody = nullptr, g_fontBold = nullptr, g_fontSmall = nullptr;

// ---------------------------------------------------------------------------
// Engine Fix 1: GlobalMemoryStatus 512MB Cap
// ---------------------------------------------------------------------------
VOID WINAPI hkGlobalMemoryStatus(LPMEMORYSTATUS lpBuffer) {
    if (g_origGlobalMemStatus) g_origGlobalMemStatus(lpBuffer);
    if (lpBuffer) {
        constexpr DWORD CAP_512MB = 512u * 1024u * 1024u;
        if (lpBuffer->dwTotalPhys > CAP_512MB)     lpBuffer->dwTotalPhys     = CAP_512MB;
        if (lpBuffer->dwAvailPhys > CAP_512MB)     lpBuffer->dwAvailPhys     = CAP_512MB;
        if (lpBuffer->dwTotalPageFile > CAP_512MB) lpBuffer->dwTotalPageFile = CAP_512MB;
        if (lpBuffer->dwAvailPageFile > CAP_512MB) lpBuffer->dwAvailPageFile = CAP_512MB;
        if (lpBuffer->dwTotalVirtual > CAP_512MB)  lpBuffer->dwTotalVirtual  = CAP_512MB;
        if (lpBuffer->dwAvailVirtual > CAP_512MB)  lpBuffer->dwAvailVirtual  = CAP_512MB;
    }
}

// ---------------------------------------------------------------------------
// Engine Fix 2: Full-Screen Borderless 1920x1080 + Menu Mouse Scaling
// ---------------------------------------------------------------------------
static void enforce_borderless_window(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd) || !g_borderlessEnabled) return;
    LONG style = GetWindowLongA(hwnd, GWL_STYLE);
    LONG want  = (style & ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_BORDER | WS_DLGFRAME)) | WS_POPUP | WS_VISIBLE;
    if (style != want) {
        if (g_origSetWindowLongA) g_origSetWindowLongA(hwnd, GWL_STYLE, want);
        else SetWindowLongA(hwnd, GWL_STYLE, want);
    }
    LONG ex = GetWindowLongA(hwnd, GWL_EXSTYLE);
    LONG wantEx = ex & ~(WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_WINDOWEDGE);
    if (ex != wantEx) {
        if (g_origSetWindowLongA) g_origSetWindowLongA(hwnd, GWL_EXSTYLE, wantEx);
        else SetWindowLongA(hwnd, GWL_EXSTYLE, wantEx);
    }
    if (g_origSetWindowPos)
        g_origSetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, g_deskW, g_deskH, SWP_FRAMECHANGED | SWP_NOACTIVATE);
    else
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, g_deskW, g_deskH, SWP_FRAMECHANGED | SWP_NOACTIVATE);
}

static void scale_menu_point(LONG& x, LONG& y) {
    if (!g_dx7Patched || !g_hDx7 || g_inRace || g_freecam || g_fly || g_noclip) return;
    uint32_t rw = *reinterpret_cast<volatile uint32_t*>(reinterpret_cast<uintptr_t>(g_hDx7) + DX7_OFF_SURF_WIDTH);
    uint32_t rh = *reinterpret_cast<volatile uint32_t*>(reinterpret_cast<uintptr_t>(g_hDx7) + DX7_OFF_SURF_HEIGHT);
    if (rw >= 320 && rh >= 240 && (static_cast<int>(rw) != g_deskW || static_cast<int>(rh) != g_deskH)) {
        x = (x * static_cast<LONG>(rw)) / g_deskW;
        y = (y * static_cast<LONG>(rh)) / g_deskH;
    }
}

static LRESULT CALLBACK hkGameWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (!g_unloading && g_dx7Patched && !g_inRace) {
        switch (msg) {
            case WM_MOUSEMOVE:
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN:
            case WM_RBUTTONUP:
            case WM_MBUTTONDOWN:
            case WM_MBUTTONUP: {
                LONG x = static_cast<short>(LOWORD(lp));
                LONG y = static_cast<short>(HIWORD(lp));
                scale_menu_point(x, y);
                lp = MAKELPARAM(static_cast<WORD>(x), static_cast<WORD>(y));
                break;
            }
        }
    }
    return CallWindowProcA(g_origGameWndProc, hwnd, msg, wp, lp);
}

static void attach_game_hwnd(HWND hwnd) {
    if (!hwnd || hwnd == g_overlayHwnd || hwnd == g_gameHwnd) return;
    g_gameHwnd = hwnd;
    enforce_borderless_window(hwnd);
    if (!g_origGameWndProc) {
        WNDPROC prev = reinterpret_cast<WNDPROC>(
            g_origSetWindowLongA ? g_origSetWindowLongA(hwnd, GWL_WNDPROC, reinterpret_cast<LONG>(&hkGameWndProc))
                                 : SetWindowLongA(hwnd, GWL_WNDPROC, reinterpret_cast<LONG>(&hkGameWndProc)));
        if (prev && prev != &hkGameWndProc) g_origGameWndProc = prev;
    }
}

BOOL WINAPI hkGetCursorPos(LPPOINT lpPoint) {
    BOOL ok = g_origGetCursorPos ? g_origGetCursorPos(lpPoint) : GetCursorPos(lpPoint);
    if (ok && lpPoint && !g_unloading && g_dx7Patched && !g_inRace && !g_freecam && !g_fly && !g_noclip) {
        scale_menu_point(lpPoint->x, lpPoint->y);
    }
    return ok;
}

HWND WINAPI hkCreateWindowExA(DWORD exStyle, LPCSTR cls, LPCSTR title, DWORD style,
                              int x, int y, int w, int h, HWND parent, HMENU menu, HINSTANCE inst, LPVOID param) {
    bool isMain = (parent == nullptr) && ((w >= 320 && h >= 240) ||
                  (cls && _stricmp(cls, "Porsche") == 0) ||
                  (title && std::strstr(title, "Porsche") != nullptr));
    if (isMain && g_borderlessEnabled) {
        style = (style & ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_BORDER | WS_DLGFRAME)) | WS_POPUP | WS_VISIBLE;
        exStyle &= ~(WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_WINDOWEDGE);
        x = 0; y = 0; w = g_deskW; h = g_deskH;
    }
    HWND hwnd = g_origCreateWindowExA(exStyle, cls, title, style, x, y, w, h, parent, menu, inst, param);
    if (hwnd && isMain) attach_game_hwnd(hwnd);
    return hwnd;
}

BOOL WINAPI hkSetWindowPos(HWND hwnd, HWND after, int x, int y, int cx, int cy, UINT flags) {
    SetWindowPosFn orig = g_origSetWindowPos ? g_origSetWindowPos : g_origDx7SetWindowPos;
    if (!g_unloading && g_borderlessEnabled && hwnd && hwnd == g_gameHwnd) {
        return orig(hwnd, HWND_NOTOPMOST, 0, 0, g_deskW, g_deskH, (flags & ~(SWP_NOSIZE | SWP_NOMOVE)) | SWP_NOACTIVATE);
    }
    return orig(hwnd, after, x, y, cx, cy, flags);
}

BOOL WINAPI hkMoveWindow(HWND hwnd, int x, int y, int w, int h, BOOL repaint) {
    MoveWindowFn orig = g_origMoveWindow ? g_origMoveWindow : g_origDx7MoveWindow;
    if (!g_unloading && g_borderlessEnabled && hwnd && hwnd == g_gameHwnd) {
        return orig(hwnd, 0, 0, g_deskW, g_deskH, repaint);
    }
    return orig(hwnd, x, y, w, h, repaint);
}

LONG WINAPI hkSetWindowLongA(HWND hwnd, int idx, LONG val) {
    if (!g_unloading && g_borderlessEnabled && hwnd && hwnd == g_gameHwnd) {
        if (idx == GWL_STYLE) {
            val = (val & ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_BORDER | WS_DLGFRAME)) | WS_POPUP | WS_VISIBLE;
        } else if (idx == GWL_EXSTYLE) {
            val &= ~(WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_WINDOWEDGE);
        }
    }
    return g_origSetWindowLongA(hwnd, idx, val);
}

static void patch_dx7z(HMODULE hDx7) {
    if (!hDx7 || g_dx7Patched) return;
    auto base = reinterpret_cast<uintptr_t>(hDx7);

    const uint8_t expSet[7] = { 0x8B, 0x9C, 0x24, 0x7C, 0x01, 0x00, 0x00 };
    const uint8_t expBlt[2] = { 0x75, 0x57 };
    if (std::memcmp(reinterpret_cast<void*>(base + DX7_OFF_SET_WIN_MOV), expSet, 7) != 0 ||
        std::memcmp(reinterpret_cast<void*>(base + DX7_OFF_BLT_BRANCH), expBlt, 2) != 0) {
        return;
    }

    // 1. Force native windowed mode (DDSCL_NORMAL, zero SetDisplayMode black-screen delay)
    uint32_t one = 1;
    write_mem(base + DX7_OFF_IS_WINDOWED, &one, 4, false);
    const uint8_t forceEbx1[7] = { 0xBB, 0x01, 0x00, 0x00, 0x00, 0x90, 0x90 };
    write_mem(base + DX7_OFF_SET_WIN_MOV, forceEbx1, 7, true);

    const uint8_t nops6[6] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
    for (uintptr_t rva : DX7_OFF_WIN_RESETS) {
        auto* p = reinterpret_cast<uint8_t*>(base + rva);
        if (p[0] == 0x89 && p[1] == 0x2D) write_mem(base + rva, nops6, 6, true);
    }

    // 2. Always stretch-blit backbuffer to full GetClientRect (1920x1080)
    const uint8_t nops2[2] = { 0x90, 0x90 };
    write_mem(base + DX7_OFF_BLT_BRANCH, nops2, 2, true);

    // 3. CRITICAL FIX: Let dx7z.dll create the backbuffer at Porsche.exe's EXACT requested size [esi]
    //    (640x480 for Intro Movies, Loading Screen Animation & Menu; native resolution for Race!)
    //    instead of overriding it with GetClientRect (1920x1080), so movies & loading screens draw at (0,0)
    //    and hardware-stretch cleanly across the entire 1920x1080 borderless monitor!
    const uint8_t expJne1[2] = { 0x75, 0x26 };
    const uint8_t expJne2[2] = { 0x75, 0x22 };
    if (std::memcmp(reinterpret_cast<void*>(base + DX7_OFF_BACKBUF_JNE1), expJne1, 2) == 0 &&
        std::memcmp(reinterpret_cast<void*>(base + DX7_OFF_BACKBUF_JNE2), expJne2, 2) == 0) {
        write_mem(base + DX7_OFF_BACKBUF_JNE1, nops2, 2, true);
        write_mem(base + DX7_OFF_BACKBUF_JNE2, nops2, 2, true);
        g_dx7BackbufPatched = true;
    }

    // 4. Bounds-check _THRASH_readrect / _THRASH_writerect (fixes classic 0x600150DD crash when sun lens flare passes y=-2!)
    const uint8_t expReadCall[5]  = { 0xE8, 0x50, 0x2A, 0x00, 0x00 };
    if (std::memcmp(reinterpret_cast<void*>(base + DX7_OFF_READRECT_CALL), expReadCall, 5) == 0) {
        g_origThrashReadRect24 = reinterpret_cast<ThrashRect24Fn>(base + DX7_OFF_READRECT24);
        uint8_t patch[5] = { 0xE8, 0, 0, 0, 0 };
        int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hkThrashReadRect24) - (base + DX7_OFF_READRECT_CALL + 5));
        std::memcpy(patch + 1, &rel, 4);
        if (write_mem(base + DX7_OFF_READRECT_CALL, patch, 5, true))
            g_dx7ReadRectHooked = true;
    }
    const uint8_t expWriteCall[5] = { 0xE8, 0xC0, 0x2A, 0x00, 0x00 };
    if (std::memcmp(reinterpret_cast<void*>(base + DX7_OFF_WRITERECT_CALL), expWriteCall, 5) == 0) {
        g_origThrashWriteRect24 = reinterpret_cast<ThrashRect24Fn>(base + DX7_OFF_WRITERECT24);
        uint8_t patch[5] = { 0xE8, 0, 0, 0, 0 };
        int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hkThrashWriteRect24) - (base + DX7_OFF_WRITERECT_CALL + 5));
        std::memcpy(patch + 1, &rel, 4);
        if (write_mem(base + DX7_OFF_WRITERECT_CALL, patch, 5, true))
            g_dx7WriteRectHooked = true;
    }

    hook_iat(hDx7, "USER32.dll", "SetWindowPos", reinterpret_cast<void*>(&hkSetWindowPos), reinterpret_cast<void**>(&g_origDx7SetWindowPos));
    hook_iat(hDx7, "USER32.dll", "MoveWindow",   reinterpret_cast<void*>(&hkMoveWindow),   reinterpret_cast<void**>(&g_origDx7MoveWindow));

    g_hDx7 = hDx7;
    g_dx7Patched = true;
}

HMODULE WINAPI hkLoadLibraryA(LPCSTR libName) {
    // Block gimme.dll (classic NFS5 Win10/11 crash at gimme.dll+0x1055E0 on Menu Continue!)
    // Verified at Porsche.exe 0x004DBE11: if LoadLibraryA returns NULL, game cleanly skips ConvertFile.
    if (!g_unloading && libName && (std::strstr(libName, "gimme") != nullptr || std::strstr(libName, "GIMME") != nullptr)) {
        return nullptr;
    }
    HMODULE h = g_origLoadLibraryA(libName);
    if (!g_unloading && h && libName && (std::strstr(libName, "dx7z") != nullptr || std::strstr(libName, "DX7Z") != nullptr)) {
        patch_dx7z(h);
    }
    return h;
}

// ---------------------------------------------------------------------------
// Safe Game Memory Accessors
// ---------------------------------------------------------------------------
static uint8_t* get_player_car() {
    uint32_t total = *reinterpret_cast<volatile uint32_t*>(ADDR_CARS_TOTAL_NUM);
    uint32_t idx   = *reinterpret_cast<volatile uint32_t*>(ADDR_LOCAL_CAR_IDX);
    if (total == 0 || total > 32 || idx >= total) return nullptr;
    uint32_t carAddr = reinterpret_cast<volatile uint32_t*>(ADDR_CARS_LIST)[idx];
    if (carAddr < 0x10000) return nullptr;
    return reinterpret_cast<uint8_t*>(carAddr);
}

static bool get_track_slices(const TrackSlice*& outSlices, int& outCount) {
    outSlices = nullptr; outCount = 0;
    uint32_t trkAddr = *reinterpret_cast<volatile uint32_t*>(ADDR_TRACK_SLICE_PTR);
    if (trkAddr < 0x10000) return false;
    int cnt = *reinterpret_cast<int*>(trkAddr);
    uint32_t arrAddr = *reinterpret_cast<uint32_t*>(trkAddr + 0x0C);
    if (cnt < 10 || cnt > 20000 || arrAddr < 0x10000) return false;
    outSlices = reinterpret_cast<const TrackSlice*>(arrAddr);
    outCount = cnt;
    return true;
}

static int find_closest_slice(const TrackSlice* slices, int count, const Vec3& pos, int hint) {
    int best = 0;
    float bestD2 = 1e30f;
    if (hint >= 0 && hint < count) {
        for (int d = -45; d <= 45; ++d) {
            int i = (hint + d + count) % count;
            float dx = slices[i].center.x - pos.x;
            float dy = slices[i].center.y - pos.y;
            float dz = slices[i].center.z - pos.z;
            float d2 = dx*dx + dy*dy + dz*dz;
            if (d2 < bestD2) { bestD2 = d2; best = i; }
        }
        if (bestD2 < 2500.0f) return best;
    }
    for (int i = 0; i < count; ++i) {
        float dx = slices[i].center.x - pos.x;
        float dy = slices[i].center.y - pos.y;
        float dz = slices[i].center.z - pos.z;
        float d2 = dx*dx + dy*dy + dz*dz;
        if (d2 < bestD2) { bestD2 = d2; best = i; }
    }
    return best;
}

static void set_noclip(bool enable) {
    if (enable == g_noclip) return;
    if (enable) {
        // Must pop x87 FPU stack (DD D8 = fstp st(0)) instead of raw NOPs to prevent FPU stack overflow!
        const uint8_t popNops[6] = { 0xDD, 0xD8, 0x90, 0x90, 0x90, 0x90 };
        for (int i = 0; i < 3; ++i) {
            if (std::memcmp(reinterpret_cast<void*>(NOCLIP_SITES[i].addr), NOCLIP_SITES[i].orig, 6) == 0) {
                if (write_mem(NOCLIP_SITES[i].addr, popNops, 6))
                    g_noclipPatched[i] = true;
            }
        }
        g_noclip = true;
    } else {
        for (int i = 0; i < 3; ++i) {
            if (g_noclipPatched[i]) {
                write_mem(NOCLIP_SITES[i].addr, NOCLIP_SITES[i].orig, 6);
                g_noclipPatched[i] = false;
            }
        }
        g_noclip = false;
    }
}

// ---------------------------------------------------------------------------
// On-Rails 3D Spline Autopilot (ZERO drift, automatic overtaking!)
// ---------------------------------------------------------------------------
static void step_on_rails_autopilot(uint8_t* car, float dt) {
    const TrackSlice* slices = nullptr;
    int count = 0;
    if (!get_track_slices(slices, count)) return;

    Vec3 pos = *reinterpret_cast<Vec3*>(car + OFF_CAR_POS);
    Vec3 vel = *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL);
    Mat3 mat = *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT);
    if (!is_finite3(pos) || !is_finite3(mat.f)) return;

    if (g_reqInitAuto || g_autoSlice < 0 || g_autoSlice >= count) {
        g_reqInitAuto = false;
        g_autoSlice = find_closest_slice(slices, count, pos, -1);
        int nxt = (g_autoSlice + 1) % count;
        Vec3 tan = norm3({ slices[nxt].center.x - slices[g_autoSlice].center.x,
                           slices[nxt].center.y - slices[g_autoSlice].center.y,
                           slices[nxt].center.z - slices[g_autoSlice].center.z });
        g_autoDir = (dot3(tan, mat.f) >= 0.0f) ? 1 : -1;
        g_autoLane = 0.0f;
        g_autoSpeedMs = is_finite3(vel) ? clampf(len3(vel), 10.0f, 110.0f) : 25.0f;
    } else {
        g_autoSlice = find_closest_slice(slices, count, pos, g_autoSlice);
    }

    const TrackSlice& curS = slices[g_autoSlice];
    int iNear = (g_autoSlice + g_autoDir * 4  + count * 2) % count;
    int iMid  = (g_autoSlice + g_autoDir * 9  + count * 2) % count;
    int iFar  = (g_autoSlice + g_autoDir * 16 + count * 2) % count;

    Vec3 tanNow = norm3({ slices[iNear].center.x - curS.center.x,
                          slices[iNear].center.y - curS.center.y,
                          slices[iNear].center.z - curS.center.z });
    Vec3 tanFar = norm3({ slices[iFar].center.x - slices[iMid].center.x,
                          slices[iFar].center.y - slices[iMid].center.y,
                          slices[iFar].center.z - slices[iMid].center.z });
    Vec3 roadUp    = is_finite3(curS.normal) ? norm3(curS.normal, { 0, 1, 0 }) : Vec3{ 0, 1, 0 };
    Vec3 roadRight = norm3(cross3(roadUp, tanNow), { 1, 0, 0 });

    float halfL = clampf(curS.leftWidth  - 1.8f, 1.5f, 4.5f);
    float halfR = clampf(curS.rightWidth - 1.8f, 1.5f, 4.5f);

    float desiredLane = 0.0f;
    uint32_t totalCars = *reinterpret_cast<volatile uint32_t*>(ADDR_CARS_TOTAL_NUM);
    if (totalCars > 1 && totalCars <= 32) {
        float closestAhead = 55.0f;
        for (uint32_t i = 0; i < totalCars; ++i) {
            uint32_t otherAddr = reinterpret_cast<volatile uint32_t*>(ADDR_CARS_LIST)[i];
            if (otherAddr < 0x10000 || reinterpret_cast<uint8_t*>(otherAddr) == car) continue;
            Vec3 opos = *reinterpret_cast<Vec3*>(reinterpret_cast<uint8_t*>(otherAddr) + OFF_CAR_POS);
            if (!is_finite3(opos)) continue;
            Vec3 rel = { opos.x - pos.x, opos.y - pos.y, opos.z - pos.z };
            float ahead = dot3(rel, tanNow);
            if (ahead > -2.0f && ahead < closestAhead) {
                Vec3 relFromCenter = { opos.x - curS.center.x, 0.0f, opos.z - curS.center.z };
                float otherLat = dot3(relFromCenter, roadRight);
                if (std::fabs(otherLat - g_autoLane) < 3.4f) {
                    closestAhead = ahead;
                    desiredLane = (otherLat >= 0.0f) ? -halfL : halfR;
                }
            }
        }
    }
    g_autoLane += (desiredLane - g_autoLane) * clampf(dt * 5.5f, 0.0f, 1.0f);

    Vec3 target = {
        slices[iNear].center.x + roadRight.x * g_autoLane,
        slices[iNear].center.y + 0.35f,
        slices[iNear].center.z + roadRight.z * g_autoLane
    };

    float align    = clampf(dot3(tanNow, tanFar), 0.0f, 1.0f);
    float baseKmh  = 175.0f + 135.0f * (align * align);
    float targetMs = clampf((baseKmh * g_boostPower) / 3.6f, 20.0f, 108.0f); // safe cap ~390 km/h (no RPM/physics overflow!)

    float accelRate = (targetMs > g_autoSpeedMs) ? (34.0f * g_boostPower) : 55.0f;
    if (g_autoSpeedMs < targetMs)
        g_autoSpeedMs = (g_autoSpeedMs + accelRate * dt > targetMs) ? targetMs : (g_autoSpeedMs + accelRate * dt);
    else
        g_autoSpeedMs = (g_autoSpeedMs - accelRate * dt < targetMs) ? targetMs : (g_autoSpeedMs - accelRate * dt);

    Vec3 toTarget = norm3({ target.x - pos.x, target.y - pos.y, target.z - pos.z }, tanNow);
    Vec3 newF = norm3(lerp3(mat.f, toTarget, clampf(dt * 16.0f, 0.0f, 1.0f)), toTarget);
    Vec3 newR = norm3(cross3(roadUp, newF), roadRight);
    Vec3 newU = norm3(cross3(newF, newR), roadUp);

    Vec3 idealCenter = {
        curS.center.x + roadRight.x * g_autoLane,
        curS.center.y + 0.35f,
        curS.center.z + roadRight.z * g_autoLane
    };
    Vec3 nextPos = {
        pos.x + newF.x * g_autoSpeedMs * dt,
        pos.y + (idealCenter.y - pos.y) * clampf(dt * 14.0f, 0.0f, 1.0f),
        pos.z + newF.z * g_autoSpeedMs * dt
    };
    Vec3 dev = { nextPos.x - idealCenter.x, 0.0f, nextPos.z - idealCenter.z };
    float latErr = dot3(dev, roadRight);
    float pull = clampf(dt * 9.0f, 0.0f, 0.6f);
    nextPos.x -= roadRight.x * latErr * pull;
    nextPos.z -= roadRight.z * latErr * pull;

    Vec3 railVel = { newF.x * g_autoSpeedMs, newF.y * g_autoSpeedMs, newF.z * g_autoSpeedMs };
    *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT)   = { newR, newU, newF };
    *reinterpret_cast<Vec3*>(car + OFF_CAR_POS)      = nextPos;
    *reinterpret_cast<Vec3*>(car + OFF_CAR_PREV_POS) = nextPos;
    *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL)      = railVel;
    *reinterpret_cast<uint8_t*>(car + OFF_CAR_GAS)   = 255;
    *reinterpret_cast<uint8_t*>(car + OFF_CAR_BRAKE) = 0;
    *reinterpret_cast<int32_t*>(car + OFF_CAR_STEER) = 0;
}

// Safe Nitro / Speed Boost (clamped to <=370 km/h so physics/RPM tables never crash on classic cars!)
static void apply_manual_boost(uint8_t* car, float dt, float power, float maxKmh) {
    Vec3 vel = *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL);
    Mat3 mat = *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT);
    if (!is_finite3(vel) || !is_finite3(mat.f) || !is_finite3(mat.r)) return;
    if (len3(mat.f) < 0.8f || len3(mat.r) < 0.8f) return;

    float fwdSpeed = dot3(vel, mat.f);
    float latSpeed = dot3(vel, mat.r);
    float maxMs    = clampf(maxKmh, 100.0f, 370.0f) / 3.6f;

    if (std::fabs(latSpeed) > 0.3f) {
        float damp = clampf(dt * 8.0f, 0.0f, 0.45f);
        vel.x -= mat.r.x * latSpeed * damp;
        vel.z -= mat.r.z * latSpeed * damp;
    }
    if (fwdSpeed < maxMs) {
        float accel = 26.0f * clampf(power, 1.0f, 2.5f) * dt;
        if (fwdSpeed + accel > maxMs) accel = maxMs - fwdSpeed;
        if (accel > 0.0f) {
            vel.x += mat.f.x * accel;
            vel.z += mat.f.z * accel;
        }
    }
    if (is_finite3(vel) && len3(vel) < 120.0f) {
        *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL) = vel;
    }
}

void __fastcall hkAIHighHumanExecute(void* thisPtr, void* /*edx*/) {
    if (!g_unloading && g_autopilot && !g_fly && !g_noclip) return;
    g_origAIHumanExec(thisPtr);
}

// ---------------------------------------------------------------------------
// Clean hook restoration (safe DLL unload on F10)
// ---------------------------------------------------------------------------
static void restore_all_hooks() {
    HMODULE exeMod = GetModuleHandleA(nullptr);

    if (g_gameHwnd && IsWindow(g_gameHwnd) && g_origGameWndProc) {
        if (g_origSetWindowLongA)
            g_origSetWindowLongA(g_gameHwnd, GWL_WNDPROC, reinterpret_cast<LONG>(g_origGameWndProc));
        else
            SetWindowLongA(g_gameHwnd, GWL_WNDPROC, reinterpret_cast<LONG>(g_origGameWndProc));
        g_origGameWndProc = nullptr;
    }

    if (g_hDx7) {
        auto base = reinterpret_cast<uintptr_t>(g_hDx7);
        if (g_dx7ReadRectHooked) {
            const uint8_t origReadCall[5] = { 0xE8, 0x50, 0x2A, 0x00, 0x00 };
            write_mem(base + DX7_OFF_READRECT_CALL, origReadCall, 5, true);
            g_dx7ReadRectHooked = false;
        }
        if (g_dx7WriteRectHooked) {
            const uint8_t origWriteCall[5] = { 0xE8, 0xC0, 0x2A, 0x00, 0x00 };
            write_mem(base + DX7_OFF_WRITERECT_CALL, origWriteCall, 5, true);
            g_dx7WriteRectHooked = false;
        }
        if (g_dx7BackbufPatched) {
            const uint8_t origJne1[2] = { 0x75, 0x26 };
            const uint8_t origJne2[2] = { 0x75, 0x22 };
            write_mem(base + DX7_OFF_BACKBUF_JNE1, origJne1, 2, true);
            write_mem(base + DX7_OFF_BACKBUF_JNE2, origJne2, 2, true);
            g_dx7BackbufPatched = false;
        }
        if (g_origDx7SetWindowPos) hook_iat(g_hDx7, "USER32.dll", "SetWindowPos", reinterpret_cast<void*>(g_origDx7SetWindowPos), nullptr);
        if (g_origDx7MoveWindow)   hook_iat(g_hDx7, "USER32.dll", "MoveWindow",   reinterpret_cast<void*>(g_origDx7MoveWindow),   nullptr);
        g_origDx7SetWindowPos = nullptr;
        g_origDx7MoveWindow   = nullptr;
    }

    if (g_origGlobalMemStatus) { hook_iat(exeMod, "KERNEL32.dll", "GlobalMemoryStatus", reinterpret_cast<void*>(g_origGlobalMemStatus), nullptr); g_origGlobalMemStatus = nullptr; }
    if (g_origLoadLibraryA)    { hook_iat(exeMod, "KERNEL32.dll", "LoadLibraryA",       reinterpret_cast<void*>(g_origLoadLibraryA),    nullptr); g_origLoadLibraryA    = nullptr; }
    if (g_origCreateWindowExA) { hook_iat(exeMod, "USER32.dll",   "CreateWindowExA",    reinterpret_cast<void*>(g_origCreateWindowExA), nullptr); g_origCreateWindowExA = nullptr; }
    if (g_origSetWindowPos)    { hook_iat(exeMod, "USER32.dll",   "SetWindowPos",       reinterpret_cast<void*>(g_origSetWindowPos),    nullptr); g_origSetWindowPos    = nullptr; }
    if (g_origMoveWindow)      { hook_iat(exeMod, "USER32.dll",   "MoveWindow",         reinterpret_cast<void*>(g_origMoveWindow),      nullptr); g_origMoveWindow      = nullptr; }
    if (g_origSetWindowLongA)  { hook_iat(exeMod, "USER32.dll",   "SetWindowLongA",     reinterpret_cast<void*>(g_origSetWindowLongA),  nullptr); g_origSetWindowLongA  = nullptr; }
    if (g_origGetCursorPos)    { hook_iat(exeMod, "USER32.dll",   "GetCursorPos",       reinterpret_cast<void*>(g_origGetCursorPos),    nullptr); g_origGetCursorPos    = nullptr; }

    if (g_aiHooked) {
        uintptr_t origFn = ADDR_AIHIGH_HUMAN_EXEC;
        write_mem(ADDR_AIHIGH_HUMAN_VT0, &origFn, 4, false);
        g_aiHooked = false;
    }
    if (g_comboHooked) {
        write_mem(ADDR_COMBO_BASEINIT_CALL, ORIG_COMBO_CALL, 5, true);
        g_comboHooked = false;
    }
    if (g_moviePatched) {
        write_mem(ADDR_MOVIE_MODE_LOAD, ORIG_MOVIE_MODE, 4, true);
        g_moviePatched = false;
    }
    if (g_timerActive) {
        timeEndPeriod(1);
        g_timerActive = false;
    }
    if (g_setCamHooked) {
        write_mem(ADDR_SET_CAMERA, g_origPrologue, HOOK_LEN, true);
        g_setCamHooked = false;
    }
}

// ---------------------------------------------------------------------------
// Compact, Double-Buffered HUD Overlay (Works Everywhere: Menu + Race!)
// ---------------------------------------------------------------------------
static BOOL CALLBACK EnumGameWndProc(HWND hwnd, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId() && hwnd != g_overlayHwnd && IsWindowVisible(hwnd)) {
        RECT r = {};
        GetWindowRect(hwnd, &r);
        if ((r.right - r.left) >= 320 && (r.bottom - r.top) >= 240) {
            attach_game_hwnd(hwnd);
            return FALSE;
        }
    }
    return TRUE;
}

static void draw_row(HDC hdc, int y, const char* key, const char* label, const char* badge, COLORREF badgeCol, bool active) {
    SetTextColor(hdc, RGB(110, 185, 255));
    TextOutA(hdc, 10, y, key, static_cast<int>(std::strlen(key)));
    SetTextColor(hdc, active ? RGB(240, 244, 250) : RGB(180, 188, 202));
    TextOutA(hdc, 62, y, label, static_cast<int>(std::strlen(label)));
    if (badge && badge[0]) {
        SelectObject(hdc, g_fontBold);
        SetTextColor(hdc, badgeCol);
        RECT br = { 215, y, 298, y + 16 };
        DrawTextA(hdc, badge, -1, &br, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        SelectObject(hdc, g_fontBody);
    }
}

static LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int W = rc.right, H = rc.bottom;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
        HGDIOBJ oldBmp = SelectObject(memDC, bmp);

        HBRUSH bg = CreateSolidBrush(RGB(14, 16, 22));
        FillRect(memDC, &rc, bg);
        DeleteObject(bg);

        RECT bar = { 0, 0, W, 3 };
        HBRUSH accent = CreateSolidBrush(RGB(56, 152, 255));
        FillRect(memDC, &bar, accent);
        DeleteObject(accent);

        HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(50, 60, 82));
        HGDIOBJ oldPen = SelectObject(memDC, borderPen);
        HGDIOBJ oldBr  = SelectObject(memDC, GetStockObject(NULL_BRUSH));
        Rectangle(memDC, 0, 0, W, H);
        SelectObject(memDC, oldPen);
        SelectObject(memDC, oldBr);
        DeleteObject(borderPen);

        SetBkMode(memDC, TRANSPARENT);
        HGDIOBJ oldFont = SelectObject(memDC, g_fontTitle);
        SetTextColor(memDC, RGB(255, 205, 75));
        TextOutA(memDC, 10, 8, "NFS5 HD MOD", 11);

        SelectObject(memDC, g_fontSmall);
        SetTextColor(memDC, g_inRace ? RGB(80, 235, 140) : RGB(130, 145, 170));
        RECT hr = { 120, 9, W - 10, 24 };
        DrawTextA(memDC, g_inRace ? "RACE | [INS] Hide" : "MENU | [INS] Hide", -1, &hr, DT_RIGHT | DT_SINGLELINE);

        RECT sep1 = { 10, 27, W - 10, 28 };
        HBRUSH sepBr = CreateSolidBrush(RGB(36, 42, 56));
        FillRect(memDC, &sep1, sepBr);

        SelectObject(memDC, g_fontBody);
        const COLORREF cOn  = RGB(72, 242, 145);
        const COLORREF cHot = RGB(255, 168, 56);
        const COLORREF cOff = RGB(102, 112, 128);

        int y = 33, dy = 17;
        draw_row(memDC, y, "F1",      "Fly Car (Mouse+WASD)",  g_fly ? "ON" : "OFF", g_fly ? cOn : cOff, g_fly); y += dy;
        draw_row(memDC, y, "F2",      "Noclip (No Walls)",     g_noclip ? "ON" : "OFF", g_noclip ? cOn : cOff, g_noclip); y += dy;
        draw_row(memDC, y, "F3",      "Freecam (Mouse+IJKL)",  g_freecam ? "ON" : "OFF", g_freecam ? cOn : cOff, g_freecam); y += dy;
        char autoBuf[24];
        std::snprintf(autoBuf, sizeof(autoBuf), "%s x%.1f", g_autopilot ? "RAILS" : "OFF", g_boostPower);
        draw_row(memDC, y, "F4",      "Autopilot (PgUp/Dn)",   autoBuf, g_autopilot ? cOn : cOff, g_autopilot); y += dy;
        const char* bTxt = g_nitroHeld ? "NITRO!" : (g_speedBoost ? "ON" : "OFF");
        draw_row(memDC, y, "X / F8",  "Speed Boost / Nitro",   bTxt, g_nitroHeld ? cHot : (g_speedBoost ? cOn : cOff), g_nitroHeld || g_speedBoost); y += dy;
        draw_row(memDC, y, "F5 / F6", "Save / Load Teleport",  g_hasSavedTp ? "SAVED" : "-", g_hasSavedTp ? cOn : cOff, g_hasSavedTp); y += dy;
        draw_row(memDC, y, "F7 / F10","TP->Cam / Unload",      g_dx7Patched ? "1080p" : "", cOn, false); y += dy + 4;

        RECT sep2 = { 10, y, W - 10, y + 1 };
        FillRect(memDC, &sep2, sepBr);
        DeleteObject(sepBr);
        y += 5;

        SelectObject(memDC, g_fontSmall);
        char foot[96];
        if (g_inRace) std::snprintf(foot, sizeof(foot), "%.0f km/h | %s", g_hudKmh, g_lastMsg);
        else          std::snprintf(foot, sizeof(foot), "%s", g_lastMsg);
        SetTextColor(memDC, RGB(165, 200, 235));
        TextOutA(memDC, 10, y, foot, static_cast<int>(std::strlen(foot)));

        SelectObject(memDC, oldFont);
        BitBlt(hdc, 0, 0, W, H, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(bmp);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static DWORD WINAPI OverlayThread(LPVOID) {
    WNDCLASSA wc = {};
    wc.lpfnWndProc = OverlayWndProc;
    wc.hInstance = g_hModule;
    wc.lpszClassName = "NFS5InternalHudOverlayV10";
    RegisterClassA(&wc);

    g_fontTitle = CreateFontA(15, 0, 0, 0, FW_BOLD,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    g_fontBody  = CreateFontA(13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    g_fontBold  = CreateFontA(13, 0, 0, 0, FW_BOLD,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    g_fontSmall = CreateFontA(12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Consolas");

    constexpr int W = 308, H = 186;
    g_overlayHwnd = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        wc.lpszClassName, "", WS_POPUP,
        14, 14, W, H, nullptr, nullptr, g_hModule, nullptr);
    if (!g_overlayHwnd) return 0;

    SetLayeredWindowAttributes(g_overlayHwnd, 0, 226, LWA_ALPHA);
    ShowWindow(g_overlayHwnd, SW_SHOWNOACTIVATE);

    KeyEdge keys;
    MSG msg = {};
    DWORD lastRepaint = 0;
    bool wasVisible = true;

    while (!g_unloading) {
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }

        // Keep WIDESCREEN=0 (no black letterbox bars) + force native 1920x1080x32 for races!
        if (*reinterpret_cast<volatile uint32_t*>(ADDR_OPT_WIDESCREEN) != 0)
            *reinterpret_cast<volatile uint32_t*>(ADDR_OPT_WIDESCREEN) = 0;
        if (*reinterpret_cast<volatile uint32_t*>(ADDR_OPT_WIDTH) != static_cast<uint32_t>(g_deskW))
            *reinterpret_cast<volatile uint32_t*>(ADDR_OPT_WIDTH) = static_cast<uint32_t>(g_deskW);
        if (*reinterpret_cast<volatile uint32_t*>(ADDR_OPT_HEIGHT) != static_cast<uint32_t>(g_deskH))
            *reinterpret_cast<volatile uint32_t*>(ADDR_OPT_HEIGHT) = static_cast<uint32_t>(g_deskH);
        if (*reinterpret_cast<volatile uint32_t*>(ADDR_OPT_DEPTH) != 32)
            *reinterpret_cast<volatile uint32_t*>(ADDR_OPT_DEPTH) = 32;

        if (!g_dx7Patched) {
            if (HMODULE hDx7 = GetModuleHandleA("dx7z.dll")) patch_dx7z(hDx7);
        }

        uint8_t* car = get_player_car();
        bool inRace  = (car != nullptr);
        g_inRace     = inRace;

        if (keys.pressed(VK_INSERT)) { g_menuOpen = !g_menuOpen; play_tone(g_menuOpen ? 820 : 520, 35); }
        if (keys.pressed(VK_F1)) {
            g_fly = !g_fly;
            if (g_fly) { g_autopilot = false; g_speedBoost = false; g_reqInitFly = true; }
            play_tone(g_fly ? 1050 : 600, 45);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), g_fly ? "Fly ON (Mouse+WASD)" : "Fly OFF");
        }
        if (keys.pressed(VK_F2)) {
            set_noclip(!g_noclip);
            if (g_noclip) { g_autopilot = false; g_speedBoost = false; g_reqInitFly = true; }
            play_tone(g_noclip ? 1050 : 600, 45);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), g_noclip ? "Noclip ON (Mouse+WASD)" : "Noclip OFF");
        }
        if (keys.pressed(VK_F3)) {
            g_freecam = !g_freecam;
            if (g_freecam) g_reqInitCam = true;
            play_tone(g_freecam ? 1150 : 600, 45);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), g_freecam ? "Freecam ON (Mouse+IJKL)" : "Freecam OFF");
        }
        if (keys.pressed(VK_F4)) {
            g_autopilot = !g_autopilot;
            if (g_autopilot) { g_fly = false; set_noclip(false); g_reqInitAuto = true; }
            play_tone(g_autopilot ? 1220 : 600, 45);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), g_autopilot ? "On-Rails Autopilot ON!" : "Autopilot OFF");
        }
        if (keys.pressed(VK_F8)) {
            g_speedBoost = !g_speedBoost;
            if (g_speedBoost) { g_fly = false; set_noclip(false); }
            play_tone(g_speedBoost ? 1350 : 600, 45);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), g_speedBoost ? "Speed Boost ON" : "Speed Boost OFF");
        }
        if (keys.pressed(VK_PRIOR)) {
            g_boostPower = clampf(g_boostPower + 0.10f, 1.00f, 2.50f);
            play_tone(1320, 30);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), "Power: x%.1f", g_boostPower);
        }
        if (keys.pressed(VK_NEXT)) {
            g_boostPower = clampf(g_boostPower - 0.10f, 1.00f, 2.50f);
            play_tone(760, 30);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), "Power: x%.1f", g_boostPower);
        }
        if (keys.pressed(VK_F5) && inRace) { g_reqTpSave = true; play_tone(950, 35, 1250, 35); }
        if (keys.pressed(VK_F6) && inRace && g_hasSavedTp) { g_reqTpLoad = true; play_tone(1250, 35, 950, 35); }
        if (keys.pressed(VK_F7) && inRace) { g_reqTpCamOrHop = true; play_tone(1100, 40, 1400, 40); }
        if (keys.pressed(VK_F10)) { g_unloading = true; break; }

        bool wantVis = g_menuOpen && !g_unloading;
        if (wantVis != wasVisible) {
            ShowWindow(g_overlayHwnd, wantVis ? SW_SHOWNOACTIVATE : SW_HIDE);
            wasVisible = wantVis;
        }

        DWORD now = GetTickCount();
        if (now - lastRepaint >= 50) {
            lastRepaint = now;
            if (!g_gameHwnd || !IsWindow(g_gameHwnd)) {
                g_gameHwnd = nullptr;
                EnumWindows(EnumGameWndProc, 0);
            } else if (g_dx7Patched) {
                RECT gr = {};
                if (GetWindowRect(g_gameHwnd, &gr) &&
                    (gr.left != 0 || gr.top != 0 || (gr.right - gr.left) != g_deskW || (gr.bottom - gr.top) != g_deskH)) {
                    enforce_borderless_window(g_gameHwnd);
                }
            }
            if (wantVis) {
                SetWindowPos(g_overlayHwnd, HWND_TOPMOST, 14, 14, W, H, SWP_NOACTIVATE | SWP_NOSIZE);
                InvalidateRect(g_overlayHwnd, nullptr, FALSE);
            }
        }
        Sleep(10);
    }

    DestroyWindow(g_overlayHwnd); g_overlayHwnd = nullptr;
    if (g_fontTitle) { DeleteObject(g_fontTitle); g_fontTitle = nullptr; }
    if (g_fontBody)  { DeleteObject(g_fontBody);  g_fontBody  = nullptr; }
    if (g_fontBold)  { DeleteObject(g_fontBold);  g_fontBold  = nullptr; }
    if (g_fontSmall) { DeleteObject(g_fontSmall); g_fontSmall = nullptr; }
    UnregisterClassA(wc.lpszClassName, g_hModule);

    play_tone(920, 55, 480, 85);
    g_autopilot = false; g_speedBoost = false; g_freecam = false; g_fly = false;
    set_noclip(false);
    restore_all_hooks();

    Sleep(160);
    if (g_trampoline) { VirtualFree(g_trampoline, 0, MEM_RELEASE); g_trampoline = nullptr; }
    FreeLibraryAndExitThread(g_hModule, 0);
    return 0;
}

// ---------------------------------------------------------------------------
// Synchronous per-frame hook on RenderEngine::SetCamera(View* view)
// ---------------------------------------------------------------------------
void __fastcall hkSetCamera(void* thisPtr, void* /*edx*/, uint8_t* view) {
    if (g_unloading || !view) {
        g_origSetCamera(thisPtr, view);
        return;
    }

    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    float dt = 0.016f;
    if (g_qpcLast.QuadPart != 0 && g_qpcFreq.QuadPart != 0) {
        dt = static_cast<float>(now.QuadPart - g_qpcLast.QuadPart) / static_cast<float>(g_qpcFreq.QuadPart);
        dt = clampf(dt, 0.001f, 0.05f);
    }
    g_qpcLast = now;

    uint8_t* car = get_player_car();
    bool inRace  = (car != nullptr);
    g_inRace     = inRace;

    if (g_wasInRace && !inRace) {
        g_autoSlice = -1;
        g_flyVel = { 0, 0, 0 };
        g_nitroHeld = false;
    }
    g_wasInRace = inRace;

    if (inRace) {
        if (g_reqTpSave) {
            g_reqTpSave = false;
            g_savedPos = *reinterpret_cast<Vec3*>(car + OFF_CAR_POS);
            g_savedMat = *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT);
            g_hasSavedTp = true;
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), "TP Saved!");
        }
        if (g_reqTpLoad && g_hasSavedTp) {
            g_reqTpLoad = false;
            *reinterpret_cast<Vec3*>(car + OFF_CAR_POS)      = g_savedPos;
            *reinterpret_cast<Vec3*>(car + OFF_CAR_PREV_POS) = g_savedPos;
            *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT)   = g_savedMat;
            *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL)      = { 0, 0, 0 };
            g_autoSlice = -1;
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), "Teleported!");
        }
        if (g_reqTpCamOrHop) {
            g_reqTpCamOrHop = false;
            Vec3 target = g_freecam ? g_camPos : *reinterpret_cast<Vec3*>(car + OFF_CAR_POS);
            if (!g_freecam) target.y += 15.0f;
            *reinterpret_cast<Vec3*>(car + OFF_CAR_POS)      = target;
            *reinterpret_cast<Vec3*>(car + OFF_CAR_PREV_POS) = target;
            *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL)      = { 0, 0, 0 };
            g_autoSlice = -1;
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), g_freecam ? "TP Car -> Cam!" : "Hopped +15m!");
        }

        Vec3 curVel = *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL);
        if (is_finite3(curVel)) g_hudKmh = len3(curVel) * 3.6f;

        if (g_fly || g_noclip) {
            Vec3 pos = *reinterpret_cast<Vec3*>(car + OFF_CAR_POS);
            Mat3 mat = *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT);
            if (g_reqInitFly) {
                g_reqInitFly = false;
                if (is_finite3(mat.f)) {
                    g_flyYaw   = std::atan2(mat.f.x, mat.f.z);
                    g_flyPitch = std::asin(clampf(mat.f.y, -1.0f, 1.0f));
                }
                g_flyVel = { 0, 0, 0 };
                g_cx = g_deskW / 2; g_cy = g_deskH / 2;
                if (!g_freecam) SetCursorPos(g_cx, g_cy);
            }
            if (!g_freecam && !is_down(VK_MENU)) {
                POINT pt;
                if (g_origGetCursorPos ? g_origGetCursorPos(&pt) : GetCursorPos(&pt)) {
                    int mdx = pt.x - g_cx, mdy = pt.y - g_cy;
                    if (mdx != 0 || mdy != 0) {
                        g_flyYaw   += static_cast<float>(mdx) * g_mouseSens;
                        g_flyPitch  = clampf(g_flyPitch - static_cast<float>(mdy) * g_mouseSens, -1.35f, 1.35f);
                        SetCursorPos(g_cx, g_cy);
                    }
                }
            }
            Mat3 flyMat = make_basis_yp(g_flyYaw, g_flyPitch);
            float maxSpd = is_down(VK_SHIFT) ? 130.0f : 48.0f;
            Vec3 wish = { 0, 0, 0 };
            if (is_down('W')) { wish.x += flyMat.f.x; wish.y += flyMat.f.y; wish.z += flyMat.f.z; }
            if (is_down('S')) { wish.x -= flyMat.f.x; wish.y -= flyMat.f.y; wish.z -= flyMat.f.z; }
            if (is_down('D')) { wish.x += flyMat.r.x; wish.y += flyMat.r.y; wish.z += flyMat.r.z; }
            if (is_down('A')) { wish.x -= flyMat.r.x; wish.y -= flyMat.r.y; wish.z -= flyMat.r.z; }
            if (is_down(VK_SPACE) || is_down('R')) wish.y += 1.0f;
            if (is_down(VK_CONTROL) || is_down('F')) wish.y -= 1.0f;
            float wlen = len3(wish);
            Vec3 targetVel = (wlen > 0.01f) ? Vec3{ (wish.x/wlen)*maxSpd, (wish.y/wlen)*maxSpd, (wish.z/wlen)*maxSpd } : Vec3{ 0, 0, 0 };
            g_flyVel = lerp3(g_flyVel, targetVel, clampf(dt * 9.0f, 0.0f, 1.0f));
            if (is_finite3(pos)) {
                pos.x += g_flyVel.x * dt; pos.y += g_flyVel.y * dt; pos.z += g_flyVel.z * dt;
                *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT)   = flyMat;
                *reinterpret_cast<Vec3*>(car + OFF_CAR_POS)      = pos;
                *reinterpret_cast<Vec3*>(car + OFF_CAR_PREV_POS) = pos;
                *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL)      = { 0, 0, 0 };
                g_hudKmh = len3(g_flyVel) * 3.6f;
            }
        } else if (g_autopilot) {
            g_nitroHeld = false;
            step_on_rails_autopilot(car, dt);
        } else {
            // Instant Nitro on [X] (does NOT conflict with NFS5's built-in 'V' camera key!)
            bool nitro = is_down('X');
            g_nitroHeld = nitro;
            if (nitro || g_speedBoost) {
                float pwr = nitro ? (g_boostPower * 1.35f) : g_boostPower;
                float cap = nitro ? (290.0f * g_boostPower) : (260.0f * g_boostPower);
                apply_manual_boost(car, dt, pwr, cap);
            }
        }
    }

    if (g_freecam) {
        if (g_reqInitCam) {
            g_reqInitCam = false;
            Vec3 p = *reinterpret_cast<Vec3*>(view + OFF_VIEW_CAM_POS);
            Mat3 m = *reinterpret_cast<Mat3*>(view + OFF_VIEW_CAM_MAT);
            if (is_finite3(p)) g_camPos = p;
            if (is_finite3(m.f)) {
                g_camYaw   = std::atan2(m.f.x, m.f.z);
                g_camPitch = std::asin(clampf(m.f.y, -1.0f, 1.0f));
            }
            g_cx = g_deskW / 2; g_cy = g_deskH / 2;
            SetCursorPos(g_cx, g_cy);
        }
        if (!is_down(VK_MENU)) {
            POINT pt;
            if (g_origGetCursorPos ? g_origGetCursorPos(&pt) : GetCursorPos(&pt)) {
                int mdx = pt.x - g_cx, mdy = pt.y - g_cy;
                if (mdx != 0 || mdy != 0) {
                    g_camYaw   += static_cast<float>(mdx) * g_mouseSens;
                    g_camPitch  = clampf(g_camPitch - static_cast<float>(mdy) * g_mouseSens, -1.48f, 1.48f);
                    SetCursorPos(g_cx, g_cy);
                }
            }
        }
        Mat3 m = make_basis_yp(g_camYaw, g_camPitch);
        float step = (is_down(VK_SHIFT) ? 130.0f : 42.0f) * dt;
        if (is_down('I')) { g_camPos.x += m.f.x*step; g_camPos.y += m.f.y*step; g_camPos.z += m.f.z*step; }
        if (is_down('K')) { g_camPos.x -= m.f.x*step; g_camPos.y -= m.f.y*step; g_camPos.z -= m.f.z*step; }
        if (is_down('L')) { g_camPos.x += m.r.x*step; g_camPos.y += m.r.y*step; g_camPos.z += m.r.z*step; }
        if (is_down('J')) { g_camPos.x -= m.r.x*step; g_camPos.y -= m.r.y*step; g_camPos.z -= m.r.z*step; }
        if (is_down('U')) g_camPos.y += step;
        if (is_down('O')) g_camPos.y -= step;
        *reinterpret_cast<Mat3*>(view + OFF_VIEW_CAM_MAT) = m;
        *reinterpret_cast<Vec3*>(view + OFF_VIEW_CAM_POS) = g_camPos;
    }

    g_origSetCamera(thisPtr, view);
}

static void enable_dpi_awareness() {
    HMODULE u32 = GetModuleHandleA("user32.dll");
    if (u32) {
        using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
        auto fn = reinterpret_cast<SetDpiCtxFn>(GetProcAddress(u32, "SetProcessDpiAwarenessContext"));
        if (fn && fn(reinterpret_cast<HANDLE>(-4))) return;
        using SetDpiAwareFn = BOOL(WINAPI*)();
        auto fn2 = reinterpret_cast<SetDpiAwareFn>(GetProcAddress(u32, "SetProcessDPIAware"));
        if (fn2) fn2();
    }
}

static bool install_hooks() {
    HMODULE exeMod = GetModuleHandleA(nullptr);

    hook_iat(exeMod, "KERNEL32.dll", "GlobalMemoryStatus", reinterpret_cast<void*>(&hkGlobalMemoryStatus), reinterpret_cast<void**>(&g_origGlobalMemStatus));
    hook_iat(exeMod, "KERNEL32.dll", "LoadLibraryA",       reinterpret_cast<void*>(&hkLoadLibraryA),       reinterpret_cast<void**>(&g_origLoadLibraryA));
    hook_iat(exeMod, "USER32.dll",   "CreateWindowExA",    reinterpret_cast<void*>(&hkCreateWindowExA),    reinterpret_cast<void**>(&g_origCreateWindowExA));
    hook_iat(exeMod, "USER32.dll",   "SetWindowPos",       reinterpret_cast<void*>(&hkSetWindowPos),       reinterpret_cast<void**>(&g_origSetWindowPos));
    hook_iat(exeMod, "USER32.dll",   "MoveWindow",         reinterpret_cast<void*>(&hkMoveWindow),         reinterpret_cast<void**>(&g_origMoveWindow));
    hook_iat(exeMod, "USER32.dll",   "SetWindowLongA",     reinterpret_cast<void*>(&hkSetWindowLongA),     reinterpret_cast<void**>(&g_origSetWindowLongA));
    hook_iat(exeMod, "USER32.dll",   "GetCursorPos",       reinterpret_cast<void*>(&hkGetCursorPos),       reinterpret_cast<void**>(&g_origGetCursorPos));

    if (HMODULE hDx7 = GetModuleHandleA("dx7z.dll")) patch_dx7z(hDx7);

    const uint8_t expected[HOOK_LEN] = { 0x56, 0x57, 0x8B, 0xF9, 0xE8, 0x17, 0x2F, 0xFE, 0xFF };
    if (std::memcmp(reinterpret_cast<void*>(ADDR_SET_CAMERA), expected, HOOK_LEN) != 0)
        return false;

    std::memcpy(g_origPrologue, expected, HOOK_LEN);
    g_trampoline = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!g_trampoline) return false;

    g_trampoline[0] = 0x56; g_trampoline[1] = 0x57; g_trampoline[2] = 0x8B; g_trampoline[3] = 0xF9; g_trampoline[4] = 0xE8;
    int32_t callRel = static_cast<int32_t>(ADDR_SET_CAMERA_CALL - (reinterpret_cast<uintptr_t>(g_trampoline) + 9));
    std::memcpy(g_trampoline + 5, &callRel, 4);
    g_trampoline[9] = 0xE9;
    int32_t jmpRel = static_cast<int32_t>((ADDR_SET_CAMERA + HOOK_LEN) - (reinterpret_cast<uintptr_t>(g_trampoline) + 14));
    std::memcpy(g_trampoline + 10, &jmpRel, 4);
    FlushInstructionCache(GetCurrentProcess(), g_trampoline, 16);

    g_origSetCamera = reinterpret_cast<SetCameraFn>(g_trampoline);

    uint8_t detour[HOOK_LEN] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90 };
    int32_t detourRel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hkSetCamera) - (ADDR_SET_CAMERA + 5));
    std::memcpy(detour + 1, &detourRel, 4);
    if (!write_mem(ADDR_SET_CAMERA, detour, HOOK_LEN, true)) return false;
    g_setCamHooked = true;

    if (*reinterpret_cast<uintptr_t*>(ADDR_AIHIGH_HUMAN_VT0) == ADDR_AIHIGH_HUMAN_EXEC) {
        uintptr_t hkAddr = reinterpret_cast<uintptr_t>(&hkAIHighHumanExecute);
        if (write_mem(ADDR_AIHIGH_HUMAN_VT0, &hkAddr, 4, false))
            g_aiHooked = true;
    }
    if (std::memcmp(reinterpret_cast<void*>(ADDR_COMBO_BASEINIT_CALL), ORIG_COMBO_CALL, 5) == 0) {
        uint8_t callPatch[5] = { 0xE8, 0, 0, 0, 0 };
        int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hkComboBoxBaseInit) - (ADDR_COMBO_BASEINIT_CALL + 5));
        std::memcpy(callPatch + 1, &rel, 4);
        if (write_mem(ADDR_COMBO_BASEINIT_CALL, callPatch, 5, true))
            g_comboHooked = true;
    }
    // Force .mad video playback to THRASH 3D quad mode (fixes Win11 black screen intro/era/chronicle videos!)
    if (std::memcmp(reinterpret_cast<void*>(ADDR_MOVIE_MODE_LOAD), ORIG_MOVIE_MODE, 4) == 0) {
        if (write_mem(ADDR_MOVIE_MODE_LOAD, PATCH_MOVIE_THRASH, 4, true))
            g_moviePatched = true;
    }
    return true;
}

static DWORD WINAPI InitThread(LPVOID) {
    if (g_hooksOk) {
        play_tone(880, 45, 1320, 65);
    } else {
        std::snprintf(g_lastMsg, sizeof(g_lastMsg), "Hook error!");
        play_tone(300, 180);
    }
    HANDLE h = CreateThread(nullptr, 0, OverlayThread, nullptr, 0, nullptr);
    if (h) CloseHandle(h);
    return 0;
}

} // namespace

BOOL WINAPI DllMain(HMODULE hMod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hModule = hMod;
        DisableThreadLibraryCalls(hMod);

        // Pin Porsche.exe to CPU Core 0 (eliminates Win11 multi-core crashes, sound glitches & LAN desyncs!)
        SetProcessAffinityMask(GetCurrentProcess(), 1);
        if (timeBeginPeriod(1) == TIMERR_NOERROR) g_timerActive = true;

        enable_dpi_awareness();
        g_deskW = GetSystemMetrics(SM_CXSCREEN);
        g_deskH = GetSystemMetrics(SM_CYSCREEN);
        if (g_deskW < 640 || g_deskH < 480) { g_deskW = 1920; g_deskH = 1080; }
        g_cx = g_deskW / 2;
        g_cy = g_deskH / 2;
        QueryPerformanceFrequency(&g_qpcFreq);

        g_hooksOk = install_hooks();

        HANDLE h = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    }
    return TRUE;
}
