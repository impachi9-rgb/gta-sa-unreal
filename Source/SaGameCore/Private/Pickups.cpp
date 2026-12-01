// CPickups / CPickup from the gta_sa.exe 1.0 US disassembly; gta-reversed is the map of names.
// The x87 runs at precision control 24, so each float operation here is one rounding to float;
// the places where the executable keeps an exact integer on the stack are computed exactly.
#include "Pickups.h"

#include "CollisionTests.h"

#include <cmath>
#include <cstring>

namespace sa {
namespace {

constexpr std::uint16_t kAmmoForWeaponOnStreet[47] = {
    0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 8, 8, 8, 8, 4, 4, 30, 10, 10, 15, 10, 10, 60, 60, 80, 80,
    60, 20, 10, 4, 3, 100, 500, 5, 1, 500, 500, 36, 0, 0, 1};

// _ftol (0x821B40) of a value on the x87 stack: truncation to 64 bits; out of range is the
// indefinite integer, whose low bits are zero.
std::int64_t Ftol(double value) {
    if (!(value > -9.2e18 && value < 9.2e18)) { return 0; }
    return static_cast<std::int64_t>(value);
}

// An exact non-negative integer on the x87 stack times a float constant, rounded once to 24 bits.
float MulExact(std::uint64_t value, float constant) {
    int exponent = 0;
    const float mantissa = std::frexp(constant, &exponent); // constant = mantissa * 2^exponent
    const auto scaled = static_cast<std::uint64_t>(std::ldexp(mantissa, 24)); // 24-bit integer
    // value < 2^32 and scaled < 2^24: the product fits 56 bits and converts with one rounding.
    return std::ldexp(static_cast<float>(value * scaled), exponent - 24);
}

// CWeapon::CanBeUsedFor2Player (0x73B240).
bool CanBeUsedFor2Player(std::int32_t type) {
    return type != weapon::Chainsaw && type != weapon::SniperRifle && type != weapon::RLauncher &&
           type != weapon::Parachute;
}

// The slots whose weapons a pickup of another weapon of the slot replaces (0x454920).
bool IsExchangeableSlot(std::int32_t slot) { return slot == 3 || slot == 4 || slot == 5; }

const WeaponInfo* Info(const WeaponInfoTable& table, std::int32_t type) { return table.Get(type, 1); }

std::int32_t SlotOf(const WeaponInfoTable& table, std::int32_t type) {
    const WeaponInfo* info = Info(table, type);
    return info ? info->slot : -1;
}

// movsx of a model against movzx of a ModelIndices word.
bool Wide(std::int16_t model, std::uint16_t index) { return static_cast<std::int32_t>(model) == index; }

void Push(std::vector<PickupEvent>& events, PickupEventKind kind, std::int32_t a = 0, std::int32_t b = 0,
          const char* text = nullptr, Vector3 position = {}) {
    events.push_back(PickupEvent{kind, a, b, position, text});
}

void Audio(std::vector<PickupEvent>& events, std::int32_t event) { Push(events, PickupEventKind::Audio, event); }

// |player.z - object.z| < 2 and the squared 2D distance below 1.8 (0x45768E, 0x457810).
bool Near(const Vector3& player, const Vector3& object) {
    float dz = player.z - object.z;
    if (dz < 0.0f) { dz = -dz; }
    if (!(dz < 2.0f)) { return false; }
    const float dy = player.y - object.y;
    const float dx = player.x - object.x;
    return dy * dy + dx * dx < 1.8f;
}

// ModifyStringLabelForControlSetting (0x454B70) for the property labels.
const char* ControlLabel(const char* label, std::uint16_t padMode) {
    if (std::strcmp(label, "PROP_3") == 0) {
        return padMode <= 1 ? "PROP_L" : padMode == 2 ? "PROP_T" : padMode == 3 ? "PROP_C" : label;
    }
    if (std::strcmp(label, "PROP_4") == 0) {
        return padMode <= 1 ? "PROP_L" : padMode == 2 ? "PROP_T" : padMode == 3 ? "PROP_C" : label;
    }
    return label; // "FESZ_CA" has no '_' before its last letter
}

}

Vector3 Pickup::Position() const {
    return {static_cast<float>(pos[0]) * 0.125f, static_cast<float>(pos[1]) * 0.125f,
            static_cast<float>(pos[2]) * 0.125f};
}

// 0x454960: FLD the argument, FMUL 8.0 (0x859000), _ftol, and the word of EAX into the
// CompressedVector. Times 8 is exact on the x87, so the float product loses nothing.
void Pickup::SetPosn(float x, float y, float z) {
    pos[0] = static_cast<std::int16_t>(Ftol(static_cast<double>(x) * 8.0));
    pos[1] = static_cast<std::int16_t>(Ftol(static_cast<double>(y) * 8.0));
    pos[2] = static_cast<std::int16_t>(Ftol(static_cast<double>(z) * 8.0));
}

std::uint16_t Pickups::AmmoForWeaponOnStreet(std::int32_t weaponType) {
    return weaponType >= 0 && weaponType < 47 ? kAmmoForWeaponOnStreet[weaponType] : 0;
}

std::uint8_t Pickups::FindTextIndexForString(const char* message) {
    if (!message) { return 0; }
    const auto equal = [](const char* a, const char* b) {
        for (;; ++a, ++b) {
            const char x = *a >= 'A' && *a <= 'Z' ? static_cast<char>(*a + 32) : *a;
            const char y = *b >= 'A' && *b <= 'Z' ? static_cast<char>(*b + 32) : *b;
            if (x != y) { return false; }
            if (!x) { return true; }
        }
    };
    if (equal("PROP_3", message)) { return 1; }
    return equal("PROP_4", message) ? 2 : 0;
}

const char* Pickups::FindStringForTextIndex(std::int32_t index) {
    return index == 1 ? "PROP_3" : index == 2 ? "PROP_4" : "FESZ_CA";
}

void Pickups::Init() {
    for (int i = 0; i < kCount; ++i) {
        pickups[i].type = pickup_type::None;
        pickups[i].referenceIndex = 1;
        objects[i].present = false;
    }
    collected.fill(0);
    collectedIndex = 0;
    displayHelpMessage = 10;
}

void Pickups::ReInit(std::vector<PickupEvent>& events) {
    for (int i = 0; i < kCount; ++i) {
        if (pickups[i].type != pickup_type::None) { Remove(i, events); }
    }
    Init();
}

std::int32_t Pickups::ActualIndex(const std::array<Pickup, kCount>& pool, std::int32_t handle) {
    if (handle == -1) { return -1; }
    const std::int32_t index = handle & 0xFFFF;
    // The executable reads the reference index of any 16-bit index; past the pool that is
    // memory after it. Here such a handle is not a pickup.
    if (index >= kCount) { return -1; }
    return static_cast<std::uint16_t>(static_cast<std::uint32_t>(handle) >> 16) == pool[index].referenceIndex ? index : -1;
}

std::int32_t Pickups::UniqueIndex(int index) const {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(pickups[index].referenceIndex) << 16 |
                                     static_cast<std::uint32_t>(index));
}

