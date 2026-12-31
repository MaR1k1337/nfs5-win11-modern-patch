// src/nfs5_internal.cpp
// x86 (32-bit) Internal DLL v1.0.8 (Windows 11 Ultimate Edition) for Need for Speed: Porsche Unleashed
//
// Complete Windows 11 Engine Fixes (active from frame 0 via nfs5_loader.exe):
//  1. Single-Core CPU Affinity (eliminates multi-core Win11 crashes, audio glitches & LAN desyncs!)
//  2. High-Resolution 1ms Timer (timeBeginPeriod(1) for silky-smooth frame pacing)
//  3. High-Refresh FPS Unlocker & Hybrid QPC Frame Pacer (removes dx7z.dll 60Hz WaitForVerticalBlank
//     & GetFlipStatus spin-wait; auto-matches monitor refresh rate e.g. 165Hz/144Hz/240Hz or MAX!)
//  4. True Requested Backbuffer Sizing in dx7z.dll (0x33AB/0x33AF NOPed -> 640x480 backbuffer for
//     Intro Movies, Loading Screen Animation & Menu, native resolution for Race, hardware-stretched
//     to full 1920x1080 borderless window by _THRASH_pageflip!)
//  5. Intro / Era / Chronicle .mad Video Playback Fix (forces THRASH 3D quad renderer at 0x004DC1CC
//     instead of broken Win11 DirectDraw YUV Overlay -> ALL 12 .mad movies + loading animation visible!)
//  6. High-DPI Awareness (fixes 125%/150% laptop scaling cropping 1920x1080)
//  7. GlobalMemoryStatus 512MB cap (fixes >2GB RAM blurry textures / crashes)
//  8. gimme.dll crash blocker (fixes classic Win10/11 crash at gimme.dll+0x1055E0 on Menu Continue!)
//  9. FEComboBox NULL-accessor crash guard (fixes 0x004C50DA crash in FE menus!)
// 10. dx7z.dll _THRASH_readrect/_THRASH_writerect bounds guard (fixes 0x600150DD sun lens flare crash!)
// 11. DirectInput HID DeviceInfo Cache (fixes severe Win11 Options-menu mouse freeze caused by
//     Porsche.exe calling IDirectInputDevice::GetDeviceInfo every frame -> HID.DLL re-enumerating all HIDs!)
// 12. Point-to-Point End-of-Track Infinite Loop Fix (fixes original Porsche.exe 100% CPU hang at
//     0x0040F666..0x0040F691 when a car resets past the last slice of non-looping tracks e.g. Cote d'Azur!)
// 13. Smart Universal LAN IP Selection (hooks WSOCK32!gethostbyname ord 52 so LAN/P2P always picks
//     real Wired Ethernet / Wi-Fi / Mobile Hotspot IP instead of VirtualBox 192.168.56.1, VMware, WSL, or VPN!)
// 14. Eliminates black letterbox bars (WIDESCREEN=0) + zero-alloc cached GDI HUD overlay
//
// Mod Features (Ctrl+F1..F10 avoids all built-in NFS5 F1..F12 & +/- hotkeys!):
//  - Ctrl+F1: Mouse-Steered Smooth Car Flight | Ctrl+F2: GPU Mode (dGPU/iGPU/Auto for DX11 dgVoodoo2, restart)
//  - Ctrl+F3: 360 Mouse Freecam | Ctrl+F4: Active Road-Graph Autopilot (Track::AdvanceSlice + PgUp/PgDn or Ctrl+ +/-)
//  - X (hold) / Ctrl+F8 (toggle): Smooth Grip-Stabilized Nitro / Speed Boost (zero spinout, auto-throttles in turns)
//  - Ctrl+F9: FPS Mode (Monitor Hz / MAX Uncapped / 60 FPS) | Ctrl+F5/F6/F7: Teleport | INSERT: HUD | Ctrl+F10: Unload

#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <mmsystem.h>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Live-verified static addresses & offsets (Porsche.exe PowerUpdate v3.5+)
// ---------------------------------------------------------------------------
constexpr uintptr_t ADDR_LOCAL_CAR_IDX       = 0x0065741C;
constexpr uintptr_t ADDR_TRACK_REVERSED      = 0x00657430;
constexpr uintptr_t ADDR_CARS_TOTAL_NUM      = 0x005E8B58;
constexpr uintptr_t ADDR_CARS_LIST           = 0x005E8B34;
constexpr uintptr_t ADDR_TRACK_SLICE_PTR     = 0x00628BC0;
constexpr uintptr_t ADDR_TRACK_ADVANCE_SLICE = 0x004817D0;
constexpr uintptr_t ADDR_SCREEN_WIDTH        = 0x00619784;
constexpr uintptr_t ADDR_SCREEN_HEIGHT       = 0x00619788;
constexpr uintptr_t ADDR_OPT_WIDTH           = 0x00657A48;
constexpr uintptr_t ADDR_OPT_HEIGHT          = 0x00657A4C;
constexpr uintptr_t ADDR_OPT_DEPTH           = 0x00657A50;
constexpr uintptr_t ADDR_OPT_WIDESCREEN      = 0x00657D5C;

constexpr uintptr_t ADDR_AIHIGH_HUMAN_VT0    = 0x005B2544;
constexpr uintptr_t ADDR_AIHIGH_HUMAN_EXEC   = 0x00405690;

// Car_tObj live-verified offsets
constexpr uintptr_t OFF_CAR_SLICE            = 0x008;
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

// Hook target: FillDIDeviceInfo (0x0056FDB0) called every frame in Options menus!
// On Windows 11, IDirectInputDeviceA::GetDeviceInfo triggers HID.DLL to open/query every HID device
// synchronously (100-400ms per frame -> frozen mouse in Options!). Caching by pDev eliminates the freeze!
constexpr uintptr_t ADDR_DI_FILL_INFO        = 0x0056FDB0;
constexpr uintptr_t ADDR_DI_CALLS[3]         = { 0x00532EE4, 0x00537596, 0x0055FF3F };
constexpr uint8_t   ORIG_DI_CALLS[3][5]      = {
    { 0xE8, 0xC7, 0xCE, 0x03, 0x00 },
    { 0xE8, 0x15, 0x88, 0x03, 0x00 },
    { 0xE8, 0x6C, 0xFE, 0x00, 0x00 },
};

// Hook target: Car Reset-to-Track loop (0x0040F65A..0x0040F68E)
// On point-to-point tracks (e.g. Cote d'Azur last slice 1399), Track::AdvanceSlice(last, +1, -1)
// clamps at 'last', causing an original Porsche.exe 100% CPU infinite loop on both PCs in LAN!
constexpr uintptr_t ADDR_RESET_CHECK_SLICE     = 0x0040F480;
constexpr uintptr_t ADDR_RESET_INIT_CHECK_CALL = 0x0040F65A;
constexpr uintptr_t ADDR_RESET_ADVANCE_CALL    = 0x0040F67E;
constexpr uintptr_t ADDR_RESET_LOOP_CHECK_CALL = 0x0040F687;
constexpr uint8_t   ORIG_RESET_INIT_CALL[5]    = { 0xE8, 0x21, 0xFE, 0xFF, 0xFF };
constexpr uint8_t   ORIG_RESET_ADV_CALL[5]     = { 0xE8, 0x4D, 0x21, 0x07, 0x00 };
constexpr uint8_t   ORIG_RESET_LOOP_CALL[5]    = { 0xE8, 0xF4, 0xFD, 0xFF, 0xFF };

// Patch target: initrender (0x004DC180) movie render mode load at 0x004DC1CC
// Original: 8B 4C 24 34 (mov ecx, [esp+34h]) -> 0 = broken Win11 DirectDraw YUV Overlay (black screen!)
// Patched:  31 C9 41 90 (xor ecx, ecx; inc ecx; nop) -> 1 = THRASH 3D quad renderer (full 1080p video!)
constexpr uintptr_t ADDR_MOVIE_MODE_LOAD     = 0x004DC1CC;
constexpr uint8_t   ORIG_MOVIE_MODE[4]       = { 0x8B, 0x4C, 0x24, 0x34 };
constexpr uint8_t   PATCH_MOVIE_THRASH[4]    = { 0x31, 0xC9, 0x41, 0x90 };

// dx7z.dll relative offsets (verified byte-for-byte from Drivers\dx7z.dll)
constexpr uintptr_t DX7_OFF_IS_WINDOWED      = 0x18728;
constexpr uintptr_t DX7_OFF_SET_WIN_MOV      = 0x5998;  // 8B 9C 24 7C 01 00 00 -> mov ebx, 1; nop; nop
constexpr uintptr_t DX7_OFF_BACKBUF_JNE1     = 0x33AB;  // 75 26 -> 90 90 (use requested [esi] width/height!)
constexpr uintptr_t DX7_OFF_BACKBUF_JNE2     = 0x33AF;  // 75 22 -> 90 90 (fixes off-screen movies & loading!)
constexpr uintptr_t DX7_OFF_BLT_BRANCH       = 0x9B36;  // 75 57 -> 90 90 (always stretch-blit to GetClientRect!)
constexpr uintptr_t DX7_OFF_SYNC_VBLANK      = 0x13AB;  // A1 20 8E 05 60 -> 33 C0 C2 04 00 (skip 60Hz Win11 WaitForVerticalBlank!)
constexpr uintptr_t DX7_OFF_PAGEFLIP_JMP     = 0x136D;  // E9 8E 86 00 00 -> hook _THRASH_pageflip tail jmp to +0x9A00!
constexpr uintptr_t DX7_OFF_PAGEFLIP_INNER   = 0x9A00;
constexpr uintptr_t DX7_OFF_SKIP_FLIPSTAT    = 0x9A1D;  // 0F 85 D3 00 00 00 -> 0F 85 07 01 00 00 (skip GetFlipStatus 1M spin loop!)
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

