#include "ControllerConfig.h"
#include "MenuSettings.h"
#include "PlayerControl.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

// Bug 97: the package was reported to crash at start in ControllerConfig::LoadSettings while reading
// gta_sa.set. This feeds the settings readers (CControllerConfigManager::LoadSettings 0x530530,
// CMenuManager::LoadSettings 0x57C8F0, CMenuManager::SaveSettings 0x57C660) the real files given on
// the command line (both user-files folders), every truncation of them and of a synthetic file,
// every single-byte corruption and deterministic garbage, then drives the keyboard and mouse
// through every table that loaded. Built with AddressSanitizer (SA_SANITIZE_SETTINGS) any read
// outside a file is reported; otherwise the checks below still catch wrong results. What the
// executable does with each file is pinned by the controls oracle (tools/prepare_controls_oracle.py,
// "load" cases); this test is about the bytes the player actually has.
namespace {

int failures{};
long long runs{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

template <typename T>
void Put(std::vector<std::uint8_t>& out, T value) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

constexpr std::size_t kTableEnd = 4 + 4 * 59 * 12;

// A version 6 file with the default keyboard table, as SaveSettings writes it.
std::vector<std::uint8_t> Synthetic() {
    sa::ControllerConfig config;
    config.InitDefaultControlConfiguration(0);
    config.InitDefaultControlConfigMouse({true, true, true, true, true, false, false});
    std::vector<std::uint8_t> out;
    Put<std::int32_t>(out, 6);
    config.SaveSettings(out);
    const std::uint8_t tail[] = {
        0x0a, 0xd7, 0xa3, 0x39, 0x01, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x01, 0x01, 0x00, 0x01, 0x00, 0x00,
        0x01, 0x00, 0x03, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x54, 0x9a, 0x99, 0xbc, 0x3f, 0x01,
        0x00, 0x00, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x1d,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5f};
    out.insert(out.end(), std::begin(tail), std::end(tail));
    return out;
}

// Everything the host does with the bytes at start and on a menu save, as LoadMenuSettings and
// LoadControls in SaBootstrapGameMode do.
void Exercise(const std::vector<std::uint8_t>& file) {
    ++runs;
    // The bytes live in an allocation of exactly their size, so a read past the end is outside it.
    std::vector<std::uint8_t> exact(file);
    exact.shrink_to_fit();
    const std::span<const std::uint8_t> bytes(exact.data(), exact.size());

    sa::ControllerConfig defaults;
    defaults.InitDefaultControlConfiguration(0);
    defaults.InitDefaultControlConfigMouse({true, true, true, true, true, false, false});
    sa::ControllerConfig loaded = defaults;
    sa::ControllerConfig::SettingsRead read{};
    const bool accepted = loaded.LoadSettings(bytes, &read);
    Check(accepted == (read != sa::ControllerConfig::SettingsRead::BadTable), "LoadSettings result and kind agree");
    if (read != sa::ControllerConfig::SettingsRead::Table) {
        bool same = true;
        for (std::size_t action = 0; action < loaded.actions.size(); ++action) {
            for (std::size_t type = 0; type < loaded.actions[action].size(); ++type) {
                same = same && loaded.actions[action][type].keyCode == defaults.actions[action][type].keyCode &&
                    loaded.actions[action][type].order == defaults.actions[action][type].order;
            }
        }
        Check(same, "a file that is not read keeps the table");
    }

    // Any key code a file holds is only compared, never used as an index unchecked.
    sa::KeyboardKeys keys;
    for (std::int32_t code = 0; code < 1100; code += 7) {
        keys.Set(code, true);
    }
    sa::MouseButtons mouse{true, true, true, true, true, true, true};
    for (std::int16_t mode : {std::int16_t{4}, std::int16_t{7}, std::int16_t{0x10}}) {
        for (bool driving : {false, true}) {
            sa::ControllerPadContext context;
            context.cameraMode = mode;
            context.playerDriving = driving;
            sa::ControllerState state{};
            loaded.AffectPadFromKeyBoard(keys, context, state);
            loaded.AffectPadFromMouse(mouse, context, state);
        }
    }
    std::vector<std::uint8_t> saved;
    loaded.SaveSettings(saved);
    Check(saved.size() == kTableEnd - 4, "SaveSettings writes the whole table");

    sa::MenuSettings settings;
    std::string error;
    const bool menu = sa::LoadMenuSettings(bytes, settings, &error);
    std::vector<std::uint8_t> rewritten;
    const bool save = sa::SaveMenuSettings(bytes, settings, rewritten, &error);
    Check(menu == save, "LoadMenuSettings and SaveMenuSettings accept the same files");
    if (save) {
        Check(rewritten.size() <= file.size(), "a rewritten file is no longer than its source");
        sa::MenuSettings again;
        Check(sa::LoadMenuSettings(rewritten, again, &error), "a rewritten file loads");
    }
}

void Truncations(const std::vector<std::uint8_t>& file) {
    for (std::size_t size = 0; size <= file.size(); ++size) {
        Exercise(std::vector<std::uint8_t>(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(size)));
    }
}

void Corruptions(const std::vector<std::uint8_t>& file) {
    for (std::size_t at = 0; at < file.size(); ++at) {
        for (std::uint8_t value : {std::uint8_t{0x00}, std::uint8_t{0xFF}, std::uint8_t{0x5F}, std::uint8_t{0x1D}}) {
            auto broken = file;
            broken[at] = value;
            Exercise(broken);
        }
    }
}

bool ReadFile(const char* path, std::vector<std::uint8_t>& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

}

int main(int argc, char** argv) {
    const auto synthetic = Synthetic();
    {
        sa::ControllerConfig config;
        sa::ControllerConfig::SettingsRead read{};
        Check(config.LoadSettings(synthetic, &read) && read == sa::ControllerConfig::SettingsRead::Table,
            "the synthetic file's table is read");
        sa::MenuSettings settings;
        Check(sa::LoadMenuSettings(synthetic, settings), "the synthetic file's menu settings are read");
    }
    Truncations(synthetic);
    Corruptions(synthetic);

    // Placeholder and tiny files.
    const std::string placeholder = "THIS FILE IS NOT VALID YET";
    Exercise(std::vector<std::uint8_t>(placeholder.begin(), placeholder.end()));
    Exercise(std::vector<std::uint8_t>(placeholder.begin(), placeholder.begin() + 10));

    // Deterministic garbage of many lengths; a few start with a plausible version.
    std::uint32_t seed = 0x13579BDFu;
    const auto next = [&seed] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<std::uint8_t>(seed >> 24);
    };
    for (std::size_t size : {1, 3, 4, 5, 29, 30, 100, 2832, 2835, 2836, 2899, 2900, 2901, 4096, 65536}) {
        for (int round = 0; round < 4; ++round) {
            std::vector<std::uint8_t> garbage(size);
            for (auto& byte : garbage) {
                byte = next();
            }
            if (round >= 2 && size >= 4) {
                const std::int32_t version = round == 2 ? 6 : 0x7FFFFFFF;
                std::memcpy(garbage.data(), &version, 4);
            }
            Exercise(garbage);
        }
    }

    // The real files: the original's and the port's, as given by SA_SETTINGS_FILES.
    int real = 0;
    for (int index = 1; index < argc; ++index) {
        std::vector<std::uint8_t> file;
        if (!ReadFile(argv[index], file)) {
            std::cout << "skipped (not found): " << argv[index] << '\n';
            continue;
        }
        ++real;
        sa::ControllerConfig config;
        sa::ControllerConfig::SettingsRead read{};
        config.LoadSettings(file, &read);
        sa::MenuSettings settings;
        std::string error;
        const bool menu = sa::LoadMenuSettings(file, settings, &error);
        std::cout << argv[index] << ": " << file.size() << " bytes, key table "
                  << (read == sa::ControllerConfig::SettingsRead::Table ? "read" : "not read") << ", menu settings "
                  << (menu ? "read" : error) << '\n';
        Truncations(file);
        Corruptions(file);
    }

    std::cout << runs << " files exercised (" << real << " real)\n";
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    return 0;
}