void Pickups::AddToCollectedPickupsArray(int index) {
    collected[collectedIndex] = UniqueIndex(index);
    collectedIndex = static_cast<std::uint16_t>(collectedIndex + 1);
    if (collectedIndex >= kCollectedCount) { collectedIndex = 0; }
}

bool Pickups::IsPickUpPickedUp(std::int32_t handle) {
    for (std::int32_t& entry : collected) {
        if (entry == handle) {
            entry = 0;
            return true;
        }
    }
    return false;
}

void Pickups::Remove(int index, std::vector<PickupEvent>& events) {
    Push(events, PickupEventKind::ClearBlip, UniqueIndex(index));
    objects[index].present = false;
    pickups[index].type = pickup_type::None;
    pickups[index].flags |= pickup_flag::Disabled;
}

void Pickups::RemovePickUp(std::int32_t handle, std::vector<PickupEvent>& events) {
    const std::int32_t index = GetActualPickupIndex(handle);
    if (index != -1) { Remove(index, events); }
}

void Pickups::RemoveMissionPickUps(std::vector<PickupEvent>& events) {
    for (int i = 0; i < kCount; ++i) {
        if (pickups[i].type == pickup_type::OnceForMission) { Remove(i, events); }
    }
}

void Pickups::RemovePickUpsInArea(float minX, float maxX, float minY, float maxY, float minZ, float maxZ,
                                  std::vector<PickupEvent>& events) {
    for (int i = 0; i < kCount; ++i) {
        if (pickups[i].type == pickup_type::None) { continue; }
        const Vector3 at = pickups[i].Position();
        if (at.x >= minX && at.x <= maxX && at.y >= minY && at.y <= maxY && at.z >= minZ && at.z <= maxZ) {
            Remove(i, events);
        }
    }
}

namespace {

// sqrt((dz*dz + dy*dy) + dx*dx) of pickup position minus centre.
float Distance(const Vector3& at, const Vector3& centre) {
    const float dx = at.x - centre.x;
    const float dy = at.y - centre.y;
    const float dz = at.z - centre.z;
    return std::sqrt(dz * dz + dy * dy + dx * dx);
}

}

void Pickups::RemoveUnnecessaryPickups(const Vector3& centre, float radius, std::vector<PickupEvent>& events) {
    for (int i = 0; i < kCount; ++i) {
        const std::uint8_t type = pickups[i].type;
        if (type != pickup_type::OnceTimeout && type != pickup_type::Money) { continue; }
        if (Distance(pickups[i].Position(), centre) < radius) { Remove(i, events); }
    }
}

void Pickups::RemovePickupObjects() {
    for (int i = 0; i < kCount; ++i) {
        if (pickups[i].type != pickup_type::None && objects[i].present) {
            objects[i].present = false;
            pickups[i].flags &= static_cast<std::uint8_t>(~pickup_flag::Visible);
        }
    }
}

// 0x454CF0: with an object, CWorld::Remove (0x563280), its deleting destructor and a null
// pointer; unlike RemovePickupObjects the pickup's Visible flag is left as it was.
bool Pickups::GetRidOfObjects(int index) {
    if (!objects[index].present) { return false; }
    objects[index].present = false;
    return true;
}

// 0x4588B0, a JMP to its body at 0x1562550: CColLine(start, end) (0x40EF50) against a 4 m
// CColSphere at the object's position (TestLineSphere 0x417470); on a hit the mine explosion of
// CPickup::Update and CPickup::Remove (0x4556C0). The explosion's last two arguments come out of
// the copy protection: camera shake -1.0 from the ADC at 0x15625E8, "not invisible" from its
// helper called at 0x15625DC.
bool Pickups::ProcessGunShot(int index, const Vector3& start, const Vector3& end,
                             std::vector<PickupEvent>& events) {
    if (!objects[index].present) { return false; }
    ColSphere sphere{};
    sphere.centre = objects[index].position;
    sphere.radius = 4.0f;
    if (!TestLineSphere({start, end}, sphere)) { return false; }
    Push(events, PickupEventKind::Explosion, 0, 0, nullptr, objects[index].position);
    Remove(index, events);
    return true;
}

bool Pickups::TestForPickupsInBubble(const Vector3& centre, float radius) const {
    // Free slots are tested too, as in the executable.
    for (const Pickup& pickup : pickups) {
        if (Distance(pickup.Position(), centre) < radius) { return true; }
    }
    return false;
}

// 0x458A80. The x87 runs at precision control 24 (FSIN excepted): every step is a float.
Vector3 Pickups::CreatePickupCoorsCloseToCoors(const Vector3& near, const Vector3& playerCoors,
                                               PickupWorld& world) const {
    constexpr float kStep = 0.0245436933f; // 2 pi / 256, 0x3CC90FDB (0x859BBC)
    for (std::int32_t attempt = 0; attempt < 32; ++attempt) {
        // One rand for both: sin for x, cos for y, 1.5 m (0x858CE8).
        const float angle = static_cast<float>(world.Rand() & 0xFF) * kStep;
        const float x = static_cast<float>(std::sin(static_cast<double>(angle)) * 1.5) + near.x;
        const float y = static_cast<float>(std::cos(static_cast<double>(angle)) * 1.5) + near.y;
        float ground = 0.0f;
        const bool found = world.GroundZ(x, y, near.z, ground);
        const float z = ground + 0.5f; // 0x858B8C
        if (!found) { continue; }
        // The line from 0.4 m beyond the spot, seen from near raised by 0.3 (0x858C24 / 0x858EE8).
        const Vector3 origin{near.x, near.y, near.z + 0.3f};
        const float dx = x - origin.x;
        const float dy = y - origin.y;
        const float dz = z - origin.z;
        const float length = std::sqrt(dz * dz + dy * dy + dx * dx);
        const float scale = (length + 0.4f) / length;
        const Vector3 beyond{dx * scale + origin.x, dy * scale + origin.y, dz * scale + origin.z};
        // Not within 2 m (0x858CA0) of the player, and no pickup within 1.3 m: for the first 17
        // tries only; after them any spot with a clear line will do.
        const float px = x - playerCoors.x;
        const float py = y - playerCoors.y;
        const bool farFromPlayer = std::sqrt(px * px + py * py) > 2.0f;
        if (attempt <= 16) {
            if (!farFromPlayer) { continue; }
            if (TestForPickupsInBubble({x, y, z}, 1.3f)) { continue; }
        }
        const bool early = attempt < 16;
        if (!world.LineOfSightClear(beyond, origin, early, early)) { continue; }
        if (attempt <= 16 && world.SphereTouchesVehicle({x, y, z}, 1.2f)) { continue; }
        return {x, y, z};
    }
    return {near.x, near.y, near.z + 0.4f};
}