static bool hook_iat_ordinal(HMODULE mod, const char* dllName, uint16_t ordinal, void* newFn, void** outOrig) {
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
            if (!IMAGE_SNAP_BY_ORDINAL(origThunk->u1.Ordinal)) continue;
            if (IMAGE_ORDINAL(origThunk->u1.Ordinal) == ordinal) {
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
bool     g_diCallHooked[3] = { false, false, false };
bool     g_resetLoopHooked = false;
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

using FillDIDeviceInfoFn = int(__cdecl*)(void* pDev, void* outBuf);
static FillDIDeviceInfoFn g_origFillDIDeviceInfo = reinterpret_cast<FillDIDeviceInfoFn>(ADDR_DI_FILL_INFO);

struct DIDevCacheEntry {
    void*   pDev;
    int     ret;
    bool    valid;
    uint8_t data[0x21C];
};
static DIDevCacheEntry g_diCache[8] = {};
static int g_diCacheNext = 0;

int __cdecl hkFillDIDeviceInfo(void* pDev, void* outBuf) {
    if (g_unloading || !pDev || !outBuf) {
        return g_origFillDIDeviceInfo(pDev, outBuf);
    }
    for (int i = 0; i < 8; ++i) {
        if (g_diCache[i].valid && g_diCache[i].pDev == pDev) {
            std::memcpy(outBuf, g_diCache[i].data, 0x21C);
            return g_diCache[i].ret;
        }
    }
    int ret = g_origFillDIDeviceInfo(pDev, outBuf);
    int slot = g_diCacheNext & 7;
    ++g_diCacheNext;
    g_diCache[slot].pDev  = pDev;
    g_diCache[slot].ret   = ret;
    g_diCache[slot].valid = true;
    std::memcpy(g_diCache[slot].data, outBuf, 0x21C);
    return ret;
}

// ---------------------------------------------------------------------------
// Fix #12: Point-to-Point End-of-Track Infinite Loop Guard (0x0040F65A..0x0040F68E)
// ---------------------------------------------------------------------------
using ResetCheckSliceFn   = int(__cdecl*)(void* car, int slice);
using ResetAdvanceSliceFn = int(__thiscall*)(void* trackThis, int curSlice, int delta, int hint);
static ResetCheckSliceFn   g_origResetCheckSlice   = reinterpret_cast<ResetCheckSliceFn>(ADDR_RESET_CHECK_SLICE);
static ResetAdvanceSliceFn g_origResetAdvanceSlice = reinterpret_cast<ResetAdvanceSliceFn>(ADDR_TRACK_ADVANCE_SLICE);

static int  g_resetLoopSteps    = 0;
static bool g_resetLoopReversed = false;
static bool g_resetLoopForceOk  = false;

int __cdecl hkResetCheckInit(void* car, int slice) {
    g_resetLoopSteps    = 0;
    g_resetLoopReversed = false;
    g_resetLoopForceOk  = false;
    return g_origResetCheckSlice(car, slice);
}

int __fastcall hkResetAdvanceSlice(void* trackThis, void* /*edx*/, int curSlice, int delta, int hint) {
    if (g_unloading || !trackThis) {
        return g_origResetAdvanceSlice(trackThis, curSlice, delta, hint);
    }
    ++g_resetLoopSteps;
    if (g_resetLoopSteps > 64) {
        g_resetLoopForceOk = true;
        return curSlice;
    }
    int stepDir = g_resetLoopReversed ? -delta : delta;
    int next = g_origResetAdvanceSlice(trackThis, curSlice, stepDir, hint);
    if (next == curSlice) {
        // Reached dead-end of a point-to-point track (e.g. Cote d'Azur slice 1399) -> search backward onto road!
        if (!g_resetLoopReversed) {
            g_resetLoopReversed = true;
            next = g_origResetAdvanceSlice(trackThis, curSlice, -delta, hint);
        }
        if (next == curSlice) {
            g_resetLoopForceOk = true;
        }
    }
    return next;
}

int __cdecl hkResetCheckLoop(void* car, int slice) {
    if (g_unloading) return g_origResetCheckSlice(car, slice);
    if (g_resetLoopForceOk || g_resetLoopSteps >= 64) {
        g_resetLoopSteps    = 0;
        g_resetLoopReversed = false;
        g_resetLoopForceOk  = false;
        return 1; // Guarantee clean exit from loop
    }
    int ok = g_origResetCheckSlice(car, slice);
    if (ok) {
        g_resetLoopSteps    = 0;
        g_resetLoopReversed = false;
        g_resetLoopForceOk  = false;
    }
    return ok;
}

// ---------------------------------------------------------------------------
// Fix #13: Smart Universal LAN IP Selection (WSOCK32!gethostbyname ord 52)
// Supports Wired Ethernet, Wi-Fi, Phone Hotspot, Windows Mobile Hotspot (192.168.137.1),
// Direct PC-to-PC Ethernet cable, and Gaming VLANs (Radmin/ZeroTier/Hamachi),
// while deprioritizing VirtualBox (192.168.56.x), VMware, Hyper-V/WSL/Docker, and Proxy VPNs!
// ---------------------------------------------------------------------------
using GetHostByNameFn = struct hostent*(PASCAL*)(const char* name);
static GetHostByNameFn g_origGetHostByName = nullptr;

static bool wcs_contains_ci(const wchar_t* hay, const wchar_t* needle) {
    if (!hay || !needle || !needle[0]) return false;
    size_t nlen = std::wcslen(needle);
    for (const wchar_t* p = hay; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] && std::towlower(p[i]) == std::towlower(needle[i])) ++i;
        if (i == nlen) return true;
    }
    return false;
}

static bool has_hotspot_arp_client() {
    ULONG sz = 0;
    if (GetIpNetTable(nullptr, &sz, FALSE) != ERROR_INSUFFICIENT_BUFFER || sz == 0 || sz > 262144)
        return false;
    std::vector<uint8_t> buf(sz);
    auto* tbl = reinterpret_cast<MIB_IPNETTABLE*>(buf.data());
    if (GetIpNetTable(tbl, &sz, FALSE) != NO_ERROR) return false;
    for (DWORD i = 0; i < tbl->dwNumEntries; ++i) {
        const auto& row = tbl->table[i];
        if (row.dwType != MIB_IPNET_TYPE_DYNAMIC && row.dwType != MIB_IPNET_TYPE_STATIC) continue;
        uint32_t ip = ntohl(row.dwAddr);
        // Active peer on Windows Mobile Hotspot subnet 192.168.137.2 .. 192.168.137.254
        if ((ip & 0xFFFFFF00u) == 0xC0A88900u) {
            uint32_t host = ip & 0xFFu;
            if (host >= 2 && host <= 254) return true;
        }
    }
    return false;
}

