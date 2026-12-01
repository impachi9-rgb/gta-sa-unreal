// FX Probe: an ASI plugin for gta_sa.exe 1.0 US that makes the original game emit a particle
// effect at a fixed place, so that a frame of the original (tools/frame-capture, FrameCapture.asi)
// can be compared with the port's frame of the same effect (-SaFxProbe=, docs/bootstrap.md,
// docs/notes/weapon-fx.ru.md).
//
// It reads fx_probe.txt beside gta_sa.exe once at start. One effect per line:
//
//     blood  x y z  dirX dirY dirZ  count brightness  everyFrames
//
// GTA metres. Every everyFrames frames (CGame::Process calls) it calls the game's own
// Fx_c::AddBlood (0x49EB00, thiscall on g_fx 0xA9AE00: point, direction, count, brightness).
// The call of CGame::Process is hooked as FrameCapture.asi hooks it, chaining to whatever the
// call pointed at before, so both plugins can be installed together in either load order.
//
// Every address below was read from the executable; the names are gta-reversed's.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr uintptr_t kGameProcessCall = 0x53E981; // Game::Idle's call of CGame::Process (0x53BEE0)
constexpr uintptr_t kBeforeGameProcessCall = 0x53E977;
constexpr uint8_t kExpectedBeforeCall[] = {0xC7, 0x05, 0xD0, 0xF0, 0xC3, 0x00, 0x00, 0x00, 0x00, 0x00, 0xE8};
constexpr uintptr_t kFx = 0xA9AE00;      // g_fx (Fx_c)
constexpr uintptr_t kAddBlood = 0x49EB00; // Fx_c::AddBlood, ret 0x10
constexpr uintptr_t kUserPause = 0xB7CB49; // CTimer::m_UserPause
constexpr uintptr_t kCodePause = 0xB7CB48; // CTimer::m_CodePause

struct Vec3 {
    float x, y, z;
};

struct Effect {
    Vec3 point{}, direction{};
    int count = 8;
    float brightness = 1.0f;
    int every = 15;
};

char g_dir[MAX_PATH]{};
void(__cdecl* g_gameProcess)() = nullptr;
std::vector<Effect> g_effects;
unsigned g_frame = 0;

using AddBloodFn = void(__thiscall*)(void* fx, const Vec3* point, const Vec3* direction, int count, float brightness);

void Log(const char* text) {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%sFxProbe.log", g_dir);
    if (FILE* file = std::fopen(path, "a")) {
        std::fprintf(file, "%s\n", text);
        std::fclose(file);
    }
}

void LoadEffects() {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%sfx_probe.txt", g_dir);
    FILE* file = std::fopen(path, "r");
    if (!file) {
        Log("No fx_probe.txt; nothing to emit.");
        return;
    }
    char line[512];
    while (std::fgets(line, sizeof(line), file)) {
        char kind[32]{};
        Effect e;
        const int n = std::sscanf(line, "%31s %f %f %f %f %f %f %d %f %d", kind, &e.point.x, &e.point.y, &e.point.z,
                                  &e.direction.x, &e.direction.y, &e.direction.z, &e.count, &e.brightness, &e.every);
        if (n == 10 && std::strcmp(kind, "blood") == 0 && e.every > 0) {
            g_effects.push_back(e);
        } else if (kind[0] && kind[0] != '#') {
            Log("Skipped a line of fx_probe.txt.");
        }
    }
    std::fclose(file);
    char text[128];
    std::snprintf(text, sizeof(text), "Read %u effects.", static_cast<unsigned>(g_effects.size()));
    Log(text);
}

void __cdecl HookedGameProcess() {
    g_gameProcess();
    if (*reinterpret_cast<const uint8_t*>(kUserPause) || *reinterpret_cast<const uint8_t*>(kCodePause)) {
        return;
    }
    ++g_frame;
    for (const Effect& e : g_effects) {
        if (g_frame % static_cast<unsigned>(e.every) == 0) {
            reinterpret_cast<AddBloodFn>(kAddBlood)(reinterpret_cast<void*>(kFx), &e.point, &e.direction, e.count,
                                                    e.brightness);
        }
    }
}

void Install() {
    const DWORD length = GetModuleFileNameA(nullptr, g_dir, MAX_PATH);
    char* slash = length < MAX_PATH ? std::strrchr(g_dir, '\\') : nullptr;
    if (slash) {
        slash[1] = '\0';
    } else {
        g_dir[0] = '\0';
    }
    if (std::memcmp(reinterpret_cast<const void*>(kBeforeGameProcessCall), kExpectedBeforeCall,
                    sizeof(kExpectedBeforeCall)) != 0) {
        Log("Not installed: this is not gta_sa.exe 1.0 US.");
        return;
    }
    LoadEffects();
    const uintptr_t next = kGameProcessCall + 5;
    int32_t relative = 0;
    std::memcpy(&relative, reinterpret_cast<const void*>(kGameProcessCall + 1), sizeof(relative));
    g_gameProcess = reinterpret_cast<void(__cdecl*)()>(next + relative); // chains to another plugin's hook
    relative = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&HookedGameProcess) - next);
    void* operand = reinterpret_cast<void*>(kGameProcessCall + 1);
    DWORD protection{};
    if (!VirtualProtect(operand, sizeof(relative), PAGE_EXECUTE_READWRITE, &protection)) {
        Log("Not installed: the call of CGame::Process could not be made writable.");
        return;
    }
    std::memcpy(operand, &relative, sizeof(relative));
    VirtualProtect(operand, sizeof(relative), protection, &protection);
    FlushInstructionCache(GetCurrentProcess(), operand, sizeof(relative));
    Log("Installed.");
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        Install();
    }
    return TRUE;
}