bool Pickups::TryToMergeWeaponType(const WeaponInfoTable& table, const Vector3& centre, std::int32_t weaponType,
                                   std::uint8_t type, std::uint32_t ammo) {
    const WeaponInfo* info = Info(table, weaponType);
    const std::int32_t model = info ? info->modelId1 : -1;
    for (Pickup& pickup : pickups) {
        if (pickup.type != type || static_cast<std::int32_t>(static_cast<std::uint16_t>(pickup.model)) != model) {
            continue;
        }
        if (Distance(pickup.Position(), centre) < 5.5f) {
            pickup.ammo += ammo;
            return true;
        }
    }
    return false;
}

void Pickups::PassTime(std::uint32_t milliseconds) {
    for (Pickup& pickup : pickups) {
        if (pickup.type == pickup_type::None || pickup.type == pickup_type::AssetRevenue) { continue; }
        pickup.regenerationTime = pickup.regenerationTime > milliseconds ? pickup.regenerationTime - milliseconds : 0;
    }
}

void Pickups::UpdateMoneyPerDay(std::int32_t handle, std::uint16_t money) {
    const std::int32_t index = GetActualPickupIndex(handle);
    if (index != -1) { pickups[index].moneyPerDay = money; }
}

std::int32_t Pickups::WeaponForModel(const WeaponInfoTable& table, std::int32_t model) const {
    if (model == models.bodyArmour) { return weapon::Armour; }
    if (model == models.health) { return weapon::LastWeapon; }
    if (model == models.adrenaline) { return weapon::Armour; }
    if (model == PickupModels::kJetpack) { return weapon::LastWeapon; }
    if (model == -1) { return weapon::Unarmed; }
    // A weapon model info's m_weaponInfo; any other model (and an id outside the model table,
    // which the executable reads anyway) is unarmed.
    const auto found = table.ModelWeapons().find(model);
    return found != table.ModelWeapons().end() ? found->second : weapon::Unarmed;
}

bool Pickups::IsVisible(const Pickup& pickup, const PickupFrame& frame) const {
    const float x = static_cast<float>(pickup.pos[0]) * 0.125f;
    const float y = static_cast<float>(pickup.pos[1]) * 0.125f;
    const float dx = frame.cameraPosition.x - x;
    const float dy = frame.cameraPosition.y - y;
    return std::sqrt(dy * dy + dx * dx) < 100.0f;
}

bool Pickups::PickUpShouldBeInvisible(const WeaponInfoTable& table, const Pickup& pickup,
                                      const PickupFrame& frame) const {
    const auto model = static_cast<std::uint16_t>(pickup.model);
    if (frame.cutsceneRunning) { return true; }
    if (model == models.killFrenzy && (frame.onMission || frame.frenzyOnGoing || !frame.killFrenzyAllowed)) {
        return true;
    }
    if (pickup.type == pickup_type::TwoPlayer && frame.secondPlayer) { return true; }
    if (model == models.twoPlayerKillFrenzy && frame.germanGame) {
        const Vector3 at = pickup.Position();
        {
            const float dx = at.x - 1479.0f;
            const float dy = at.y - -1658.0f;
            if (std::sqrt(dy * dy + dx * dx) < 10.0f) { return true; }
        }
        {
            const float dx = at.x - 2511.0f;
            const float dy = at.y - 1208.0f;
            if (std::sqrt(dy * dy + dx * dx) < 10.0f) { return true; }
        }
    }
    if (frame.widescreen && pickup.type != pickup_type::AssetRevenue && model != PickupModels::kFireExtinguisher) {
        return true;
    }
    if (frame.coopGame && !CanBeUsedFor2Player(WeaponForModel(table, model))) { return true; }
    return false;
}

void Pickups::GiveUsAPickUpObject(int index, const WeaponInfoTable& table, const PickupFrame& frame,
                                  PickupWorld& world) {
    const Pickup& pickup = pickups[index];
    PickupObject& object = objects[index];
    object.present = false;
    if (frame.cutsceneLoaded || !world.CanCreateObject()) { return; }
    object = PickupObject{};
    object.present = true;
    object.model = pickup.model;
    object.position = pickup.Position();
    object.underwater = Wide(object.model, models.oyster);
    object.objectFlags = pickup_object_flag::IsPickup | (pickup.flags & pickup_flag::Empty);
    if (PickUpShouldBeInvisible(table, pickup, frame)) { object.objectFlags |= pickup_object_flag::DoNotRender; }
    const auto model = static_cast<std::uint16_t>(pickup.model);
    object.bonusValue = model == models.bonus || model == models.clothes ? static_cast<std::uint8_t>(pickup.ammo) : 0;
    if (pickup.type == pickup_type::InShopOutOfStock) {
        object.objectFlags |= pickup_object_flag::InShopOutOfStock;
        object.scorched = true;
    } else if (pickup.type == pickup_type::PropertyForSale) {
        object.objectFlags |= pickup_object_flag::PropertyForSale;
        object.costValue = static_cast<std::uint16_t>(static_cast<std::int32_t>(pickup.ammo) / 5);
    }
}