static int score_adapter_ipv4(const IP_ADAPTER_ADDRESSES* aa, uint32_t ipHostOrder, bool hotspotHasPeer) {
    if (!aa) return -1000;
    const wchar_t* desc  = aa->Description  ? aa->Description  : L"";
    const wchar_t* fname = aa->FriendlyName ? aa->FriendlyName : L"";

    auto has_kw = [&](const wchar_t* kw) {
        return wcs_contains_ci(desc, kw) || wcs_contains_ci(fname, kw);
    };

    bool isApipa   = ((ipHostOrder & 0xFFFF0000u) == 0xA9FE0000u); // 169.254.x.x
    bool isVboxIp  = ((ipHostOrder & 0xFFFFFF00u) == 0xC0A83800u); // 192.168.56.x
    bool isHotspot = ((ipHostOrder & 0xFFFFFF00u) == 0xC0A88900u) || has_kw(L"wi-fi direct virtual");
    bool isRfc1918 = ((ipHostOrder & 0xFF000000u) == 0x0A000000u) || // 10.0.0.0/8
                     ((ipHostOrder & 0xFFF00000u) == 0xAC100000u) || // 172.16.0.0/12
                     ((ipHostOrder & 0xFFFF0000u) == 0xC0A80000u);   // 192.168.0.0/16

    bool hasGw = false;
    for (auto* gw = aa->FirstGatewayAddress; gw; gw = gw->Next) {
        if (gw->Address.lpSockaddr && gw->Address.lpSockaddr->sa_family == AF_INET) {
            auto* sin = reinterpret_cast<const sockaddr_in*>(gw->Address.lpSockaddr);
            if (sin->sin_addr.s_addr != 0) { hasGw = true; break; }
        }
    }

    // Tier 4: Hypervisors, containers, Bluetooth, and proxy/tunnel VPNs -> always bottom
    if (isVboxIp ||
        has_kw(L"virtualbox") || has_kw(L"vmware") || has_kw(L"vmnet") ||
        has_kw(L"hyper-v") || has_kw(L"vethernet") || has_kw(L"wsl") || has_kw(L"docker") ||
        has_kw(L"bluetooth") || has_kw(L"npcap") || has_kw(L"loopback") || has_kw(L"pdanet") ||
        has_kw(L"wintun") || has_kw(L"sockstunnel") || has_kw(L"happ") || has_kw(L"wireguard") ||
        has_kw(L"openvpn") || has_kw(L"tap-windows") || has_kw(L"nordlynx") || has_kw(L"proton") ||
        has_kw(L"cloudflare") || has_kw(L"warp") || has_kw(L"amnezia") || has_kw(L"sing-box") ||
        has_kw(L"clash") || has_kw(L"v2ray") || has_kw(L"xray") || has_kw(L"outline") ||
        aa->IfType == IF_TYPE_TUNNEL || aa->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
        return -500;
    }

    // Tier 2 / Active Hotspot: Windows Mobile Hotspot (192.168.137.1)
    if (isHotspot) {
        return hotspotHasPeer ? 1450 : 900;
    }

    // Tier 3: Gaming Virtual LANs (Radmin VPN, ZeroTier, Hamachi, Tailscale)
    if (has_kw(L"radmin") || has_kw(L"zerotier") || has_kw(L"hamachi") || has_kw(L"tailscale")) {
        return 300;
    }

    // Tier 1: Real Physical Wired Ethernet or Wi-Fi (router, phone hotspot, or direct cable!)
    int score = 0;
    if (aa->IfType == IF_TYPE_ETHERNET_CSMACD || aa->IfType == IF_TYPE_IEEE80211) {
        score = 1000;
        if (hasGw)     score += 200; // Connected to router / phone hotspot
        if (isRfc1918) score += 100; // Private LAN subnet
        if (aa->IfType == IF_TYPE_ETHERNET_CSMACD && hasGw) score += 50; // Prefer wired LAN when both up
        if (isApipa)   score -= 350; // Direct cable without static IP still beats VirtualBox/VPN!
    } else {
        score = isRfc1918 ? 400 : 100;
    }

    // Gentle tie-breaker by Windows interface metric
    int metricBonus = (aa->Ipv4Metric < 100) ? static_cast<int>(100 - aa->Ipv4Metric) : 0;
    return score + metricBonus / 4;
}

struct hostent* PASCAL hkGetHostByName(const char* name) {
    if (!g_origGetHostByName) return nullptr;
    if (g_unloading) return g_origGetHostByName(name);

    // Only intercept local hostname resolution; pass remote IPs/hostnames straight through!
    char localName[256] = {};
    bool isLocalQuery = (!name || name[0] == '\0');
    if (!isLocalQuery && gethostname(localName, sizeof(localName)) == 0) {
        isLocalQuery = (_stricmp(name, localName) == 0);
    }
    if (!isLocalQuery) {
        return g_origGetHostByName(name);
    }

    struct hostent* orig = g_origGetHostByName(name);
    if (!orig || orig->h_addrtype != AF_INET || orig->h_length != 4 || !orig->h_addr_list) {
        return orig;
    }

    ULONG bufLen = 16384;
    std::vector<uint8_t> buf(bufLen);
    ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG rc = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &bufLen);
    if (rc == ERROR_BUFFER_OVERFLOW && bufLen <= 524288) {
        buf.resize(bufLen);
        rc = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &bufLen);
    }
    if (rc != ERROR_SUCCESS) return orig;

    bool hotspotPeer = has_hotspot_arp_client();

    struct Cand { uint32_t netIp; int score; };
    std::vector<Cand> cands;
    for (auto* aa = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); aa; aa = aa->Next) {
        if (aa->OperStatus != IfOperStatusUp) continue;
        for (auto* ua = aa->FirstUnicastAddress; ua; ua = ua->Next) {
            if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET) continue;
            auto* sin = reinterpret_cast<const sockaddr_in*>(ua->Address.lpSockaddr);
            uint32_t netIp = sin->sin_addr.s_addr;
            uint32_t hostIp = ntohl(netIp);
            if (netIp == 0 || (hostIp >> 24) == 127) continue;

            int sc = score_adapter_ipv4(aa, hostIp, hotspotPeer);
            bool dup = false;
            for (auto& c : cands) {
                if (c.netIp == netIp) {
                    if (sc > c.score) c.score = sc;
                    dup = true;
                    break;
                }
            }
            if (!dup) cands.push_back({ netIp, sc });
        }
    }
    if (cands.empty()) return orig;

    // Sort descending by priority score (simple insertion sort, typically 2-6 adapters)
    for (size_t i = 1; i < cands.size(); ++i) {
        Cand key = cands[i];
        size_t j = i;
        while (j > 0 && cands[j - 1].score < key.score) {
            cands[j] = cands[j - 1];
            --j;
        }
        cands[j] = key;
    }

    // Build Winsock-compatible static hostent returning best LAN/Wi-Fi/Hotspot IP at h_addr_list[0]
    static struct hostent s_he = {};
    static char   s_hostName[256] = {};
    static char*  s_aliases[1] = { nullptr };
    static uint32_t s_addrs[16] = {};
    static char*  s_addrPtrs[17] = {};

    const char* srcName = orig->h_name ? orig->h_name : localName;
    std::snprintf(s_hostName, sizeof(s_hostName), "%s", srcName);

    size_t count = cands.size() < 16 ? cands.size() : 16;
    for (size_t i = 0; i < count; ++i) {
        s_addrs[i]    = cands[i].netIp;
        s_addrPtrs[i] = reinterpret_cast<char*>(&s_addrs[i]);
    }
    s_addrPtrs[count] = nullptr;

    s_he.h_name      = s_hostName;
    s_he.h_aliases   = s_aliases;
    s_he.h_addrtype  = AF_INET;
    s_he.h_length    = 4;
    s_he.h_addr_list = s_addrPtrs;
    return &s_he;
}

// Live Blt source dimensions & FPS unlocker / pacer state
int  g_deskW = 1920, g_deskH = 1080;
int  g_refreshHz = 60;
volatile int  g_fpsMode = 0; // 0 = Auto Monitor Hz (e.g. 165Hz), 1 = Uncapped (MAX), 2 = 60 FPS
volatile int  g_liveFps = 0;
volatile int  g_gpuPref = 0; // 0 = Auto (Windows), 1 = iGPU (Eco / Battery), 2 = dGPU (High Perf)
bool g_dx7BackbufPatched  = false;
bool g_dx7ReadRectHooked  = false;
bool g_dx7WriteRectHooked = false;
bool g_dx7VblankPatched   = false;
bool g_dx7FlipStatPatched = false;
bool g_dx7PageFlipHooked  = false;

using ThrashPageFlipFn = int(__stdcall*)();
ThrashPageFlipFn g_origThrashPageFlipInner = nullptr;
LARGE_INTEGER g_qpcFreq      = {};
LARGE_INTEGER g_qpcLast      = {};
LARGE_INTEGER g_pfNextTarget = {};
LARGE_INTEGER g_pfFpsStart   = {};
int           g_pfFrameCount = 0;

int __stdcall hkThrashPageFlip() {
    static bool s_mainPinned = false;
    if (!s_mainPinned) {
        // Pin ONLY the main game thread to Core 0 (preserves NFS5 single-core stability & RDTSC
        // without choking NVIDIA/Intel GPU driver worker threads or DirectSound on Core 0!)
        SetThreadAffinityMask(GetCurrentThread(), 1);
        s_mainPinned = true;
    }

    int ret = g_origThrashPageFlipInner ? g_origThrashPageFlipInner() : 1;
    if (g_unloading) return ret;

    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (g_qpcFreq.QuadPart > 0) {
        // Measure live FPS every ~500ms
        ++g_pfFrameCount;
        if (g_pfFpsStart.QuadPart == 0) {
            g_pfFpsStart = now;
        } else {
            LONGLONG elapsed = now.QuadPart - g_pfFpsStart.QuadPart;
            if (elapsed >= g_qpcFreq.QuadPart / 2) {
                g_liveFps = static_cast<int>((static_cast<double>(g_pfFrameCount) * static_cast<double>(g_qpcFreq.QuadPart)) / static_cast<double>(elapsed) + 0.5);
                g_pfFrameCount = 0;
                g_pfFpsStart = now;
            }
        }

        // Hybrid Sleep + QPC spin frame pacer (auto-matched to monitor refresh rate e.g. 165Hz)
        int targetHz = (g_fpsMode == 0) ? g_refreshHz : ((g_fpsMode == 2) ? 60 : 0);
        if (targetHz > 0) {
            LONGLONG frameTicks = g_qpcFreq.QuadPart / targetHz;
            if (g_pfNextTarget.QuadPart == 0 || now.QuadPart >= g_pfNextTarget.QuadPart) {
                // Already at or past target deadline: never wait, reset next deadline cleanly from now
                g_pfNextTarget.QuadPart = now.QuadPart + frameTicks;
            } else {
                LONGLONG remain = g_pfNextTarget.QuadPart - now.QuadPart;
                LONGLONG twoMs  = (g_qpcFreq.QuadPart * 2) / 1000;
                while (remain > twoMs) {
                    Sleep(1);
                    QueryPerformanceCounter(&now);
                    remain = g_pfNextTarget.QuadPart - now.QuadPart;
                }
                while (now.QuadPart < g_pfNextTarget.QuadPart) {
                    YieldProcessor();
                    QueryPerformanceCounter(&now);
                }
                g_pfNextTarget.QuadPart += frameTicks;
            }
        } else {
            g_pfNextTarget.QuadPart = 0;
        }
    }
    return ret;
}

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
volatile bool  g_freecam     = false;
volatile bool  g_autopilot   = false;
volatile bool  g_speedBoost  = false;
volatile bool  g_nitroHeld   = false;
volatile float g_boostPower  = 1.00f;

