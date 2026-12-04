#include "VehicleUpgrades.h"

#include <cstdlib>
#include <string>

// docs/notes/garages.ru.md, part "Мод-шопы".
namespace sa::upgrades {
namespace {

constexpr std::uint32_t kHydraulicInst = 0x20000;  // VEHICLE_HANDLING_HYDRAULIC_INST
constexpr std::uint32_t kNosInst = 0x80000;        // VEHICLE_HANDLING_NOS_INST
constexpr std::uint32_t kOffroad = 0x100000;       // VEHICLE_HANDLING_OFFROAD_ABILITY

struct Prefix {
    const char* text;
    std::uint16_t type;
};
constexpr Prefix kAttached[] = {{"bnt_", 0}, {"bntl_", 1}, {"bntr_", 2}, {"spl_", 6}, {"wg_l_", 8}, {"wg_r_", 9},
                                {"fbb_", 10}, {"bbb_", 11}, {"lgt_", 12}, {"rf_", 14}, {"nto_", 15},
                                {"hydralics", 16}, {"stereo", 17}};
constexpr Prefix kReplacing[] = {{"chss_", 1}, {"wheel_", 2}, {"exh_", 19}, {"fbmp_", 12}, {"rbmp_", 13},
                                 {"misc_a_", 20}, {"misc_b_", 21}, {"misc_c_", 22}};

bool StartsWith(std::string_view s, const char* prefix) { // strncmp(prefix, name, strlen(prefix)) == 0
    const std::string_view p(prefix);
    return s.substr(0, p.size()) == p;
}

// CFileLoader::LoadLine (0x536F80): control characters and commas become spaces, the leading
// spaces go.
std::string LoadLine(std::string_view raw) {
    std::string line(raw);
    for (char& c : line) {
        if (static_cast<unsigned char>(c) < ' ' || c == ',') c = ' ';
    }
    const auto first = line.find_first_not_of(' ');
    return first == std::string::npos ? std::string() : line.substr(first);
}

std::vector<std::string> Tokens(const std::string& line) { // strtok(" \t,")
    std::vector<std::string> out;
    std::string cur;
    for (char c : line) {
        if (c == ' ' || c == '\t' || c == ',') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

} // namespace

// CAutomobile::NitrousControl (0x6A3EA0) for an install (count > 0) and a removal (count < 0).
void NitrousControl(VehicleUpgradeState& v, std::int8_t count) {
    if (count > 0) {
        v.handlingFlags |= kNosInst;
        v.nitroValue = 1.0f;
        v.nitroBoosts = count;
    } else if (count < 0) {
        v.handlingFlags &= ~kNosInst;
        v.nitroValue = 1.0f;
        v.nitroBoosts = 0;
    }
}

namespace {

// CVehicle::SetVehicleUpgradeFlags (0x6D30E0): true when the upgrade needs no atomic.
bool SetVehicleUpgradeFlags(VehicleUpgradeState& v, std::int16_t model, std::uint16_t type, std::int32_t& removed,
                            const UpgradeModels& mi, const UpgradeEffects& fx) {
    if (type == 16) {
        if (v.handlingFlags & kHydraulicInst) removed = model;
        v.handlingFlags |= kHydraulicInst;
        return true;
    }
    if (type == 17) {
        if (v.radioType != 0 || v.upgradedStereo) {
            removed = model;
        } else if (v.bassSetting != 1) {
            if (v.bassSetting == 0) v.bassSetting = 1;
            else if (v.bassSetting == 2) v.bassSetting = 0;
            if (fx.setRadioBass) fx.setRadioBass(v.bassSetting);
            v.upgradedStereo = true;
        }
        return true;
    }
    if (type == 15 && v.vehicleType == 0) {
        std::int8_t count = 2;
        if (model == mi.nitroLarge) count = 5;
        else if (model == mi.nitroDouble) count = 10;
        if (v.handlingFlags & kNosInst) removed = mi.nitroSmall;
        NitrousControl(v, count);
        if (!v.hasNitroDummy) return true;
    }
    return false;
}

// CVehicle::ClearVehicleUpgradeFlags (0x6D3210).
bool ClearVehicleUpgradeFlags(VehicleUpgradeState& v, std::uint16_t type, const UpgradeEffects& fx) {
    if (type == 16) {
        if ((v.handlingFlags & kHydraulicInst) && fx.hydraulicsReset) fx.hydraulicsReset();
        v.handlingFlags &= ~kHydraulicInst;
        return true;
    }
    if (type == 17) {
        if (v.radioType == 0 && v.upgradedStereo) {
            if (v.bassSetting == 0) v.bassSetting = 2;
            else if (v.bassSetting == 1) v.bassSetting = 0;
            if (fx.setRadioBass) fx.setRadioBass(v.bassSetting);
            v.upgradedStereo = false;
        }
        return true;
    }
    if (type == 15 && v.vehicleType == 0) {
        NitrousControl(v, -1);
        if (!v.hasNitroDummy) return true;
    }
    return false;
}

void Attach(VehicleUpgradeState& v, std::int16_t model, std::uint16_t flags) {
    if (flags & kReplacement) v.replaced[TypeOf(flags)] = model;
    else v.attached[TypeOf(flags)] = model;
}

} // namespace

std::uint16_t SetupVehicleUpgradeFlags(std::string_view name, std::uint16_t flags) {
    if (flags & kIsUpgrade) {
        return flags;
    }
    flags &= 0xFF;
    for (const Prefix& p : kAttached) {
        if (StartsWith(name, p.text)) return static_cast<std::uint16_t>(flags | kIsUpgrade | (p.type << 10));
    }
    for (const Prefix& p : kReplacing) {
        if (StartsWith(name, p.text)) return static_cast<std::uint16_t>(flags | kIsUpgrade | kReplacement | (p.type << 10));
    }
    return flags;
}

std::int32_t ScriptModType(std::uint16_t flags, std::int32_t model) {
    const std::uint16_t t = TypeOf(flags);
    if (flags & kReplacement) {
        switch (t) {
        case 1: return 11;
        case 2: return 12;
        case 12: return 14;
        case 13: return 15;
        case 19: return 13;
        case 20: case 21: case 22: return 16;
        default: return model;
        }
    }
    switch (t) {
    case 0: return 0;
    case 1: case 2: return 1;
    case 6: return 2;
    case 8: case 9: return 3;
    case 10: return 4;
    case 11: return 5;
    case 12: return 6;
    case 14: return 7;
    case 15: return 8;
    case 16: return 9;
    case 17: return 10;
    default: return model;
    }
}

void CarMods::Load(std::string_view text, const std::function<std::int32_t(std::string_view)>& modelIndex,
                   const std::function<void(std::int32_t)>& setupFlags) {
    int section = 0;
    std::size_t at = 0;
    auto lookup = [&](const std::string& name) {
        const std::int32_t m = modelIndex ? modelIndex(name) : -1;
        if (m >= 0 && setupFlags) setupFlags(m);
        return m;
    };
    wheelCounts = {};
    while (at < text.size()) {
        const std::size_t end = text.find('\n', at);
        const std::string line = LoadLine(text.substr(at, end == std::string_view::npos ? std::string_view::npos : end - at));
        at = end == std::string_view::npos ? text.size() : end + 1;
        if (line.empty() || line[0] == '#') continue;
        if (section == 0) {
            if (line.compare(0, 4, "link") == 0) section = 1;
            else if (line.compare(0, 4, "mods") == 0) section = 2;
            else if (line.compare(0, 5, "wheel") == 0) section = 3;
            continue;
        }
        if (line.compare(0, 3, "end") == 0) section = 0;
        const auto t = Tokens(line);
        if (t.empty()) continue;
        if (section == 1) {
            const std::int32_t a = lookup(t[0]);
            const std::int32_t b = t.size() > 1 ? lookup(t[1]) : -1;
            if (links < 30) { // CLinkedUpgradeList::AddUpgradeLink (0x4C74B0) has no bound check
                linkA[static_cast<std::size_t>(links)] = static_cast<std::int16_t>(a);
                linkB[static_cast<std::size_t>(links)] = static_cast<std::int16_t>(b);
                ++links;
            }
        } else if (section == 2) {
            Vehicle v;
            v.model = modelIndex ? modelIndex(t[0]) : -1;
            v.upgrades.fill(-1);
            std::size_t n = 0;
            for (std::size_t i = 1; i < t.size() && n < 16; ++i) {
                v.upgrades[n++] = static_cast<std::int16_t>(lookup(t[i]));
            }
            v.upgrades[n] = static_cast<std::int16_t>(lookup("hydralics"));
            v.upgrades[n + 1] = static_cast<std::int16_t>(lookup("stereo"));
            if (v.model >= 0) vehicles.push_back(v);
        } else if (section == 3) {
            const long set = std::strtol(t[0].c_str(), nullptr, 10);
            for (std::size_t i = 1; i < t.size(); ++i) {
                const std::int32_t m = lookup(t[i]);
                if (set >= 0 && set < 4 && wheelCounts[static_cast<std::size_t>(set)] < 15) {
                    wheels[static_cast<std::size_t>(set)][static_cast<std::size_t>(wheelCounts[static_cast<std::size_t>(set)]++)] =
                        static_cast<std::int16_t>(m);
                }
            }
        }
    }
}

std::int16_t CarMods::FindOtherUpgrade(std::int16_t model) const {
    for (std::int32_t i = links; i-- > 0;) {
        if (linkA[static_cast<std::size_t>(i)] == model) return linkB[static_cast<std::size_t>(i)];
        if (linkB[static_cast<std::size_t>(i)] == model) return linkA[static_cast<std::size_t>(i)];
    }
    return -1;
}

const std::array<std::int16_t, 18>* CarMods::AvailableFor(std::int32_t vehicleModel) const {
    for (const Vehicle& v : vehicles) {
        if (v.model == vehicleModel) return &v.upgrades;
    }
    return nullptr;
}

std::int16_t CarMods::NumWheelUpgrades(std::int32_t set) const { return wheelCounts[static_cast<std::size_t>(set)]; }

std::int16_t CarMods::WheelUpgrade(std::int32_t set, std::int32_t i) const {
    return wheels[static_cast<std::size_t>(set)][static_cast<std::size_t>(i)];
}

std::int16_t CurrentUpgrade(const VehicleUpgradeState& v, std::uint16_t flags) {
    return (flags & kReplacement) ? v.replaced[TypeOf(flags)] : v.attached[TypeOf(flags)];
}

std::int32_t AddVehicleUpgrade(VehicleUpgradeState& v, std::int16_t model,
                               const std::function<std::uint16_t(std::int32_t)>& modelFlags, const CarMods& mods,
                               const UpgradeModels& mi, const UpgradeEffects& fx) {
    const std::uint16_t flags = modelFlags(model);
    const std::uint16_t t = TypeOf(flags);
    std::int32_t removed = -1;
    if (!SetVehicleUpgradeFlags(v, model, t, removed, mi, fx)) {
        const std::int16_t other = mods.FindOtherUpgrade(model);
        if (!(flags & kReplacement)) {
            removed = v.attached[t];
            v.attached[t] = model;
        } else {
            removed = v.replaced[t];
            v.replaced[t] = model;
            if (t == 2) {
                // The wheels: the model's wheel scale and the other three wheel frames.
                v.wheelScale = v.modelWheelScale;
                v.replaced[5] = model;
                v.replaced[4] = model;
                v.replaced[7] = model;
                if (v.subclass == 0) {
                    if (model == mi.offroadWheel) v.handlingFlags |= kOffroad;
                    else if (!(v.modelHandlingFlags & kOffroad)) v.handlingFlags &= ~kOffroad;
                }
            }
        }
        if (other != -1) Attach(v, other, modelFlags(other));
    }
    // The first slot holding the replaced upgrade or empty takes the new one; other slots
    // holding the replaced upgrade are emptied.
    std::int32_t pending = model;
    for (std::int16_t& slot : v.upgrades) {
        if (slot == removed) {
            slot = -1;
            slot = static_cast<std::int16_t>(pending);
            pending = -1;
        } else if (slot == -1) {
            slot = static_cast<std::int16_t>(pending);
            pending = -1;
        }
    }
    return removed;
}

void RemoveVehicleUpgrade(VehicleUpgradeState& v, std::int16_t model,
                          const std::function<std::uint16_t(std::int32_t)>& modelFlags, const CarMods& mods,
                          const UpgradeEffects& fx) {
    const std::uint16_t flags = modelFlags(model);
    const std::uint16_t t = TypeOf(flags);
    if (ClearVehicleUpgradeFlags(v, t, fx)) {
        return; // the executable leaves m_anUpgrades as it is then
    }
    const std::int16_t other = mods.FindOtherUpgrade(model);
    if (!(flags & kReplacement)) {
        v.attached[t] = -1;
    } else {
        v.replaced[t] = -1;
        if (t == 2) {
            v.wheelScale = 1.0f;
            v.replaced[5] = -1;
            v.replaced[4] = -1;
            v.replaced[7] = -1;
        }
    }
    if (other != -1) {
        const std::uint16_t of = modelFlags(other);
        if (of & kReplacement) v.replaced[TypeOf(of)] = -1;
        else v.attached[TypeOf(of)] = -1;
    }
    for (std::int16_t& slot : v.upgrades) {
        if (slot == model) slot = -1;
    }
}

std::int16_t GetUpgrade(const VehicleUpgradeState& v, std::int32_t posn, const UpgradeModels& mi) {
    if (posn >= 0 && posn < static_cast<std::int32_t>(v.attached.size()) && v.attached[static_cast<std::size_t>(posn)] != -1) {
        return v.attached[static_cast<std::size_t>(posn)];
    }
    switch (posn) {
    case 16: return (v.handlingFlags & kHydraulicInst) ? mi.hydraulics : std::int16_t{-1};
    case 17: return v.upgradedStereo ? mi.stereo : std::int16_t{-1};
    case 15: return (v.handlingFlags & kNosInst) ? mi.nitroSmall : std::int16_t{-1};
    default: return -1;
    }
}

std::int16_t GetReplacementUpgrade(const VehicleUpgradeState& v, std::int32_t node) {
    if (node < 0 || node >= static_cast<std::int32_t>(v.replaced.size())) return -1;
    return v.replaced[static_cast<std::size_t>(node)];
}

std::int32_t CurrentCarMod(const VehicleUpgradeState& v, std::int32_t slot, const UpgradeModels& mi) {
    std::int32_t model = -1;
    switch (slot) {
    case 0: model = GetUpgrade(v, 0, mi); break;
    case 1:
        model = GetUpgrade(v, 1, mi);
        if (model == -1) model = GetUpgrade(v, 2, mi);
        break;
    case 2: model = GetUpgrade(v, 6, mi); break;
    case 3:
        model = GetUpgrade(v, 8, mi);
        if (model == -1) model = GetUpgrade(v, 9, mi);
        break;
    case 4: model = GetUpgrade(v, 10, mi); break;
    case 5: model = GetUpgrade(v, 11, mi); break;
    case 6: model = GetUpgrade(v, 12, mi); break;
    case 7: model = GetUpgrade(v, 14, mi); break;
    case 8: model = GetUpgrade(v, 15, mi); break;
    case 9: model = GetUpgrade(v, 16, mi); break;
    case 10: model = GetUpgrade(v, 17, mi); break;
    case 11: break; // VEHICLE_REPLACEMENT_CHASSIS
    case 12: model = GetReplacementUpgrade(v, 2); break;
    case 13: model = GetReplacementUpgrade(v, 19); break;
    case 14: model = GetReplacementUpgrade(v, 12); break;
    case 15: model = GetReplacementUpgrade(v, 13); break;
    case 16: model = GetReplacementUpgrade(v, 20); break;
    default: break;
    }
    return model;
}

void SetupUpgradesAfterLoad(VehicleUpgradeState& v, const std::function<std::uint16_t(std::int32_t)>& modelFlags,
                            const CarMods& mods, const UpgradeModels& mi, const UpgradeEffects& fx) {
    for (std::size_t i = 0; i < v.upgrades.size(); ++i) {
        const std::int16_t upgrade = v.upgrades[i];
        if (upgrade != -1) {
            v.upgrades[i] = -1;
            AddVehicleUpgrade(v, upgrade, modelFlags, mods, mi, fx);
        }
    }
}

StoredVehicleMods StoreVehicleMods(const VehicleUpgradeState& v) {
    StoredVehicleMods stored;
    stored.upgrades = v.upgrades;
    return stored;
}

void RestoreVehicleMods(VehicleUpgradeState& v, const StoredVehicleMods& stored,
                        const std::function<std::uint16_t(std::int32_t)>& modelFlags, const CarMods& mods,
                        const UpgradeModels& mi, const UpgradeEffects& fx) {
    for (std::size_t i = 0; i < v.upgrades.size(); ++i) {
        if (v.upgrades[i] != -1) {
            RemoveVehicleUpgrade(v, v.upgrades[i], modelFlags, mods, fx);
        }
        v.upgrades[i] = stored.upgrades[i];
    }
    SetupUpgradesAfterLoad(v, modelFlags, mods, mi, fx);
}

std::int32_t BuyCarModRepairNode(std::uint16_t flags, std::int32_t parentCompId) {
    return (flags & kReplacement) ? TypeOf(flags) : parentCompId;
}

} // namespace sa::upgrades