std::int32_t Pickups::GenerateNewOne(const WeaponInfoTable& table, const PickupFrame& frame, PickupWorld& world,
                                     Vector3 coors, std::uint32_t model, std::uint8_t type, std::uint32_t ammo,
                                     std::uint32_t moneyPerDay, bool empty, const char* message) {
    int slot = -1;
    // Floating packages, nautical mines and empty pickups take the last free slot.
    if (type == pickup_type::FloatingPackage || type == pickup_type::NauticalMineInactive || empty) {
        for (int i = kCount - 1; i >= 0; --i) {
            if (pickups[i].type == pickup_type::None) {
                slot = i;
                break;
            }
        }
    }
    if (slot < 0) {
        for (int i = 0; i < kCount; ++i) {
            if (pickups[i].type == pickup_type::None) {
                slot = i;
                break;
            }
        }
    }
    if (slot < 0) {
        // A full pool gives up its first money pickup, else its first timed-out one.
        for (int i = 0; i < kCount && slot < 0; ++i) {
            if (pickups[i].type == pickup_type::Money) { slot = i; }
        }
        for (int i = 0; i < kCount && slot < 0; ++i) {
            if (pickups[i].type == pickup_type::OnceTimeout || pickups[i].type == pickup_type::OnceTimeoutSlow) {
                slot = i;
            }
        }
        if (slot < 0) { return -1; }
        objects[slot].present = false;
    }

    Pickup& pickup = pickups[slot];
    const std::uint32_t now = frame.timeInMilliseconds;
    pickup.ammo = ammo;
    pickup.moneyPerDay = static_cast<std::uint16_t>(moneyPerDay);
    pickup.flags = static_cast<std::uint8_t>((pickup.flags & 0xF8) | (empty ? pickup_flag::Empty : 0));
    pickup.type = type;
    pickup.revenueValue = 0.0f;
    pickup.regenerationTime = now;
    switch (type) {
    case pickup_type::OnceTimeout: pickup.regenerationTime = now + 20000; break;
    case pickup_type::OnceTimeoutSlow: pickup.regenerationTime = now + 120000; break;
    case pickup_type::Money: pickup.regenerationTime = now + 30000; break;
    case pickup_type::MineInactive:
    case pickup_type::MineArmed:
        pickup.type = pickup_type::MineInactive;
        pickup.regenerationTime = now + 1500;
        break;
    case pickup_type::NauticalMineInactive:
    case pickup_type::NauticalMineArmed:
        pickup.type = pickup_type::NauticalMineInactive;
        pickup.regenerationTime = now + 1500;
        break;
    default: break;
    }
    pickup.model = static_cast<std::int16_t>(model);
    pickup.flags = static_cast<std::uint8_t>((pickup.flags & ~pickup_flag::TextIndexMask) |
        ((FindTextIndexForString(message) << pickup_flag::TextIndexShift) & pickup_flag::TextIndexMask));
    pickup.SetPosn(coors.x, coors.y, coors.z);
    const bool visible = IsVisible(pickup, frame);
    pickup.flags = static_cast<std::uint8_t>((pickup.flags & ~pickup_flag::Visible) | (visible ? pickup_flag::Visible : 0));
    objects[slot].present = false;
    if (visible) { GiveUsAPickUpObject(slot, table, frame, world); }
    pickup.referenceIndex = pickup.referenceIndex < 0xFFFE ? static_cast<std::uint16_t>(pickup.referenceIndex + 1) : 1;
    return UniqueIndex(slot);
}

std::int32_t Pickups::GenerateNewOneWeaponType(const WeaponInfoTable& table, const PickupFrame& frame,
                                               PickupWorld& world, Vector3 coors, std::int32_t weaponType,
                                               std::uint8_t type, std::uint32_t ammo, bool empty,
                                               const char* message) {
    const WeaponInfo* info = Info(table, weaponType);
    return GenerateNewOne(table, frame, world, coors, static_cast<std::uint32_t>(info ? info->modelId1 : -1), type, ammo,
                          0, empty, message);
}

void Pickups::CreateSomeMoney(const WeaponInfoTable& table, const PickupFrame& frame, PickupWorld& world,
                              Vector3 coors, std::int32_t amount) {
    std::int32_t wads = amount / 20 + 1;
    if (wads >= 7) { wads = 7; }
    if (wads <= 0) { return; } // the executable divides first; a zero count is not reached with money
    const std::int32_t perWad = amount / wads;
    constexpr float kStep = 0.0245436933f; // 2 pi / 256, 0x3CC90FDB (0x859BBC)
    for (std::int32_t i = 0; i < wads; ++i) {
        const float angleX = static_cast<float>(world.Rand() & 0xFF) * kStep;
        coors.x = static_cast<float>(std::sin(static_cast<double>(angleX)) * 1.5) + coors.x;
        const float angleY = static_cast<float>(world.Rand() & 0xFF) * kStep;
        coors.y = static_cast<float>(std::cos(static_cast<double>(angleY)) * 1.5) + coors.y;
        float ground = 0.0f;
        const bool found = world.GroundZ(coors.x, coors.y, coors.z, ground);
        coors.z = ground + 0.5f;
        if (found) {
            GenerateNewOne(table, frame, world, coors, models.money, pickup_type::Money,
                           static_cast<std::uint32_t>(perWad + (world.Rand() & 3)));
        }
    }
}

bool DoesPlayerWantNewWeapon(const WeaponInfoTable& table, const PickupPlayer& player, std::int32_t type,
                             bool onlyIfSlotIsEmpty) {
    const std::int32_t slot = SlotOf(table, type);
    if (slot < 0 || slot >= PedWeapons::kSlotCount) { return true; } // the executable reads outside m_aWeapons
    const std::int32_t current = player.weapons->slots[slot].type;
    if (current == type || current == weapon::Unarmed) { return true; }
    if (onlyIfSlotIsEmpty) { return false; }
    // The jet pack branch (0x609763) compares a weapon flag with itself and changes nothing.
    if ((player.pedState == 16 || player.pedState == 22) && slot == player.weapons->activeSlot) { return false; }
    return true;
}

void GrantAmmo(const WeaponInfoTable& table, PedWeapons& weapons, std::int32_t type, std::uint32_t ammo) {
    const std::int32_t slot = SlotOf(table, type);
    if (slot < 0 || slot >= PedWeapons::kSlotCount) { return; }
    Weapon& weapon = weapons.slots[slot];
    const auto total = static_cast<std::int32_t>(weapon.totalAmmo + ammo);
    const std::int32_t clamped = total < 99999 ? total : 99999;
    weapon.totalAmmo = static_cast<std::uint32_t>(clamped);
    if (weapon.state == WeaponState::OutOfAmmo && clamped > 0) { weapon.state = WeaponState::Ready; }
}

void ProcessDelayedWeapon(const WeaponInfoTable& table, PickupPlayer& player, PickupWorld& world) {
    if (player.delayedWeapon == 55) { return; }
    const WeaponInfo* info = Info(table, player.delayedWeapon);
    const std::int32_t model1 = info ? info->modelId1 : -1;
    const std::int32_t model2 = info ? info->modelId2 : -1;
    if (model1 != -1) { world.RequestModel(model1); }
    if (model2 != -1) { world.RequestModel(model2); }
    if ((model1 != -1 && !world.ModelLoaded(model1)) || (model2 != -1 && !world.ModelLoaded(model2))) { return; }
    const WeaponOwner owner = player.ownerFor ? player.ownerFor(player.delayedWeapon) : WeaponOwner{};
    player.weapons->GiveWeapon(table, player.delayedWeapon, player.delayedWeaponAmmo, owner, owner.inVehicle);
    player.delayedWeapon = 55;
}

void GiveDelayedWeapon(const WeaponInfoTable& table, PickupPlayer& player, PickupWorld& world, std::int32_t type,
                       std::uint32_t ammo) {
    // The branch for other peds (a held entity dropped first, 0x5E89BD) does not apply to players.
    if (player.delayedWeapon != 55) { return; }
    player.delayedWeapon = type;
    player.delayedWeaponAmmo = ammo;
    ProcessDelayedWeapon(table, player, world);
}