volatile bool  g_reqInitFly    = false;
volatile bool  g_reqInitCam    = false;
volatile bool  g_reqInitAuto   = false;
volatile bool  g_reqTpSave     = false;
volatile bool  g_reqTpLoad     = false;
volatile bool  g_reqTpCamOrHop = false;

volatile bool  g_inRace      = false;
volatile float g_hudKmh      = 0.0f;
volatile bool  g_hasSavedTp  = false;
volatile uint32_t g_msgGen   = 1;
char g_lastMsg[72] = "Win11 HD + 165Hz Ready!";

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
Vec3  g_prevCarFwd = { 0, 0, 1 };
bool  g_hasPrevFwd = false;

HFONT   g_fontTitle = nullptr, g_fontBody = nullptr, g_fontBold = nullptr, g_fontSmall = nullptr;
HDC     g_hudMemDC  = nullptr;
HBITMAP g_hudMemBmp = nullptr;
HGDIOBJ g_hudOldBmp = nullptr;
HBRUSH  g_brBg = nullptr, g_brAccent = nullptr, g_brSep = nullptr;
HPEN    g_penBorder = nullptr;

static int read_gpu_pref() {
    wchar_t exePath[MAX_PATH] = {};
    if (!GetModuleFileNameW(nullptr, exePath, MAX_PATH)) return 0;
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\DirectX\\UserGpuPreferences",
                      0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) return 0;
    wchar_t buf[128] = {};
    DWORD sz = sizeof(buf), type = 0;
    int pref = 0;
    if (RegQueryValueExW(hKey, exePath, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS && type == REG_SZ) {
        if (wcsstr(buf, L"GpuPreference=2"))      pref = 2;
        else if (wcsstr(buf, L"GpuPreference=1")) pref = 1;
    }
    RegCloseKey(hKey);
    return pref;
}

static bool write_gpu_pref(int pref) {
    wchar_t exePath[MAX_PATH] = {};
    if (!GetModuleFileNameW(nullptr, exePath, MAX_PATH)) return false;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\DirectX\\UserGpuPreferences",
                        0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) return false;
    LONG res = ERROR_SUCCESS;
    if (pref == 1 || pref == 2) {
        const wchar_t* val = (pref == 2) ? L"GpuPreference=2;" : L"GpuPreference=1;";
        res = RegSetValueExW(hKey, exePath, 0, REG_SZ,
                             reinterpret_cast<const BYTE*>(val),
                             static_cast<DWORD>((wcslen(val) + 1) * sizeof(wchar_t)));
    } else {
        res = RegDeleteValueW(hKey, exePath);
        if (res == ERROR_FILE_NOT_FOUND) res = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return res == ERROR_SUCCESS;
}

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
    if (!g_dx7Patched || !g_hDx7 || g_inRace || g_freecam || g_fly) return;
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
    if (ok && lpPoint && !g_unloading && g_dx7Patched && !g_inRace && !g_freecam && !g_fly) {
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

    // 5. High-Refresh FPS Unlock: disable legacy 60Hz Win11 DirectDraw WaitForVerticalBlank (_THRASH_sync(2))
    //    and skip the pointless 1M-iteration windowed GetFlipStatus spin-wait in _THRASH_pageflip!
    const uint8_t expVblank[5] = { 0xA1, 0x20, 0x8E, 0x05, 0x60 };
    if (std::memcmp(reinterpret_cast<void*>(base + DX7_OFF_SYNC_VBLANK), expVblank, 5) == 0) {
        const uint8_t ret0[5] = { 0x33, 0xC0, 0xC2, 0x04, 0x00 }; // xor eax, eax; ret 4
        if (write_mem(base + DX7_OFF_SYNC_VBLANK, ret0, 5, true))
            g_dx7VblankPatched = true;
    }
    const uint8_t expFlipStat[6] = { 0x0F, 0x85, 0xD3, 0x00, 0x00, 0x00 };
    if (std::memcmp(reinterpret_cast<void*>(base + DX7_OFF_SKIP_FLIPSTAT), expFlipStat, 6) == 0) {
        const uint8_t skipSpin[6] = { 0x0F, 0x85, 0x07, 0x01, 0x00, 0x00 }; // jne +0x9B2A (straight to Blt!)
        if (write_mem(base + DX7_OFF_SKIP_FLIPSTAT, skipSpin, 6, true))
            g_dx7FlipStatPatched = true;
    }
    const uint8_t expPfJmp[5] = { 0xE9, 0x8E, 0x86, 0x00, 0x00 };
    if (std::memcmp(reinterpret_cast<void*>(base + DX7_OFF_PAGEFLIP_JMP), expPfJmp, 5) == 0) {
        g_origThrashPageFlipInner = reinterpret_cast<ThrashPageFlipFn>(base + DX7_OFF_PAGEFLIP_INNER);
        uint8_t patch[5] = { 0xE9, 0, 0, 0, 0 };
        int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hkThrashPageFlip) - (base + DX7_OFF_PAGEFLIP_JMP + 5));
        std::memcpy(patch + 1, &rel, 4);
        if (write_mem(base + DX7_OFF_PAGEFLIP_JMP, patch, 5, true))
            g_dx7PageFlipHooked = true;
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

static bool get_track_slices(uintptr_t& outTrkAddr, const TrackSlice*& outSlices, int& outCount) {
    outTrkAddr = 0; outSlices = nullptr; outCount = 0;
    uint32_t trkAddr = *reinterpret_cast<volatile uint32_t*>(ADDR_TRACK_SLICE_PTR);
    if (trkAddr < 0x10000) return false;
    int cnt = *reinterpret_cast<int*>(trkAddr);
    uint32_t arrAddr = *reinterpret_cast<uint32_t*>(trkAddr + 0x0C);
    if (cnt < 10 || cnt > 20000 || arrAddr < 0x10000) return false;
    outTrkAddr = trkAddr;
    outSlices = reinterpret_cast<const TrackSlice*>(arrAddr);
    outCount = cnt;
    return true;
}

using TrackAdvanceSliceFn = int(__thiscall*)(void* trackThis, int curSlice, int delta, int branchOverride);

static bool has_active_track() {
    uintptr_t t = 0;
    const TrackSlice* s = nullptr;
    int cnt = 0;
    return get_track_slices(t, s, cnt);
}
static bool get_slice_segment(uintptr_t trkAddr, int slice, int& outStart, int& outEnd) {
    if (trkAddr < 0x10000 || slice < 0) return false;
    uintptr_t segVecPtr = *reinterpret_cast<uintptr_t*>(trkAddr + 0x18);
    if (segVecPtr < 0x10000) return false;
    uintptr_t begin = *reinterpret_cast<uintptr_t*>(segVecPtr);
    uintptr_t end   = *reinterpret_cast<uintptr_t*>(segVecPtr + 4);
    if (begin < 0x10000 || end <= begin || ((end - begin) % 0x28) != 0) return false;
    size_t nSeg = (end - begin) / 0x28;
    if (nSeg == 0 || nSeg > 256) return false;
    for (size_t i = 0; i < nSeg; ++i) {
        uintptr_t seg = begin + i * 0x28;
        int sStart = *reinterpret_cast<int*>(seg + 0x00);
        int sEnd   = *reinterpret_cast<int*>(seg + 0x10);
        if (slice >= sStart && slice <= sEnd) {
            outStart = sStart;
            outEnd   = sEnd;
            return true;
        }
    }
    return false;
}

static bool is_slice_in_active_segment(uintptr_t trkAddr, int slice) {
    int s0 = 0, s1 = 0;
    return get_slice_segment(trkAddr, slice, s0, s1);
}

