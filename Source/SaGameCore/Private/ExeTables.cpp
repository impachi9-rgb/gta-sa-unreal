#include "ExeTables.h"

#include "ExeTablesInternal.h"

#include <atomic>

namespace sa {
namespace {

std::atomic<bool> gLoaded{false}; // per-process: the tables are read once from the player's executable

}

bool LoadExeTables(const ExeImage& image, std::string& error) {
    if (!image.Valid()) {
        error = "no executable";
        return false;
    }
    struct Loader {
        const char* name;
        bool (*load)(ExeReader&);
    };
    static constexpr Loader kLoaders[] = {
        {"sound distance attenuation", exe_tables::LoadAudioAttenuation},
        {"collision sounds", exe_tables::LoadAudioCollision},
        {"cutscene tracks", exe_tables::LoadAudioCutscene},
        {"radio tracks", exe_tables::LoadAudioRadio},
        {"ped speech", exe_tables::LoadAudioSpeech},
        {"vehicle sounds", exe_tables::LoadAudioVehicle},
        {"script audio banks", exe_tables::LoadAudioScript},
        {"stock animation groups", exe_tables::LoadAnimManager},
        {"menu screens", exe_tables::LoadFrontendScreens},
        {"corona flares", exe_tables::LoadCoronaFlares},
        {"arm IK bones", exe_tables::LoadIkBones},
        {"script commands without a handler", exe_tables::LoadScriptCommandDefaults},
        {"cheat keys", exe_tables::LoadCheatKeys},
        {"cloud tables", exe_tables::LoadCloudTables},
        {"ped group translation", exe_tables::LoadPopulationTranslation},
        {"stats pages", exe_tables::LoadStatPages},
    };
    for (const Loader& loader : kLoaders) {
        ExeReader reader(image);
        if (!loader.load(reader) || !reader.Ok()) {
            error = std::string(loader.name) + ": " + (reader.Ok() ? "unexpected contents" : reader.Error());
            return false;
        }
    }
    gLoaded = true;
    return true;
}

bool LoadExeTables(const std::string& exePath, std::string& error) {
    ExeImage image;
    return image.Open(exePath, error) && LoadExeTables(image, error);
}

bool ExeTablesLoaded() {
    return gLoaded;
}

}