void Pickups::ExtractAmmoFromPickup(int index, const WeaponInfoTable& table, PickupPlayer& player,
                                    std::vector<PickupEvent>& events) {
    Pickup& pickup = pickups[index];
    const std::int32_t type = WeaponForModel(table, objects[index].model);
    const std::int32_t slot = SlotOf(table, type);
    if (pickup.type == pickup_type::InShop || !IsExchangeableSlot(slot)) { return; }
    if (pickup.ammo != 0) {
        GrantAmmo(table, *player.weapons, type, pickup.ammo);
        Audio(events, pickup_audio::Weapon);
    } else if (!(pickup.flags & pickup_flag::Empty)) {
        GrantAmmo(table, *player.weapons, type, AmmoForWeaponOnStreet(type));
        Audio(events, pickup_audio::Weapon);
    }
    pickup.flags |= pickup_flag::Empty;
    pickup.ammo = 0;
}

bool Pickups::GivePlayerGoodiesWithPickUpMI(std::uint16_t model, const PickupFrame& frame, PickupPlayer& player,
                                            std::vector<PickupEvent>& events) {
    if (model == models.adrenaline) {
        player.weapons->playerFlags |= PickupPlayer::kAdrenalineFlag;
        player.adrenalineEndTime = frame.timeInMilliseconds + 20000;
        player.sprintEnergy = player.sprintEnergyReset;
        Audio(events, pickup_audio::Adrenaline);
        return true;
    }
    if (model == models.bodyArmour) {
        player.armour = static_cast<float>(player.maxArmour);
        Audio(events, pickup_audio::BodyArmour);
        return true;
    }
    if (model == models.info) {
        Audio(events, pickup_audio::Info);
        return true;
    }
    if (model == models.health) {
        const float gained = static_cast<float>(player.maxHealth) - player.health;
        Push(events, PickupEventKind::AddToHealthStat, static_cast<std::int32_t>(Ftol(gained)));
        player.health = static_cast<float>(player.maxHealth);
        Audio(events, pickup_audio::Health);
        return true;
    }
    if (model == models.bonus) {
        Audio(events, pickup_audio::Info);
        return true;
    }
    if (model == models.bribe) {
        const std::int32_t level = player.wantedLevel - 1;
        Push(events, PickupEventKind::SetWantedLevel, level < 0 ? 0 : level);
        Push(events, PickupEventKind::IncrementStat, 0xB6);
        Audio(events, pickup_audio::Info);
        return true;
    }
    if (model == models.killFrenzy) {
        Audio(events, pickup_audio::Info);
        return true;
    }
    if (model == PickupModels::kJetpack) {
        Push(events, PickupEventKind::JetPack);
        Audio(events, pickup_audio::Info);
        return true;
    }
    if (model == models.oyster) {
        Push(events, PickupEventKind::Oyster);
        return true;
    }
    if (model == models.horseshoe) {
        Push(events, PickupEventKind::Horseshoe);
        return true;
    }
    return false;
}