// Pick the highest-weight open outgoing edge at a junction boundary (avoids closed/zero-weight branches)
static int pick_best_junction_branch(uintptr_t trkAddr, int boundarySlice, int delta) {
    uintptr_t mapPtr  = *reinterpret_cast<uintptr_t*>(trkAddr + 0x14);
    uintptr_t jVecPtr = *reinterpret_cast<uintptr_t*>(trkAddr + 0x1C);
    if (mapPtr < 0x10000 || jVecPtr < 0x10000) return -1;
    int jIdx = static_cast<int>(*reinterpret_cast<int8_t*>(mapPtr + boundarySlice));
    if (jIdx < 0) return -1;

    uintptr_t jBegin = *reinterpret_cast<uintptr_t*>(jVecPtr);
    uintptr_t jEnd   = *reinterpret_cast<uintptr_t*>(jVecPtr + 4);
    if (jBegin < 0x10000 || jEnd <= jBegin) return -1;
    size_t nJunc = (jEnd - jBegin) / 0x38;
    if (static_cast<size_t>(jIdx) >= nJunc) return -1;

    uintptr_t junc = jBegin + static_cast<size_t>(jIdx) * 0x38;
    int edgeCount = *reinterpret_cast<int*>(junc + 0x20);
    if (edgeCount <= 0 || edgeCount > 8) return -1;

    int wantDir = (delta <= 0) ? 1 : 0;
    int bestIdx = -1;
    float bestWeight = -1.0f;
    for (int i = 0; i < edgeCount; ++i) {
        uintptr_t edge = *reinterpret_cast<uintptr_t*>(junc + i * 4);
        if (edge < 0x10000) continue;
        int dir = *reinterpret_cast<int*>(edge + 0x0C);
        if (dir != wantDir) continue;
        float w = *reinterpret_cast<float*>(edge + 0x08);
        if (!std::isfinite(w)) w = 0.0f;
        if (bestIdx < 0 || w > bestWeight) {
            bestWeight = w;
            bestIdx = i;
        }
    }
    return bestIdx;
}

static int advance_track_slice(uintptr_t trkAddr, int count, int curSlice, int delta) {
    if (count <= 0) return 0;
    if (curSlice < 0 || curSlice >= count) curSlice = ((curSlice % count) + count) % count;
    if (delta == 0) return curSlice;

    static const uint8_t kSig[9] = { 0x83, 0xEC, 0x08, 0x53, 0x55, 0x56, 0x8B, 0x71, 0x18 };
    static bool s_sigChecked = false, s_sigOk = false;
    if (!s_sigChecked) {
        s_sigOk = (std::memcmp(reinterpret_cast<void*>(ADDR_TRACK_ADVANCE_SLICE), kSig, sizeof(kSig)) == 0);
        s_sigChecked = true;
    }

    int sStart = 0, sEnd = 0;
    if (s_sigOk && get_slice_segment(trkAddr, curSlice, sStart, sEnd)) {
        int raw = curSlice + delta;
        if (raw >= sStart && raw <= sEnd) return raw;
        int boundary = (delta > 0) ? sEnd : sStart;
        int bestBranch = pick_best_junction_branch(trkAddr, boundary, delta);
        auto fn = reinterpret_cast<TrackAdvanceSliceFn>(ADDR_TRACK_ADVANCE_SLICE);
        int next = fn(reinterpret_cast<void*>(trkAddr), curSlice, delta, bestBranch);
        if (next >= 0 && next < count) return next;
    }
    return ((curSlice + delta) % count + count) % count;
}

static int find_closest_active_slice(uintptr_t trkAddr, const TrackSlice* slices, int count, const Vec3& pos) {
    int best = 0;
    float bestD2 = 1e30f;
    for (int i = 0; i < count; ++i) {
        if (!is_slice_in_active_segment(trkAddr, i)) continue;
        float dx = slices[i].center.x - pos.x;
        float dy = slices[i].center.y - pos.y;
        float dz = slices[i].center.z - pos.z;
        float d2 = dx*dx + dy*dy + dz*dz;
        if (d2 < bestD2) { bestD2 = d2; best = i; }
    }
    if (bestD2 < 1e29f) return best;
    for (int i = 0; i < count; ++i) {
        float dx = slices[i].center.x - pos.x;
        float dy = slices[i].center.y - pos.y;
        float dz = slices[i].center.z - pos.z;
        float d2 = dx*dx + dy*dy + dz*dz;
        if (d2 < bestD2) { bestD2 = d2; best = i; }
    }
    return best;
}

// Search strictly along the active open road graph (via Track::AdvanceSlice) so Autopilot
// NEVER snaps onto closed-off alternate branch slices behind barriers!
static int find_closest_route_slice(uintptr_t trkAddr, const TrackSlice* slices, int count, const Vec3& pos, int hint, int dir) {
    if (hint >= 0 && hint < count) {
        int best = hint;
        float bestD2 = 1e30f;
        for (int step = -4; step <= 14; ++step) {
            int idx = advance_track_slice(trkAddr, count, hint, step * dir);
            float dx = slices[idx].center.x - pos.x;
            float dy = slices[idx].center.y - pos.y;
            float dz = slices[idx].center.z - pos.z;
            float d2 = dx*dx + dy*dy + dz*dz;
            if (d2 < bestD2) { bestD2 = d2; best = idx; }
        }
        if (bestD2 < 900.0f) return best;
    }
    return find_closest_active_slice(trkAddr, slices, count, pos);
}

// ---------------------------------------------------------------------------
// On-Rails 3D Spline Autopilot (ZERO drift, active junction graph, overtaking!)
// ---------------------------------------------------------------------------
static void step_on_rails_autopilot(uint8_t* car, float dt) {
    uintptr_t trkAddr = 0;
    const TrackSlice* slices = nullptr;
    int count = 0;
    if (!get_track_slices(trkAddr, slices, count)) return;

    Vec3 pos = *reinterpret_cast<Vec3*>(car + OFF_CAR_POS);
    Vec3 vel = *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL);
    Mat3 mat = *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT);
    if (!is_finite3(pos) || !is_finite3(mat.f)) return;

    // Always follow the track's true race direction (0x00657430: 0 = forward, non-zero = reversed)
    g_autoDir = (*reinterpret_cast<volatile uint32_t*>(ADDR_TRACK_REVERSED) != 0) ? -1 : 1;

    int engineSlice = static_cast<int>(*reinterpret_cast<volatile int16_t*>(car + OFF_CAR_SLICE));
    if (g_reqInitAuto || g_autoSlice < 0 || g_autoSlice >= count) {
        g_reqInitAuto = false;
        if (engineSlice >= 0 && engineSlice < count && is_slice_in_active_segment(trkAddr, engineSlice)) {
            g_autoSlice = engineSlice;
        } else {
            g_autoSlice = find_closest_active_slice(trkAddr, slices, count, pos);
        }
        g_autoLane = 0.0f;
        g_autoSpeedMs = is_finite3(vel) ? clampf(len3(vel), 10.0f, 106.0f) : 25.0f;
    } else {
        g_autoSlice = find_closest_route_slice(trkAddr, slices, count, pos, g_autoSlice, g_autoDir);
    }

    const TrackSlice& curS = slices[g_autoSlice];
    int iNear = advance_track_slice(trkAddr, count, g_autoSlice, g_autoDir * 4);
    int iMid  = advance_track_slice(trkAddr, count, g_autoSlice, g_autoDir * 9);
    int iFar  = advance_track_slice(trkAddr, count, g_autoSlice, g_autoDir * 16);

    Vec3 fallbackFwd = { curS.forward.x * g_autoDir, curS.forward.y * g_autoDir, curS.forward.z * g_autoDir };
    Vec3 tanNow = norm3({ slices[iNear].center.x - curS.center.x,
                          slices[iNear].center.y - curS.center.y,
                          slices[iNear].center.z - curS.center.z }, fallbackFwd);
    Vec3 tanFar = norm3({ slices[iFar].center.x - slices[iMid].center.x,
                          slices[iFar].center.y - slices[iMid].center.y,
                          slices[iFar].center.z - slices[iMid].center.z }, tanNow);
    Vec3 roadUp    = is_finite3(curS.normal) ? norm3(curS.normal, { 0, 1, 0 }) : Vec3{ 0, 1, 0 };
    Vec3 roadRight = norm3(cross3(roadUp, tanNow), { 1, 0, 0 });

    float halfL = clampf(curS.leftWidth  - 1.6f, 0.5f, 4.0f);
    float halfR = clampf(curS.rightWidth - 1.6f, 0.5f, 4.0f);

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
    // Wide, clearly noticeable speed scaling across 0.4x..2.0x without premature cap saturation:
    //   0.4x -> 50..76 km/h | 1.0x -> 120..190 km/h | 1.5x -> 180..285 km/h | 2.0x -> 240..380 km/h
    float baseKmh  = 120.0f + 70.0f * (align * align);
    float targetMs = clampf((baseKmh * g_boostPower) / 3.6f, 14.0f, 106.0f);

    float accelRate = (targetMs > g_autoSpeedMs) ? (22.0f + 16.0f * g_boostPower) : 52.0f;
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

