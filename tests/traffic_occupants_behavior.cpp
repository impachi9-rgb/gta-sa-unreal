#include "ExeTablesForTests.h"
#include "TrafficOccupants.h"

#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <map>

namespace {
int failures{};
unsigned operation{};
std::map<std::string, int> categories;
void Check(bool value, const char* message) {
    if (!value) ++categories[message];
    if (!value && failures++ < 30) std::cerr << operation << ": " << message << '\n';
}
int Int(std::istream& in) {
    int n{};
    in >> n;
    return n;
}
float Float(std::istream& in) {
    unsigned n{};
    in >> n;
    return std::bit_cast<float>(n);
}

sa::PopulationGroups Models() {
    std::vector<sa::PopulationModel> models;
    for (int i = 0; i < 600; ++i) {
        sa::PopulationModel m;
        m.id = i;
        m.name = "ped" + std::to_string(i);
        m.pedType = 4;
        m.loaded = true;
        m.hasRenderObject = true;
        m.carsCanDriveMask = 65535;
        if (i >= 280 && i <= 287) m.pedType = 6;
        if (i >= 274 && i <= 276) m.pedType = 18;
        if (i >= 277 && i <= 279) m.pedType = 19;
        if (i >= 100 && i <= 129) m.pedType = 7 + (i - 100) / 3;
        models.push_back(m);
    }
    sa::PopulationGroups groups;
    Check(groups.SetModels(models), "model metadata");
    std::string rows;
    for (int group = 0; group < 57; ++group) {
        for (int i = 0; i < 3; ++i) {
            const int id = group >= 42 && group < 52 ? 100 + 3 * (group - 42) + i : 150 + i;
            rows += "ped" + std::to_string(id) + " ";
        }
        rows += '\n';
    }
    Check(groups.LoadPedGroups(rows), "gang groups");
    return groups;
}
void Behavior() {
    auto groups = Models();
    sa::TheZones zones;
    sa::PopCycle cycle;
    sa::CrtRandom random;
    cycle.Update(zones, {}, random);
    sa::TrafficOccupants factory;
    sa::TrafficOccupantInputs in;
    for (int i = 0; i < 8; ++i)
        in.civilian.loadedPeds[i] = 150 + i;
    sa::TrafficCrew crew;
    groups.Model(150)->references = 12;
    for (int i = 151; i < 158; ++i)
        groups.Model(i)->loaded = false;
    Check(factory.ChooseCivilianOccupationForVehicle(in, crew, cycle, zones, groups) == 150,
          "fifth reference pass accepts any usage count");
    in.mustBeMale = true;
    groups.Model(150)->pedType = 5;
    Check(factory.ChooseCivilianOccupationForVehicle(in, crew, cycle, zones, groups) == 7,
          "male-only filter also applies under final pass");
    Check(sa::MaximumPassengers(492, 0, 4, false, {}) == 3, "four doors -> three passengers");
    Check(sa::AddInCarAnimation(true, false).id == 60 &&
              sa::AddInCarAnimation(false, true).id == 65,
          "driver and passenger use distinct sit clips");
    const auto pose = sa::PedPositionInCar({}, {0.5f, 1, 0}, {0.5f, -1, 0}, -1, 0);
    Check(pose.position.x == -0.5f && pose.position.y == 1, "driver seat mirrors x only");
    // The bike branch of SetPedPositionInCar: the driver's seat is not mirrored, passengers 0
    // and 2 sit at the back seat, passenger 1 at the back seat with -x; the lean frame carries them.
    Check(sa::AddInCarAnimation(true, false, 0, false, 7).group == 7 &&
              sa::AddInCarAnimation(false, false, 0, false, 7).id == 194,
          "bike riders take BIKE_RIDE of the ride group");
    sa::Matrix lean{};
    lean.position = {10.f, 20.f, 3.f};
    const auto rider = sa::PedPositionOnBike(lean, {0.25f, 0.5f, 0.75f}, {0.125f, -0.5f, 0.5f}, -1);
    Check(rider.position.x == 10.25f && rider.position.y == 20.5f && rider.position.z == 3.75f,
          "bike driver seat keeps x");
    const auto back0 = sa::PedPositionOnBike(lean, {0.25f, 0.5f, 0.75f}, {0.125f, -0.5f, 0.5f}, 0);
    const auto back1 = sa::PedPositionOnBike(lean, {0.25f, 0.5f, 0.75f}, {0.125f, -0.5f, 0.5f}, 1);
    Check(back0.position.x == 10.125f && back1.position.x == 9.875f && back1.position.y == 19.5f,
          "bike passengers at the back seat, passenger 1 mirrored");
    sa::Matrix rolled{};
    rolled.right = {1.f, 0.f, 0.f};
    rolled.forward = {0.f, 0.f, 1.f};
    rolled.up = {0.f, -1.f, 0.f};
    const auto turned = sa::PedPositionOnBike(rolled, {0.f, 1.f, 0.f}, {}, -1);
    Check(turned.position.z == 1.f && turned.up.y == -1.f, "bike seat follows the lean frame");
    in.vehicleModel = 492;
    in.mustBeMale = false;
    const auto before = groups.Model(150)->references;
    const auto made = factory.SetUpDriverAndPassengersForVehicle(in, cycle, zones, groups, random);
    Check(made.driver && groups.Model(made.driver->model)->references > 0,
          "crew owns model reference");
    factory.Release(made, groups);
    Check(groups.Model(150)->references == before, "release restores model references");
    in.tandemSeats = true;
    Check(factory.AddPedInCar(in, {}, -1, cycle, zones, groups, random).door == 11,
          "native tandem driver uses passenger door calculation with seat zero");
}
void CompareCrew(std::istream& row, const sa::TrafficCrew& crew) {
    for (int seat = -1; seat < 8; ++seat) {
        const auto& p = seat < 0 ? crew.driver : crew.passengers[seat];
        const int model = Int(row), kind = Int(row), arg = Int(row), creationType = Int(row);
        const int armed = Int(row), door = Int(row);
        if (p && p->model != model && failures < 8)
            std::cerr << "seat=" << seat << " actual=" << p->model << " expected=" << model << '\n';
        Check((p ? p->model : -1) == model, "native crew model");
        if (p && model >= 0) {
            Check(p->pedType == kind, "native crew type");
            Check(p->creationModel == arg && p->creationType == creationType,
                  "native factory arguments");
            Check(p->armed == bool(armed), "native gang weapon choice");
            Check(p->door == door, "native target door");
        }
    }
}
void Crew(std::istream& row, sa::TrafficOccupants& factory, sa::PopulationGroups& groups,
          const sa::PopCycle& cycle, const sa::TheZones& zones) {
    unsigned seed{};
    sa::TrafficOccupantInputs in;
    row >> seed >> in.vehicleModel >> in.vehicleClass >> in.maxPassengers >> in.rating >>
        in.minimumPassengers >> in.passengerLimit >> in.mustBeMale >> in.criminal >>
        in.currentLevel >> in.vanAnimationBlock;
    in.bus = in.vehicleModel == 431 || in.vehicleModel == 437;
    for (int i = 0; i < 8; ++i)
        in.civilian.loadedPeds[i] = 150 + i;
    factory.cabDriverIndex = 0;
    sa::CrtRandom random(seed);
    const auto crew = factory.SetUpDriverAndPassengersForVehicle(in, cycle, zones, groups, random);
    CompareCrew(row, crew);
    Check(factory.cabDriverIndex == Int(row), "native cab selector");
    Check(random.Next() == Int(row), "native crew random consumption");
    factory.Release(crew, groups);
}
void Choice(std::istream& row, const sa::TrafficOccupants& factory, sa::PopulationGroups& groups,
            const sa::PopCycle& cycle, sa::TheZones& zones) {
    sa::TrafficOccupantInputs in;
    int races{};
    row >> in.vehicleClass >> in.mustBeMale >> in.themeCheat >> in.zoneStreamingAllowed >> races;
    zones.GetZoneInfo(0)->raceFlags = std::uint8_t(races);
    sa::TrafficCrew crew;
    for (int i = 0; i < 4; ++i) {
        const int model = Int(row);
        if (model >= 0) {
            sa::InCarPed p;
            p.model = model;
            (i == 0 ? crew.driver : crew.passengers[i - 1]) = p;
        }
    }
    for (int i = 0; i < 8; ++i)
        in.civilian.loadedPeds[i] = 150 + i;
    Check(factory.ChooseCivilianOccupationForVehicle(in, crew, cycle, zones, groups) == Int(row),
          "native vehicle civilian selection");
}
void Geometry(std::istream& row) {
    const int seat = Int(row), anim = Int(row);
    sa::Matrix car;
    sa::Vector3* vectors[] = {&car.right, &car.forward, &car.up, &car.position};
    for (auto* v : vectors) {
        *v = {Float(row), Float(row), Float(row)};
        Float(row);
    }
    const sa::Vector3 front{Float(row), Float(row), Float(row)};
    const sa::Vector3 back{Float(row), Float(row), Float(row)};
    const auto pose = sa::PedPositionInCar(car, front, back, seat, anim);
    for (auto v : {pose.right, pose.forward, pose.up, pose.position}) {
        for (float actual : {v.x, v.y, v.z}) {
            const float expected = Float(row);
            Check(std::bit_cast<unsigned>(actual) == std::bit_cast<unsigned>(expected),
                  "native sitting matrix bits");
        }
        Float(row);
    }
}
void Oracle(const char* path) {
    auto groups = Models();
    sa::TheZones zones;
    sa::PopCycle cycle;
    sa::CrtRandom random;
    cycle.Update(zones, {}, random);
    sa::TrafficOccupants factory;
    std::ifstream file(path);
    Check(file.good(), "oracle fixture opens");
    std::string line;
    while (std::getline(file, line)) {
        ++operation;
        std::istringstream row(line);
        char tag{};
        row >> tag;
        if (tag == 'M') {
            auto* m = groups.Model(Int(row));
            int loaded{}, rw{}, state{};
            row >> m->pedType >> m->references >> loaded >> m->carsCanDriveMask >> rw >> state >>
                m->race;
            m->loaded = loaded != 0;
            m->hasRenderObject = rw != 0;
            m->streamingState = std::uint8_t(state);
        } else if (tag == 'R') {
            for (int i = 0; i < 600; ++i)
                groups.Model(i)->references = 0;
            zones.GetZoneInfo(0)->raceFlags = 15;
        } else if (tag == 'C') Choice(row, factory, groups, cycle, zones);
        else if (tag == 'S') Crew(row, factory, groups, cycle, zones);
        else if (tag == 'P') Geometry(row);
        else if (tag == 'D') {
            unsigned seed{};
            row >> seed;
            const int model = Int(row), level = Int(row), index = Int(row), count = Int(row);
            factory.cabDriverIndex = index;
            sa::CrtRandom rng(seed);
            const auto requests = factory.LoadSpecificDriverModelsForCar(model, level, groups, rng);
            Check(requests.size() == unsigned(count), "native specific driver requests");
            for (int i = 0; i < count; ++i)
                Check(i < int(requests.size()) && requests[i] == Int(row),
                      "native requested model");
            Check(factory.cabDriverIndex == Int(row) && rng.Next() == Int(row),
                  "native driver request RNG");
        } else if (tag == 'I') {
            const int driver = Int(row), low = Int(row), type = Int(row), sit = Int(row),
                      ride = Int(row);
            const auto a = sa::AddInCarAnimation(driver != 0, low != 0, type, sit != 0, ride);
            Check(a.group == Int(row) && a.id == Int(row), "native sitting animation");
        } else if (tag == 'N') {
            const int model = Int(row), type = Int(row), doors = Int(row), tandem = Int(row);
            const sa::Vector3 rear{Float(row), Float(row), Float(row)};
            Check(sa::MaximumPassengers(model, type, doors, tandem != 0, rear) == Int(row),
                  "native capacity");
        } else Check(false, "unknown oracle record");
        Check(!row.fail(), "fixture parses");
    }
    Check(operation > 20000, "full oracle exercised");
}
}
int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    Behavior();
    if (argc == 2) Oracle(argv[1]);
    std::cout << "Traffic occupants: " << failures << " failures\n";
    for (const auto& [message, count] : categories)
        std::cerr << message << ": " << count << '\n';
    return failures ? 1 : 0;
}
