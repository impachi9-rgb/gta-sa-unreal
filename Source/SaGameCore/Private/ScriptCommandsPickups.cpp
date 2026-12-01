// The pickup commands besides CREATE_PICKUP, CREATE_PICKUP_WITH_AMMO, HAS_PICKUP_BEEN_COLLECTED,
// REMOVE_PICKUP and the property and collectable pickups (ScriptCommandsWorld.cpp,
// ScriptCommandsCharacters.cpp): parameters in the order of gta_sa.exe 1.0 US, the work behind
// ScriptGame. docs/notes/pickups.ru.md.
#include "ScriptCommandHelpers.h"

#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

// 0x02E1 CREATE_MONEY_PICKUP x y z amount permanent -> pickup (C5 P S1, case 0x48056A).
CMD(CreateMoneyPickup) {
    vm.CollectParameters(s, 5);
    const Vec3 at = V3(vm, 0);
    const std::int32_t amount = I(vm, 3);
    const bool permanent = I(vm, 4) != 0;
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    Store(vm, s, {vm.world.game->CreateMoneyPickup(at, amount, permanent, previous)});
    return R::Continue;
}

// 0x04A6 CREATE_PROTECTION_PICKUP x y z limit moneyPerDay -> pickup (C5 P S1, case 0x48B19D).
CMD(CreateProtectionPickup) {
    vm.CollectParameters(s, 5);
    const Vec3 at = V3(vm, 0);
    const std::int32_t limit = I(vm, 3);
    const std::int32_t perDay = I(vm, 4);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    Store(vm, s, {vm.world.game->CreateProtectionPickup(at, limit, perDay, previous)});
    return R::Continue;
}

// 0x065B GET_PICKUP_COORDINATES pickup -> x y z (C1 S3, case 0x4946E4); (0, 0, -100) for a
// handle that is not a pickup.
CMD(GetPickupCoordinates) {
    vm.CollectParameters(s, 1);
    const Vec3 at = vm.world.game->GetPickupCoordinates(I(vm, 0));
    Store(vm, s, {Bits(at.x), Bits(at.y), Bits(at.z)});
    return R::Continue;
}

// 0x094A UPDATE_PICKUP_MONEY_PER_DAY pickup money (C2, case 0x477584); the money as 16 bits.
CMD(UpdatePickupMoneyPerDay) {
    vm.CollectParameters(s, 2);
    vm.world.game->UpdatePickupMoneyPerDay(I(vm, 0), static_cast<std::uint16_t>(I(vm, 1)));
    return R::Continue;
}

#undef CMD

}

void RegisterPickupCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x02E1, CreateMoneyPickup}, {0x04A6, CreateProtectionPickup}, {0x065B, GetPickupCoordinates},
        {0x094A, UpdatePickupMoneyPerDay},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

// The neutral defaults of the pickup calls added to ScriptGame with these commands.
std::int32_t ScriptGame::CreateMoneyPickup(Vec3, int, bool, std::int32_t) {
    Unimplemented("Game", "CreateMoneyPickup");
    return {};
}

std::int32_t ScriptGame::CreateProtectionPickup(Vec3, int, int, std::int32_t) {
    Unimplemented("Game", "CreateProtectionPickup");
    return {};
}

Vec3 ScriptGame::GetPickupCoordinates(std::int32_t) {
    Unimplemented("Game", "GetPickupCoordinates");
    return {0.0f, 0.0f, -100.0f};
}

void ScriptGame::UpdatePickupMoneyPerDay(std::int32_t, std::uint16_t) {
    Unimplemented("Game", "UpdatePickupMoneyPerDay");
}

}