// Smooth Grip-Stabilized Nitro / Speed Boost (zero spinout, full steering control!)
static void apply_manual_boost(uint8_t* car, float dt, float power, float baseAccel, float maxKmh, float turnRate) {
    Vec3 vel = *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL);
    Mat3 mat = *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT);
    if (!is_finite3(vel) || !is_finite3(mat.f) || !is_finite3(mat.r)) return;
    if (len3(mat.f) < 0.8f || len3(mat.r) < 0.8f) return;

    // Active Grip Lock: align horizontal velocity smoothly with the car's nose so turning never spins out!
    Vec3 fh = { mat.f.x, 0.0f, mat.f.z };
    float fhLen = std::sqrt(fh.x * fh.x + fh.z * fh.z);
    if (fhLen > 0.2f) {
        fh.x /= fhLen;
        fh.z /= fhLen;
        float hFwd = vel.x * fh.x + vel.z * fh.z;
        if (hFwd > 1.5f) {
            float hSpd = std::sqrt(vel.x * vel.x + vel.z * vel.z);
            float grip = clampf(dt * 26.0f, 0.0f, 0.85f);
            vel.x += (fh.x * hSpd - vel.x) * grip;
            vel.z += (fh.z * hSpd - vel.z) * grip;
        }
    }

    // Pause forward thrust while braking or reversing; throttle down smoothly during sharp turns
    uint8_t brake = *reinterpret_cast<volatile uint8_t*>(car + OFF_CAR_BRAKE);
    float fwdSpeed = dot3(vel, mat.f);
    float maxMs    = clampf(maxKmh, 90.0f, 360.0f) / 3.6f;

    if (brake <= 10 && fwdSpeed >= -0.5f && fwdSpeed < maxMs) {
        float turnThrottle = clampf(1.0f - turnRate * 0.55f, 0.20f, 1.0f);
        float accel = baseAccel * clampf(power, 0.4f, 2.0f) * turnThrottle * dt;
        if (fwdSpeed + accel > maxMs) accel = maxMs - fwdSpeed;
        if (accel > 0.0f) {
            vel.x += mat.f.x * accel;
            vel.z += mat.f.z * accel;
        }
    }
    if (is_finite3(vel) && len3(vel) < 110.0f) {
        *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL) = vel;
    }
}