bool Pickups::UpdatePickup(int index, const WeaponInfoTable& table, const PickupFrame& frame, PickupPlayer& player,
                           PickupWorld& world, std::vector<PickupEvent>& events) {
    Pickup& pickup = pickups[index];
    PickupObject& object = objects[index];
    const std::uint32_t now = frame.timeInMilliseconds;
    bool removed = false;

    if (object.present) { object.position = pickup.Position(); }

    if (pickup.type == pickup_type::AssetRevenue) {
        const std::uint32_t elapsed = now - pickup.regenerationTime;
        pickup.regenerationTime = now;
        if (Distance(player.coors, pickup.Position()) > 10.0f) {
            const std::uint32_t product = static_cast<std::uint32_t>(pickup.moneyPerDay) * elapsed;
            constexpr float kPerDay = 6.944444521650439e-07f; // 1 / 1440000 (0x859BB8)
            // fild of the signed product: exact when non-negative; a negative one gets 2^32 added,
            // which rounds it to a float before the multiplication.
            const float earned = static_cast<std::int32_t>(product) >= 0 ? MulExact(product, kPerDay)
                                                                        : static_cast<float>(product) * kPerDay;
            pickup.revenueValue = earned + pickup.revenueValue;
        }
        // min(revenue, (int)ammo) with the limit exact on the stack.
        const auto limit = static_cast<std::int32_t>(pickup.ammo);
        const bool below = static_cast<double>(pickup.revenueValue) < static_cast<double>(limit);
        if (!below) { pickup.revenueValue = static_cast<float>(limit); }
        if (object.present) {
            // The value still on the stack: the float revenue or the exact limit.
            const double value = below ? static_cast<double>(pickup.revenueValue) : static_cast<double>(limit);
            if (value < 10.0) {
                object.costValue = 0;
            } else {
                const float fifth = below ? pickup.revenueValue * 0.2f
                                          : limit >= 0 ? MulExact(static_cast<std::uint64_t>(limit), 0.2f)
                                                       : -MulExact(static_cast<std::uint64_t>(-static_cast<std::int64_t>(limit)), 0.2f);
                object.costValue = static_cast<std::uint16_t>(Ftol(fifth));
            }
        }
    }

    if (pickup.flags & pickup_flag::Disabled) {
        if (now > pickup.regenerationTime) {
            const Vector3 at = pickup.Position();
            const float dy = player.coors.y - at.y;
            const float dx = player.coors.x - at.x;
            const float squared = dy * dy + dx * dx;
            // Regenerates once the player is 10 m away; in a shop 2.4 (compared with the square).
            if (squared > 100.0f || (pickup.type == pickup_type::InShop && squared > 2.4f)) {
                GiveUsAPickUpObject(index, table, frame, world);
                if (object.present) { pickup.flags &= static_cast<std::uint8_t>(~pickup_flag::Disabled); }
            }
        }
        return removed;
    }

    if (!object.present) { GiveUsAPickUpObject(index, table, frame, world); }
    if (!object.present) { return removed; }

    const std::uint8_t type = pickup.type;
    if (type >= pickup_type::MineInactive && type <= pickup_type::FloatingPackageFloating) {
        const auto water = [&](float extra) {
            float level = 0.0f;
            if (world.WaterLevel(object.position.x, object.position.y, object.position.z + 5.0f, level)) {
                object.position.z = level + extra;
            }
        };
        const auto explode = [&] {
            bool blow = now > pickup.regenerationTime;
            if (world.AnyVehicleTouchesSphere(object.position, 1.5f)) { blow = true; }
            if (blow) {
                Push(events, PickupEventKind::Explosion, 0, 0, nullptr, object.position);
                Remove(index, events);
            }
        };
        switch (type) {
        case pickup_type::MineInactive:
            if (player.inVehicle && !world.PlayerVehicleTouchesSphere(object.position, 2.0f)) {
                pickup.type = pickup_type::MineArmed;
                pickup.regenerationTime = now + 10000;
            }
            break;
        case pickup_type::MineArmed: explode(); break;
        case pickup_type::NauticalMineInactive:
            water(0.6f);
            if (!world.AnyVehicleTouchesSphere(object.position, 2.0f)) {
                pickup.type = pickup_type::NauticalMineArmed;
                pickup.regenerationTime = now + 10000;
            }
            break;
        case pickup_type::NauticalMineArmed:
            water(0.6f);
            explode();
            break;
        case pickup_type::FloatingPackage: {
            object.moveSpeed.z = object.moveSpeed.z - frame.timeStep * 0.01f;
            object.position.x = object.position.x + object.moveSpeed.x * frame.timeStep;
            object.position.y = object.position.y + object.moveSpeed.y * frame.timeStep;
            object.position.z = object.position.z + object.moveSpeed.z * frame.timeStep;
            float level = 0.0f;
            if (world.WaterLevel(object.position.x, object.position.y, object.position.z + 5.0f, level) &&
                !(level < object.position.z)) {
                pickup.type = pickup_type::FloatingPackageFloating;
            }
            break;
        }
        default: { // FloatingPackageFloating
            float level = 0.0f;
            if (world.WaterLevel(object.position.x, object.position.y, object.position.z + 5.0f, level)) {
                object.position.z = level;
            }
            if (player.inVehicle && world.PlayerVehicleTouchesSphere(object.position, 2.0f)) {
                Remove(index, events);
                removed = true;
                Audio(events, pickup_audio::Drugs);
            }
            break;
        }
        }
    } else {
        // Whether the player touches the pickup.
        bool picked = false;
        if (Wide(object.model, models.bribe)) {
            picked = player.inVehicle ? world.PlayerVehicleTouchesSphere(object.position, 2.0f)
                                      : Near(player.position, object.position);
        } else if (Wide(object.model, models.camera)) {
            picked = false;
        } else {
            bool allowed = true;
            if (Wide(object.model, models.saveGame) || Wide(object.model, models.twoPlayerKillFrenzy) ||
                Wide(object.model, models.twoPlayerCoop)) {
                allowed = player.canStartMission;
            }
            if (allowed && !player.inVehicle && player.pedState != 54 && player.pedState != 55) {
                picked = Near(player.position, object.position);
            }
        }
        if (object.objectFlags & pickup_object_flag::DoNotRender) { picked = false; }

        const bool hasPad = player.pedType == 0 || player.pedType == 1;
        const bool blockedJetpack = hasPad && player.controlsDisabled && object.model == PickupModels::kJetpack;
        // One pass of the executable's body; `break` is its jump to the common tail (0x4586FD).
        while (!blockedJetpack && picked) {
            bool weaponRules = true;
            switch (type) {
            case pickup_type::Collectable1: case pickup_type::Money: case pickup_type::AssetRevenue:
            case pickup_type::PropertyLocked: case pickup_type::PropertyForSale:
            case pickup_type::MoneyDoesntDisappear:
                weaponRules = false;
                break;
            default: break;
            }
            if (weaponRules) {
                const std::int32_t weaponType = WeaponForModel(table, object.model);
                if (weaponType >= 0 && weaponType < 0x2F) {
                    if (frame.frenzyOnGoing) {
                        pickup.flags &= static_cast<std::uint8_t>(~pickup_flag::HelpMessageDisplayed);
                        break;
                    }
                    const std::int32_t slot = weaponType != weapon::Unarmed ? SlotOf(table, weaponType) : -1;
                    if (weaponType != weapon::Unarmed && slot >= 0 && slot < PedWeapons::kSlotCount &&
                        player.weapons->slots[slot].type != weaponType) {
                        Weapon& held = player.weapons->slots[slot];
                        if (!world.ModelLoaded(object.model)) { break; }
                        const bool recently = now - player.lastHSMissileLOSTime < 1500;
                        // The player may take it while the jet pack is off or the weapon is one-handed.
                        const WeaponInfo* info = Info(table, weaponType);
                        const bool canNow = (info && info->Has(weapon_flag::AimWithArm)) || !player.jetPack;
                        if (held.type != weapon::Unarmed && (held.totalAmmo != 0 || IsExchangeableSlot(slot))) {
                            // Another weapon in the slot: the pickup waits for the collect button.
                            playerOnWeaponPickup = 6;
                            if (IsExchangeableSlot(slot) &&
                                (type == pickup_type::OnceTimeout || type == pickup_type::Once ||
                                 type == pickup_type::OnStreet || type == pickup_type::OnceForMission)) {
                                ExtractAmmoFromPickup(index, table, player, events);
                                held.Reload(table, WeaponOwner{});
                            }
                            if (!canNow) {
                                picked = false;
                            } else if (!frame.padTarget && displayHelpMessage != 0 &&
                                       !(pickup.flags & pickup_flag::HelpMessageDisplayed)) {
                                if (frame.padMode <= 1) {
                                    Push(events, PickupEventKind::Help, 0, 0, "PU_CF1");
                                } else if (frame.padMode == 2) {
                                    Push(events, PickupEventKind::Help, 0, 0, "PU_CF3");
                                } else if (frame.padMode == 3) {
                                    Push(events, PickupEventKind::Help, 0, 0, "PU_CF4");
                                }
                                if (displayHelpMessage > 0) { --displayHelpMessage; }
                                pickup.flags |= pickup_flag::HelpMessageDisplayed;
                            }
                            if (collectPickupBuffer == 0) { picked = false; }
                            if (recently) { break; }
                        } else if (recently || !canNow) {
                            playerOnWeaponPickup = 6;
                            break;
                        }
                    }
                }
            }
            if (!picked) { break; }

            // What the player cannot use now.
            if (Wide(object.model, models.bodyArmour) &&
                static_cast<float>(player.maxArmour) - 0.2f < player.armour) { break; }
            if (Wide(object.model, models.health) &&
                static_cast<float>(player.maxHealth) - 0.2f < player.health) { break; }
            if (Wide(object.model, models.bribe) && player.wantedLevel == 0) { break; }
            if (Wide(object.model, models.killFrenzy) &&
                (frame.onMission || frame.frenzyOnGoing || !frame.killFrenzyAllowed)) { break; }
            if (object.model == PickupModels::kJetpack && player.jetPack) { break; }
            if (type == pickup_type::AssetRevenue && pickup.revenueValue < 10.0f) { break; }
            if (type == pickup_type::TwoPlayer && frame.onMission) { break; }

            if (!Wide(object.model, models.property) && !Wide(object.model, models.propertyForSale) &&
                type != pickup_type::TwoPlayer) {
                Push(events, PickupEventKind::Shake);
            }

            const std::int32_t weaponType = WeaponForModel(table, object.model);
            const auto give = [&] {
                const std::uint32_t ammo = pickup.ammo != 0 ? pickup.ammo
                    : (pickup.flags & pickup_flag::Empty) ? 0u : AmmoForWeaponOnStreet(weaponType);
                GiveDelayedWeapon(table, player, world, weaponType, ammo);
                if (player.weapons->chosenWeapon == SlotOf(table, weapon::Unarmed)) {
                    player.weapons->chosenWeapon = static_cast<std::int8_t>(SlotOf(table, weaponType));
                }
            };
            switch (type) {
            case pickup_type::OnStreet:
            case pickup_type::OnStreetSlow: {
                if (!GivePlayerGoodiesWithPickUpMI(static_cast<std::uint16_t>(object.model), frame, player, events)) {
                    if (!DoesPlayerWantNewWeapon(table, player, weaponType, false)) { break; }
                    if (weaponType != weapon::Unarmed) {
                        give();
                        Audio(events, pickup_audio::Weapon);
                    } else if (Wide(object.model, models.camera) && player.inVehicle) {
                        Audio(events, pickup_audio::Info);
                        Push(events, PickupEventKind::PickupCamera, static_cast<std::int32_t>(now), 0, nullptr,
                             object.position);
                    }
                }
                if (type == pickup_type::OnStreet) {
                    pickup.regenerationTime = now + 30000;
                } else {
                    pickup.regenerationTime = now + (Wide(object.model, models.bribe) ? 300000u : 360000u);
                }
                removed = true;
                object.present = false;
                pickup.flags |= pickup_flag::Disabled;
                break;
            }
            case pickup_type::Once:
            case pickup_type::OnceTimeout:
            case pickup_type::OnceTimeoutSlow:
            case pickup_type::OnceForMission: {
                if (!GivePlayerGoodiesWithPickUpMI(static_cast<std::uint16_t>(object.model), frame, player, events)) {
                    if (!DoesPlayerWantNewWeapon(table, player, weaponType, false)) {
                        ExtractAmmoFromPickup(index, table, player, events);
                        break;
                    }
                    if (weaponType != weapon::Unarmed) { give(); }
                    if (!Wide(object.model, models.saveGame)) {
                        Push(events, PickupEventKind::ClearHelp);
                        Audio(events, pickup_audio::Weapon);
                    }
                }
                removed = true;
                Remove(index, events);
                break;
            }
            case pickup_type::Money:
            case pickup_type::MoneyDoesntDisappear:
                player.money = static_cast<std::int32_t>(static_cast<std::uint32_t>(player.money) + pickup.ammo);
                removed = true;
                Remove(index, events);
                Audio(events, pickup_audio::Money);
                Push(events, PickupEventKind::Say, 0xAC);
                break;
            case pickup_type::AssetRevenue:
                player.money = static_cast<std::int32_t>(Ftol(static_cast<float>(
                    static_cast<double>(player.money) + static_cast<double>(pickup.revenueValue))));
                pickup.revenueValue = 0.0f;
                Audio(events, pickup_audio::Money);
                break;
            case pickup_type::PropertyLocked:
                if (!(pickup.flags & pickup_flag::HelpMessageDisplayed)) {
                    pickup.flags |= pickup_flag::HelpMessageDisplayed;
                    Push(events, PickupEventKind::Help, 0, 0,
                         FindStringForTextIndex((pickup.flags >> pickup_flag::TextIndexShift) & 7));
                }
                break;
            case pickup_type::PropertyForSale: {
                const char* label = ControlLabel(
                    FindStringForTextIndex((pickup.flags >> pickup_flag::TextIndexShift) & 7), frame.padMode);
                if (!frame.helpMessageDisplayed) {
                    Push(events, PickupEventKind::HelpWithNumber, static_cast<std::int32_t>(pickup.ammo), 0, label);
                }
                if (collectPickupBuffer != 0) {
                    if (frame.onMission) {
                        Push(events, PickupEventKind::Help, 1, 0, "PROP_2");
                    } else if (player.money >= static_cast<std::int32_t>(pickup.ammo)) {
                        player.money -= static_cast<std::int32_t>(pickup.ammo);
                        Push(events, PickupEventKind::ClearHelp);
                        removed = true;
                        Remove(index, events);
                    } else {
                        Push(events, PickupEventKind::Help, 1, 0, "PROP_1");
                    }
                }
                break;
            }
            case pickup_type::TwoPlayer:
                if (frame.pad2TouchedDelta < 500) {
                    Audio(events, pickup_audio::Money);
                    removed = true;
                    Remove(index, events);
                    Push(events, PickupEventKind::ClearHelp);
                    Push(events, PickupEventKind::TwoPlayerStart, 0, 0, nullptr, player.coors);
                } else if (!(pickup.flags & pickup_flag::HelpMessageDisplayed)) {
                    pickup.flags |= pickup_flag::HelpMessageDisplayed;
                    Push(events, PickupEventKind::Help, 1, 1, "PU_2PLN");
                }
                break;
            default: break;
            }
            break;
        }
    }

    // Timed pickups disappear; the return value stays "not collected".
    if (!(pickup.flags & pickup_flag::Disabled) &&
        (pickup.type == pickup_type::OnceTimeout || pickup.type == pickup_type::OnceTimeoutSlow ||
         pickup.type == pickup_type::Money) &&
        now > pickup.regenerationTime) {
        Remove(index, events);
    }
    return removed;
}

