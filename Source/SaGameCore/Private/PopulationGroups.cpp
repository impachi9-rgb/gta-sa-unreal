#include "PopulationGroups.h"
#include "PopulationText.h"
#include "ExeTablesInternal.h"
#include <algorithm>

namespace sa {
namespace {
// CPopulation::m_TranslationArray (0x8D2540): abstract ped group -> its LA, SF and LV group, 33
// rows of three int32, from the player's executable (ExeTables.h).
std::array<std::array<int, 3>, 33> Translation{}; // per-process: read once from the player's executable

template <std::size_t Capacity, std::size_t Count>
bool LoadGroups(std::string_view bytes, std::array<PopulationGroup<Capacity>, Count>& destination,
                const PopulationGroups& models, bool pedestrians, std::string* error) {
    auto parsed = destination;
    unsigned row = 0;
    while (!bytes.empty()) {
        auto tokens = population_text::Tokens(population_text::Line(bytes));
        if (tokens.empty()) continue;
        PopulationGroup<Capacity> group;
        group.models.fill(PopulationGroups::UnusedModel);
        // Native limit counts *tokens*, including unresolved names.
        for (unsigned i = 0; i < std::min(tokens.size(), Capacity); ++i) {
            const int id = models.FindModel(tokens[i]);
            if (id >= 0) group.models[group.count++] = static_cast<std::uint16_t>(id);
        }
        // Native ped loader advances after an unresolved non-comment row, cars do not.
        if (!pedestrians && group.count == 0) continue;
        if (row == Count) return population_text::Fail(error, "Too many population groups");
        parsed[row++] = group;
    }
    destination = parsed;
    if (error) error->clear();
    return true;
}
}

PopulationGroups::PopulationGroups() {
    for (auto& group : peds_)
        group.models.fill(UnusedModel);
    for (auto& group : cars_)
        group.models.fill(UnusedModel);
}

bool PopulationGroups::SetModels(std::span<const PopulationModel> models, std::string* error) {
    for (unsigned i = 0; i < models.size(); ++i) {
        if (models[i].id < 0 || models[i].id >= 32768 || models[i].id == UnusedModel ||
            models[i].race < 0 || models[i].race > 255 || models[i].frequency < 0 ||
            models[i].name.empty())
            return population_text::Fail(error, "Invalid population model");
        for (unsigned j = 0; j < i; ++j)
            if (models[j].id == models[i].id ||
                population_text::EqualName(models[j].name, models[i].name))
                return population_text::Fail(error, "Duplicate population model");
    }
    models_.assign(models.begin(), models.end());
    std::sort(models_.begin(), models_.end(),
              [](const auto& a, const auto& b) { return a.id < b.id; });
    if (error) error->clear();
    return true;
}

const PopulationModel* PopulationGroups::Model(int id) const {
    const auto found = std::lower_bound(models_.begin(), models_.end(), id,
                                        [](const auto& model, int key) { return model.id < key; });
    return found != models_.end() && found->id == id ? &*found : nullptr;
}
PopulationModel* PopulationGroups::Model(int id) {
    return const_cast<PopulationModel*>(static_cast<const PopulationGroups*>(this)->Model(id));
}
int PopulationGroups::FindModel(std::string_view name) const {
    for (const auto& model : models_)
        if (population_text::EqualName(model.name, name)) return model.id;
    return -1;
}
bool PopulationGroups::IsLoaded(int id) const {
    const auto* model = Model(id);
    return model && model->loaded;
}
bool PopulationGroups::LoadPedGroups(std::string_view bytes, std::string* error) {
    return LoadGroups(bytes, peds_, *this, true, error);
}
bool PopulationGroups::LoadCarGroups(std::string_view bytes, std::string* error) {
    return LoadGroups(bytes, cars_, *this, false, error);
}
const PopulationGroup<21>* PopulationGroups::PedGroup(unsigned index) const {
    return index < peds_.size() ? &peds_[index] : nullptr;
}
const PopulationGroup<23>* PopulationGroups::CarGroup(unsigned index) const {
    return index < cars_.size() ? &cars_[index] : nullptr;
}
int PopulationGroups::TranslatePedGroup(unsigned group, unsigned worldZone) {
    return group < Translation.size() && worldZone < 3 ? Translation[group][worldZone] : -1;
}
bool PopulationGroups::IsPedInGroup(int model, unsigned abstractGroup) const {
    if (abstractGroup >= Translation.size()) return false;
    for (const int index : Translation[abstractGroup]) {
        const auto& group = peds_[index];
        if (std::find(group.models.begin(), group.models.begin() + group.count, model) !=
            group.models.begin() + group.count)
            return true;
    }
    return false;
}
}

namespace sa::exe_tables {

bool LoadPopulationTranslation(ExeReader& reader) {
    std::array<std::array<int, 3>, 33> rows{};
    for (std::uint32_t group = 0; group < rows.size(); ++group) {
        for (std::uint32_t zone = 0; zone < 3; ++zone) {
            const std::int32_t value = reader.I32(0x8D2540 + 12 * group + 4 * zone);
            // an index into the ped groups of popcycle's peds.dat (57 of them)
            if (value < 0 || value >= 57) reader.Fail("ped group translation out of range");
            rows[group][zone] = value;
        }
    }
    if (!reader.Ok()) return false;
    Translation = rows;
    return true;
}

}