void __fastcall hkAIHighHumanExecute(void* thisPtr, void* /*edx*/) {
    if (!g_unloading && g_autopilot && !g_fly) return;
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
        if (g_dx7PageFlipHooked) {
            const uint8_t origPfJmp[5] = { 0xE9, 0x8E, 0x86, 0x00, 0x00 };
            write_mem(base + DX7_OFF_PAGEFLIP_JMP, origPfJmp, 5, true);
            g_dx7PageFlipHooked = false;
        }
        if (g_dx7FlipStatPatched) {
            const uint8_t origFlipStat[6] = { 0x0F, 0x85, 0xD3, 0x00, 0x00, 0x00 };
            write_mem(base + DX7_OFF_SKIP_FLIPSTAT, origFlipStat, 6, true);
            g_dx7FlipStatPatched = false;
        }
        if (g_dx7VblankPatched) {
            const uint8_t origVblank[5] = { 0xA1, 0x20, 0x8E, 0x05, 0x60 };
            write_mem(base + DX7_OFF_SYNC_VBLANK, origVblank, 5, true);
            g_dx7VblankPatched = false;
        }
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
    if (g_origGetHostByName)   { hook_iat_ordinal(exeMod, "WSOCK32.dll", 52,            reinterpret_cast<void*>(g_origGetHostByName),   nullptr); g_origGetHostByName   = nullptr; }

    if (g_aiHooked) {
        uintptr_t origFn = ADDR_AIHIGH_HUMAN_EXEC;
        write_mem(ADDR_AIHIGH_HUMAN_VT0, &origFn, 4, false);
        g_aiHooked = false;
    }
    if (g_comboHooked) {
        write_mem(ADDR_COMBO_BASEINIT_CALL, ORIG_COMBO_CALL, 5, true);
        g_comboHooked = false;
    }
    for (int i = 0; i < 3; ++i) {
        if (g_diCallHooked[i]) {
            write_mem(ADDR_DI_CALLS[i], ORIG_DI_CALLS[i], 5, true);
            g_diCallHooked[i] = false;
        }
    }
    if (g_resetLoopHooked) {
        write_mem(ADDR_RESET_INIT_CHECK_CALL, ORIG_RESET_INIT_CALL, 5, true);
        write_mem(ADDR_RESET_ADVANCE_CALL,    ORIG_RESET_ADV_CALL,  5, true);
        write_mem(ADDR_RESET_LOOP_CHECK_CALL, ORIG_RESET_LOOP_CALL, 5, true);
        g_resetLoopHooked = false;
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
    TextOutA(hdc, 78, y, label, static_cast<int>(std::strlen(label)));
    if (badge && badge[0]) {
        SelectObject(hdc, g_fontBold);
        SetTextColor(hdc, badgeCol);
        RECT br = { 226, y, 322, y + 16 };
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

        // Zero-allocation cached backbuffer DC/bitmap & GDI brushes (no per-frame heap/GDI churn!)
        if (!g_hudMemDC) {
            g_hudMemDC  = CreateCompatibleDC(hdc);
            g_hudMemBmp = CreateCompatibleBitmap(hdc, W, H);
            g_hudOldBmp = SelectObject(g_hudMemDC, g_hudMemBmp);
        }
        HDC memDC = g_hudMemDC;

        FillRect(memDC, &rc, g_brBg);

        RECT bar = { 0, 0, W, 3 };
        FillRect(memDC, &bar, g_brAccent);

        HGDIOBJ oldPen = SelectObject(memDC, g_penBorder);
        HGDIOBJ oldBr  = SelectObject(memDC, GetStockObject(NULL_BRUSH));
        Rectangle(memDC, 0, 0, W, H);
        SelectObject(memDC, oldPen);
        SelectObject(memDC, oldBr);

        SetBkMode(memDC, TRANSPARENT);
        HGDIOBJ oldFont = SelectObject(memDC, g_fontTitle);
        SetTextColor(memDC, RGB(255, 205, 75));
        TextOutA(memDC, 10, 8, "NFS5 HD MOD", 11);

        SelectObject(memDC, g_fontSmall);
        SetTextColor(memDC, g_inRace ? RGB(80, 235, 140) : RGB(130, 145, 170));
        char hdr[48];
        if (g_liveFps > 0)
            std::snprintf(hdr, sizeof(hdr), "%d FPS | %s | [INS]", g_liveFps, g_inRace ? "RACE" : "MENU");
        else
            std::snprintf(hdr, sizeof(hdr), "%s | [INS] Hide", g_inRace ? "RACE" : "MENU");
        RECT hr = { 108, 9, W - 10, 24 };
        DrawTextA(memDC, hdr, -1, &hr, DT_RIGHT | DT_SINGLELINE);

        RECT sep1 = { 10, 27, W - 10, 28 };
        FillRect(memDC, &sep1, g_brSep);

        SelectObject(memDC, g_fontBody);
        const COLORREF cOn  = RGB(72, 242, 145);
        const COLORREF cHot = RGB(255, 168, 56);
        const COLORREF cOff = RGB(102, 112, 128);

        int y = 33, dy = 17;
        draw_row(memDC, y, "Ctrl+F1",   "Fly Car (Mouse+WASD)",  g_fly ? "ON" : "OFF", g_fly ? cOn : cOff, g_fly); y += dy;
        const char* gpuTxt = (g_gpuPref == 2) ? "dGPU" : ((g_gpuPref == 1) ? "iGPU" : "AUTO");
        COLORREF gpuCol = (g_gpuPref == 2) ? cHot : ((g_gpuPref == 1) ? cOn : RGB(150, 180, 220));
        draw_row(memDC, y, "Ctrl+F2",   "GPU Mode (DX11/Rst)",   gpuTxt, gpuCol, true); y += dy;
        draw_row(memDC, y, "Ctrl+F3",   "Freecam (Mouse+IJKL)",  g_freecam ? "ON" : "OFF", g_freecam ? cOn : cOff, g_freecam); y += dy;
        char autoBuf[24];
        std::snprintf(autoBuf, sizeof(autoBuf), "%s x%.1f", g_autopilot ? "RAILS" : "OFF", g_boostPower);
        draw_row(memDC, y, "Ctrl+F4",   "Autopilot (PgUp/Dn)",   autoBuf, g_autopilot ? cOn : cOff, g_autopilot); y += dy;
        const char* bTxt = g_nitroHeld ? "NITRO!" : (g_speedBoost ? "ON" : "OFF");
        draw_row(memDC, y, "X / ^F8",   "Smooth Nitro (Grip)",   bTxt, g_nitroHeld ? cHot : (g_speedBoost ? cOn : cOff), g_nitroHeld || g_speedBoost); y += dy;
        char fpsBuf[20];
        if (g_fpsMode == 0)      std::snprintf(fpsBuf, sizeof(fpsBuf), "%d Hz", g_refreshHz);
        else if (g_fpsMode == 1) std::snprintf(fpsBuf, sizeof(fpsBuf), "MAX");
        else                     std::snprintf(fpsBuf, sizeof(fpsBuf), "60 Hz");
        draw_row(memDC, y, "Ctrl+F9",   "FPS Unlock / Limit",    fpsBuf, (g_fpsMode == 1) ? cHot : cOn, true); y += dy;
        draw_row(memDC, y, "^F5 / ^F6", "Save / Load Teleport",  g_hasSavedTp ? "SAVED" : "-", g_hasSavedTp ? cOn : cOff, g_hasSavedTp); y += dy;
        draw_row(memDC, y, "^F7 / ^F10","TP->Cam / Unload",      g_dx7Patched ? "1080p" : "", cOn, false); y += dy + 4;

        RECT sep2 = { 10, y, W - 10, y + 1 };
        FillRect(memDC, &sep2, g_brSep);
        y += 5;

        SelectObject(memDC, g_fontSmall);
        char foot[96];
        if (g_inRace) std::snprintf(foot, sizeof(foot), "%.0f km/h | %s", g_hudKmh, g_lastMsg);
        else          std::snprintf(foot, sizeof(foot), "%s", g_lastMsg);
        SetTextColor(memDC, RGB(165, 200, 235));
        TextOutA(memDC, 10, y, foot, static_cast<int>(std::strlen(foot)));

        SelectObject(memDC, oldFont);
        BitBlt(hdc, 0, 0, W, H, memDC, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static DWORD WINAPI OverlayThread(LPVOID) {
    WNDCLASSA wc = {};
    wc.lpfnWndProc = OverlayWndProc;
    wc.hInstance = g_hModule;
    wc.lpszClassName = "NFS5InternalHudOverlayV11";
    RegisterClassA(&wc);

    g_fontTitle = CreateFontA(15, 0, 0, 0, FW_BOLD,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    g_fontBody  = CreateFontA(13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    g_fontBold  = CreateFontA(13, 0, 0, 0, FW_BOLD,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    g_fontSmall = CreateFontA(12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Consolas");
    g_brBg      = CreateSolidBrush(RGB(14, 16, 22));
    g_brAccent  = CreateSolidBrush(RGB(56, 152, 255));
    g_brSep     = CreateSolidBrush(RGB(36, 42, 56));
    g_penBorder = CreatePen(PS_SOLID, 1, RGB(50, 60, 82));

    constexpr int W = 332, H = 203;
    g_overlayHwnd = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        wc.lpszClassName, "", WS_POPUP,
        14, 14, W, H, nullptr, nullptr, g_hModule, nullptr);
    if (!g_overlayHwnd) return 0;

    SetLayeredWindowAttributes(g_overlayHwnd, 0, 226, LWA_ALPHA);
    ShowWindow(g_overlayHwnd, SW_SHOWNOACTIVATE);

    KeyEdge keys;
    MSG msg = {};
    DWORD lastRepaint  = 0;
    DWORD lastSysCheck = 0;
    DWORD lastZCheck   = 0;
    bool  wasVisible   = true;
    uint32_t lastHudSig = 0;

    while (!g_unloading) {
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }

        uint8_t* car = get_player_car();
        bool inRace  = (car != nullptr) && has_active_track();
        g_inRace     = inRace;

        bool ctrl   = is_down(VK_CONTROL);
        bool pIns   = keys.pressed(VK_INSERT);
        bool pF1    = keys.pressed(VK_F1);
        bool pF2    = keys.pressed(VK_F2);
        bool pF3    = keys.pressed(VK_F3);
        bool pF4    = keys.pressed(VK_F4);
        bool pF5    = keys.pressed(VK_F5);
        bool pF6    = keys.pressed(VK_F6);
        bool pF7    = keys.pressed(VK_F7);
        bool pF8    = keys.pressed(VK_F8);
        bool pF9    = keys.pressed(VK_F9);
        bool pF10   = keys.pressed(VK_F10);
        bool pPgUp  = keys.pressed(VK_PRIOR);
        bool pPgDn  = keys.pressed(VK_NEXT);
        bool pPlus  = keys.pressed(VK_OEM_PLUS)  || keys.pressed(VK_ADD);
        bool pMinus = keys.pressed(VK_OEM_MINUS) || keys.pressed(VK_SUBTRACT);

        if (pIns) { g_menuOpen = !g_menuOpen; play_tone(g_menuOpen ? 820 : 520, 35); }
        if (ctrl && pF1) {
            g_fly = !g_fly;
            if (g_fly) { g_autopilot = false; g_speedBoost = false; g_reqInitFly = true; }
            play_tone(g_fly ? 1050 : 600, 45);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), g_fly ? "Fly ON (Mouse+WASD)" : "Fly OFF");
            ++g_msgGen;
        }
        if (ctrl && pF2) {
            int nextPref = (g_gpuPref == 2) ? 1 : ((g_gpuPref == 1) ? 0 : 2);
            if (write_gpu_pref(nextPref)) {
                g_gpuPref = nextPref;
                play_tone(nextPref == 2 ? 1400 : (nextPref == 1 ? 950 : 750), 40);
                if (nextPref == 2)      std::snprintf(g_lastMsg, sizeof(g_lastMsg), "GPU->dGPU (Restart game!)");
                else if (nextPref == 1) std::snprintf(g_lastMsg, sizeof(g_lastMsg), "GPU->iGPU Eco (Restart!)");
                else                    std::snprintf(g_lastMsg, sizeof(g_lastMsg), "GPU->AUTO (Restart game!)");
                ++g_msgGen;
            }
        }
        if (ctrl && pF3) {
            g_freecam = !g_freecam;
            if (g_freecam) g_reqInitCam = true;
            play_tone(g_freecam ? 1150 : 600, 45);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), g_freecam ? "Freecam ON (Mouse+IJKL)" : "Freecam OFF");
            ++g_msgGen;
        }
        if (ctrl && pF4) {
            g_autopilot = !g_autopilot;
            if (g_autopilot) { g_fly = false; g_reqInitAuto = true; }
            play_tone(g_autopilot ? 1220 : 600, 45);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), g_autopilot ? "Autopilot ON (x%.1f)" : "Autopilot OFF", g_boostPower);
            ++g_msgGen;
        }
        if (ctrl && pF8) {
            g_speedBoost = !g_speedBoost;
            if (g_speedBoost) { g_fly = false; }
            play_tone(g_speedBoost ? 1350 : 600, 45);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), g_speedBoost ? "Smooth Boost ON (x%.1f)" : "Smooth Boost OFF", g_boostPower);
            ++g_msgGen;
        }
        if (ctrl && pF9) {
            g_fpsMode = (g_fpsMode + 1) % 3;
            g_pfNextTarget.QuadPart = 0;
            play_tone(g_fpsMode == 1 ? 1480 : (g_fpsMode == 0 ? 1180 : 780), 40);
            if (g_fpsMode == 0)      std::snprintf(g_lastMsg, sizeof(g_lastMsg), "FPS: Monitor (%d Hz)", g_refreshHz);
            else if (g_fpsMode == 1) std::snprintf(g_lastMsg, sizeof(g_lastMsg), "FPS: UNLOCKED (MAX)");
            else                     std::snprintf(g_lastMsg, sizeof(g_lastMsg), "FPS: 60 Hz Cap");
            ++g_msgGen;
        }
        if (pPgUp || (ctrl && pPlus)) {
            g_boostPower = clampf(g_boostPower + 0.10f, 0.40f, 2.00f);
            play_tone(1320, 30);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), "Speed: x%.1f (~%.0f km/h)", g_boostPower, 190.0f * g_boostPower);
            ++g_msgGen;
        }
        if (pPgDn || (ctrl && pMinus)) {
            g_boostPower = clampf(g_boostPower - 0.10f, 0.40f, 2.00f);
            play_tone(760, 30);
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), "Speed: x%.1f (~%.0f km/h)", g_boostPower, 190.0f * g_boostPower);
            ++g_msgGen;
        }
        if (ctrl && pF5 && inRace) { g_reqTpSave = true; play_tone(950, 35, 1250, 35); }
        if (ctrl && pF6 && inRace && g_hasSavedTp) { g_reqTpLoad = true; play_tone(1250, 35, 950, 35); }
        if (ctrl && pF7 && inRace) { g_reqTpCamOrHop = true; play_tone(1100, 40, 1400, 40); }
        if (ctrl && pF10) { g_unloading = true; break; }

        bool wantVis = g_menuOpen && !g_unloading;
        if (wantVis != wasVisible) {
            ShowWindow(g_overlayHwnd, wantVis ? SW_SHOWNOACTIVATE : SW_HIDE);
            if (wantVis) {
                SetWindowPos(g_overlayHwnd, HWND_TOPMOST, 14, 14, W, H, SWP_NOACTIVATE | SWP_NOSIZE);
                lastHudSig = 0; // force immediate repaint on show
            }
            wasVisible = wantVis;
        }

        DWORD now = GetTickCount();

        // Low-frequency (2Hz) engine options & borderless window guard (zero CPU impact!)
        if (now - lastSysCheck >= 500) {
            lastSysCheck = now;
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
        }

        // Dirty-checked HUD repaint (<= 10Hz, 0 repaints when hidden or unchanged -> zero DWM stutter!)
        if (wantVis && (now - lastRepaint >= 100)) {
            lastRepaint = now;
            uint32_t sig = (static_cast<uint32_t>(inRace) << 0)
                         | (static_cast<uint32_t>(g_fly) << 1)
                         | (static_cast<uint32_t>(g_freecam) << 2)
                         | (static_cast<uint32_t>(g_autopilot) << 3)
                         | (static_cast<uint32_t>(g_speedBoost) << 4)
                         | (static_cast<uint32_t>(g_nitroHeld) << 5)
                         | (static_cast<uint32_t>(g_hasSavedTp) << 6)
                         | (static_cast<uint32_t>(g_dx7Patched) << 7)
                         | (static_cast<uint32_t>(g_fpsMode & 3) << 8)
                         | (static_cast<uint32_t>(g_gpuPref & 3) << 26)
                         | (static_cast<uint32_t>(static_cast<int>(g_boostPower * 10.0f) & 0x3F) << 10)
                         | (static_cast<uint32_t>(g_liveFps & 0x3FF) << 16)
                         ^ (static_cast<uint32_t>(inRace ? static_cast<int>(g_hudKmh) : 0) * 2654435761u)
                         ^ (g_msgGen * 40503u);
            if (sig != lastHudSig) {
                lastHudSig = sig;
                InvalidateRect(g_overlayHwnd, nullptr, FALSE);
            }
            // Only re-assert TOPMOST if the game window itself slipped above the HUD (never fight Win11/NVIDIA bands!)
            if (now - lastZCheck >= 2000) {
                lastZCheck = now;
                if (g_gameHwnd && GetWindow(g_overlayHwnd, GW_HWNDPREV) == g_gameHwnd) {
                    SetWindowPos(g_overlayHwnd, HWND_TOPMOST, 14, 14, W, H, SWP_NOACTIVATE | SWP_NOSIZE);
                }
            }
        }
        Sleep(12);
    }

    if (g_hudMemDC) {
        if (g_hudOldBmp) SelectObject(g_hudMemDC, g_hudOldBmp);
        if (g_hudMemBmp) DeleteObject(g_hudMemBmp);
        DeleteDC(g_hudMemDC);
        g_hudMemDC = nullptr; g_hudMemBmp = nullptr; g_hudOldBmp = nullptr;
    }
    if (g_brBg)      { DeleteObject(g_brBg);      g_brBg = nullptr; }
    if (g_brAccent)  { DeleteObject(g_brAccent);  g_brAccent = nullptr; }
    if (g_brSep)     { DeleteObject(g_brSep);     g_brSep = nullptr; }
    if (g_penBorder) { DeleteObject(g_penBorder); g_penBorder = nullptr; }

    DestroyWindow(g_overlayHwnd); g_overlayHwnd = nullptr;
    if (g_fontTitle) { DeleteObject(g_fontTitle); g_fontTitle = nullptr; }
    if (g_fontBody)  { DeleteObject(g_fontBody);  g_fontBody  = nullptr; }
    if (g_fontBold)  { DeleteObject(g_fontBold);  g_fontBold  = nullptr; }
    if (g_fontSmall) { DeleteObject(g_fontSmall); g_fontSmall = nullptr; }
    UnregisterClassA(wc.lpszClassName, g_hModule);

    play_tone(920, 55, 480, 85);
    g_autopilot = false; g_speedBoost = false; g_freecam = false; g_fly = false;
    restore_all_hooks();

    Sleep(160);
    if (g_trampoline) { VirtualFree(g_trampoline, 0, MEM_RELEASE); g_trampoline = nullptr; }
    FreeLibraryAndExitThread(g_hModule, 0);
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
    bool inRace  = (car != nullptr) && has_active_track();
    g_inRace     = inRace;

    if (g_wasInRace && !inRace) {
        g_autoSlice = -1;
        g_flyVel = { 0, 0, 0 };
        g_nitroHeld = false;
        g_hasPrevFwd = false;
    }
    g_wasInRace = inRace;

    if (inRace) {
        if (g_reqTpSave) {
            g_reqTpSave = false;
            g_savedPos = *reinterpret_cast<Vec3*>(car + OFF_CAR_POS);
            g_savedMat = *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT);
            g_hasSavedTp = true;
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), "TP Saved!");
            ++g_msgGen;
        }
        if (g_reqTpLoad && g_hasSavedTp) {
            g_reqTpLoad = false;
            *reinterpret_cast<Vec3*>(car + OFF_CAR_POS)      = g_savedPos;
            *reinterpret_cast<Vec3*>(car + OFF_CAR_PREV_POS) = g_savedPos;
            *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT)   = g_savedMat;
            *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL)      = { 0, 0, 0 };
            g_autoSlice = -1;
            std::snprintf(g_lastMsg, sizeof(g_lastMsg), "Teleported!");
            ++g_msgGen;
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
            ++g_msgGen;
        }

        Vec3 curVel = *reinterpret_cast<Vec3*>(car + OFF_CAR_VEL);
        if (is_finite3(curVel)) {
            float spd = len3(curVel) * 3.6f;
            g_hudKmh = (std::isfinite(spd) && spd >= 0.0f && spd < 999.0f) ? spd : 0.0f;
        } else {
            g_hudKmh = 0.0f;
        }

        // Track live yaw rate (rad/s) for smooth corner-aware Nitro/Boost
        Mat3 curMat = *reinterpret_cast<Mat3*>(car + OFF_CAR_ORIENT);
        float turnRate = 0.0f;
        if (is_finite3(curMat.f)) {
            if (g_hasPrevFwd && is_finite3(g_prevCarFwd)) {
                float c = clampf(dot3(g_prevCarFwd, curMat.f), -1.0f, 1.0f);
                turnRate = std::acos(c) / dt;
            }
            g_prevCarFwd = curMat.f;
            g_hasPrevFwd = true;
        }

        if (g_fly) {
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
            // Smooth Grip-Stabilized Nitro on [X] / continuous Boost on [F8]
            bool nitro = is_down('X');
            g_nitroHeld = nitro;
            if (nitro || g_speedBoost) {
                float baseAccel = nitro ? 14.0f : 10.0f;
                float cap = nitro ? (175.0f + 90.0f * g_boostPower) : (150.0f + 75.0f * g_boostPower);
                apply_manual_boost(car, dt, g_boostPower, baseAccel, cap, turnRate);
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
    hook_iat_ordinal(exeMod, "WSOCK32.dll", 52,            reinterpret_cast<void*>(&hkGetHostByName),      reinterpret_cast<void**>(&g_origGetHostByName));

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
    // Cache DirectInput GetDeviceInfo results (eliminates severe Win11 Options-menu HID.DLL mouse freeze!)
    for (int i = 0; i < 3; ++i) {
        if (std::memcmp(reinterpret_cast<void*>(ADDR_DI_CALLS[i]), ORIG_DI_CALLS[i], 5) == 0) {
            uint8_t callPatch[5] = { 0xE8, 0, 0, 0, 0 };
            int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hkFillDIDeviceInfo) - (ADDR_DI_CALLS[i] + 5));
            std::memcpy(callPatch + 1, &rel, 4);
            if (write_mem(ADDR_DI_CALLS[i], callPatch, 5, true))
                g_diCallHooked[i] = true;
        }
    }
    // Guard point-to-point end-of-track car reset loop (fixes 100% CPU hang at 0x0040F666..0x0040F691!)
    if (std::memcmp(reinterpret_cast<void*>(ADDR_RESET_INIT_CHECK_CALL), ORIG_RESET_INIT_CALL, 5) == 0 &&
        std::memcmp(reinterpret_cast<void*>(ADDR_RESET_ADVANCE_CALL),    ORIG_RESET_ADV_CALL,  5) == 0 &&
        std::memcmp(reinterpret_cast<void*>(ADDR_RESET_LOOP_CHECK_CALL), ORIG_RESET_LOOP_CALL, 5) == 0) {
        uint8_t p1[5] = { 0xE8, 0, 0, 0, 0 };
        uint8_t p2[5] = { 0xE8, 0, 0, 0, 0 };
        uint8_t p3[5] = { 0xE8, 0, 0, 0, 0 };
        int32_t r1 = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hkResetCheckInit)    - (ADDR_RESET_INIT_CHECK_CALL + 5));
        int32_t r2 = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hkResetAdvanceSlice) - (ADDR_RESET_ADVANCE_CALL    + 5));
        int32_t r3 = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&hkResetCheckLoop)    - (ADDR_RESET_LOOP_CHECK_CALL + 5));
        std::memcpy(p1 + 1, &r1, 4);
        std::memcpy(p2 + 1, &r2, 4);
        std::memcpy(p3 + 1, &r3, 4);
        if (write_mem(ADDR_RESET_INIT_CHECK_CALL, p1, 5, true) &&
            write_mem(ADDR_RESET_ADVANCE_CALL,    p2, 5, true) &&
            write_mem(ADDR_RESET_LOOP_CHECK_CALL, p3, 5, true)) {
            g_resetLoopHooked = true;
        }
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

        // Enable 1ms timer resolution (main game thread is pinned to Core 0 in hkThrashPageFlip
        // so GPU driver worker threads & audio stay free across all CPU cores for 165+ FPS!)
        if (timeBeginPeriod(1) == TIMERR_NOERROR) g_timerActive = true;

        enable_dpi_awareness();
        g_deskW = GetSystemMetrics(SM_CXSCREEN);
        g_deskH = GetSystemMetrics(SM_CYSCREEN);
        if (g_deskW < 640 || g_deskH < 480) { g_deskW = 1920; g_deskH = 1080; }
        DEVMODEA dm = {};
        dm.dmSize = sizeof(dm);
        if (EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &dm) &&
            dm.dmDisplayFrequency >= 30 && dm.dmDisplayFrequency <= 500) {
            g_refreshHz = static_cast<int>(dm.dmDisplayFrequency);
        }
        g_gpuPref = read_gpu_pref();
        std::snprintf(g_lastMsg, sizeof(g_lastMsg), "Win11 HD + %dHz Ready!", g_refreshHz);
        g_cx = g_deskW / 2;
        g_cy = g_deskH / 2;
        QueryPerformanceFrequency(&g_qpcFreq);

        g_hooksOk = install_hooks();

        HANDLE h = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    }
    return TRUE;
}