void Pickups::Update(const WeaponInfoTable& table, const PickupFrame& frame, PickupPlayer& player, PickupWorld& world,
                     std::vector<PickupEvent>& events) {
    if (frame.replayPlayback) { return; }

    // A 32nd of the pool per frame: objects appear within 100 m of the camera and go beyond it.
    {
        const auto phase = static_cast<std::int32_t>(frame.frameCounter & 0x1F);
        const std::int32_t begin = phase * kCount / 32;
        const std::int32_t end = (phase * kCount + kCount) / 32;
        for (std::int32_t i = begin; i < end; ++i) {
            Pickup& pickup = pickups[i];
            if (pickup.type == pickup_type::None) { continue; }
            if (IsVisible(pickup, frame)) {
                pickup.flags |= pickup_flag::Visible;
                if (!(pickup.flags & pickup_flag::Disabled) && !objects[i].present) {
                    GiveUsAPickUpObject(i, table, frame, world);
                }
            } else {
                pickup.flags &= static_cast<std::uint8_t>(~pickup_flag::Visible);
                objects[i].present = false;
            }
        }
    }

    if (frame.collectPickupJustDown) {
        collectPickupBuffer = 6;
    } else {
        collectPickupBuffer = collectPickupBuffer - 1 < 0 ? 0 : collectPickupBuffer - 1;
    }
    if (playerOnWeaponPickup != 0) {
        playerOnWeaponPickup = playerOnWeaponPickup - 1 < 0 ? 0 : playerOnWeaponPickup - 1;
    }
    if (frame.padTarget) { collectPickupBuffer = 0; }

    // A sixth of the pool per frame is tested against the player. The second player's pass
    // (0x459069) is not ported.
    const std::uint32_t phase = frame.frameCounter % 6;
    const auto begin = static_cast<std::int32_t>(phase * kCount / 6);
    const auto end = static_cast<std::int32_t>((phase * kCount + kCount) / 6);
    for (std::int32_t i = begin; i < end; ++i) {
        if (pickups[i].type == pickup_type::None || !(pickups[i].flags & pickup_flag::Visible)) { continue; }
        if (!frame.playerBusy && UpdatePickup(i, table, frame, player, world, events)) {
            AddToCollectedPickupsArray(i);
        }
    }
}

// CPickups::DoPickUpEffects (0x455720), the drawn-or-not part and the snapshot's corona.
bool Pickups::DoPickUpEffects(int index, const WeaponInfoTable& table, const PickupFrame& frame,
                              const PickupEffectsFrame& effects, PickupWorld& world, PickupCorona& corona) {
    PickupObject& object = objects[index];
    const Pickup& pickup = pickups[index];
    if (!Wide(object.model, models.camera)) {
        // 0x455858: the bit follows PickUpShouldBeInvisible of the object's pickup.
        if (PickUpShouldBeInvisible(table, pickup, frame)) {
            object.objectFlags |= pickup_object_flag::DoNotRender;
        } else {
            object.objectFlags &= ~pickup_object_flag::DoNotRender;
        }
        return false;
    }
    // 0x455750: MODE_CAMERA (0x2E) of the active camera shows the snapshot.
    if (effects.activeCameraMode == 0x2E) {
        object.objectFlags &= ~pickup_object_flag::DoNotRender;
        return false;
    }
    object.objectFlags |= pickup_object_flag::DoNotRender;
    // 0x45577D: jb on the unsigned hour byte, then IsVisionFXActive.
    if (!(effects.clockHours < 5 || effects.visionFxActive)) { return false; }
    // 0x455793: the x87 runs at 24 bits, each operation rounds to float. (rand & 0xFFFF) *
    // 2^-15 * -50 truncated (_ftol): 0..-49, so red is 100..149.
    const auto random = static_cast<std::int32_t>(world.Rand() & 0xFFFF);
    const float flicker = static_cast<float>(random) * 3.0517578125e-05f * -50.0f;
    const auto red = static_cast<std::int32_t>(100 - Ftol(flicker));
    // 0x4557B6: (sin((time & 0x1FFF) * 0.00076660159) + 1.7) * 3.7; the AND leaves a value >= 0,
    // so the fadd of 2^32 for a negative fild never runs.
    const auto phase = static_cast<std::int32_t>(effects.timeInMilliseconds & 0x1FFF);
    const float angle = static_cast<float>(phase) * 0.0007666015881113708f;
    const float sine = static_cast<float>(std::sin(static_cast<double>(angle)));
    corona.size = (sine + 1.7f) * 3.7f;
    // 0x455804: green and blue are (int)(red * 0.7).
    const auto greenBlue = Ftol(static_cast<float>(red) * 0.7f);
    corona.red = static_cast<std::uint8_t>(red);
    corona.green = corona.blue = static_cast<std::uint8_t>(greenBlue);
    corona.position = object.position;
    return true;
}

// CPickups::PictureTaken (0x456A70).
std::int32_t Pickups::PictureTaken(const PictureCamera& camera, std::int32_t& money, PickupStats& stats,
                                   std::vector<PickupEvent>& events) {
    std::int32_t nearest = -1;
    float nearestDistance = 999999.9f; // 0x497423FE
    for (int i = 0; i < kCount; ++i) {
        const Pickup& pickup = pickups[i];
        if (pickup.type != pickup_type::Snapshot) { continue; }
        // 0x456AAD: CompressedVector * 0.125 less the camera position; the x87 rounds each
        // operation to float. Order: dz * dz + dy * dy, then + dx * dx.
        const Vector3 at = pickup.Position();
        const float dx = at.x - camera.position.x;
        const float dy = at.y - camera.position.y;
        const float dz = at.z - camera.position.z;
        const float distance = std::sqrt(dz * dz + dy * dy + dx * dx);
        // 0x456B1B: 90 / FindCamFOV * 20 must be greater than the distance.
        const float reach = 90.0f / camera.fov * 20.0f;
        if (!(reach > distance)) { continue; }
        bool seen = camera.sphereVisible && camera.sphereVisible(at, 0.2f);
        if (!seen && camera.mirrorSphereVisible) { seen = camera.mirrorSphereVisible(at, 0.2f); }
        if (!seen) { continue; }
        if (distance < nearestDistance) {
            nearest = i;
            nearestDistance = distance;
        }
    }
    if (nearest < 0) { return -1; }
    Pickup& pickup = pickups[nearest];
    Push(events, PickupEventKind::ClearBlip, UniqueIndex(nearest));
    objects[nearest].present = false; // CWorld::Remove and the object's deleting destructor
    // 0x456C45: CWorld::Players[0].m_nMoney += 100 (gta-reversed gives 100 000 here).
    money += 100;
    pickup.type = pickup_type::None;
    pickup.flags |= pickup_flag::Disabled;
    Push(events, PickupEventKind::Audio, pickup_audio::Snapshot);
    stats.IncrementStat(0xE7, 1.0f); // STAT_SNAPSHOTS_TAKEN
    const float taken = stats.GetStatValue(0xE7);
    const float total = stats.GetStatValue(0xE8); // STAT_TOTAL_SNAPSHOTS, counted by 0958
    if (total == taken) {
        Push(events, PickupEventKind::GarageMessage, -1, -1, "SN_ALL");
        // 0x456CBB: the player in focus's money.
        money += 100000;
    } else {
        // _ftol of each stat; TriggerMessage takes them as int16.
        Push(events, PickupEventKind::GarageMessage, static_cast<std::int16_t>(Ftol(taken)),
             static_cast<std::int16_t>(Ftol(total)), "SN_ONE");
    }
    return nearest;
}

}

namespace sa {

// CPickups::DoPickUpEffects (0x455C07): x extent kept on the x87 stack, y and z stored as
// floats; the larger of y and z, then of that and x (ties and NaN take the second), 1.2f / size,
// max with 1.0f, (q - 1.0f) * 0.6f + 1.0f stored as a float; the minigun gets 1.2f.
float PickupObjectScale(std::int32_t model, const Vector3& boxMin, const Vector3& boxMax) {
    const float x = boxMax.x - boxMin.x;
    const float y = boxMax.y - boxMin.y;
    const float z = boxMax.z - boxMin.z;
    // FCOMP / TEST AH,0x41: "less or equal" includes unordered.
    const float yz = !(y > z) ? z : y;
    const float size = !(x > yz) ? yz : x;
    float q = 1.2f / size;
    if (1.0f > q) {
        q = 1.0f;
    }
    const float scale = (q - 1.0f) * 0.6f + 1.0f;
    return model == 0x16A ? 1.2f : scale;
}

}
