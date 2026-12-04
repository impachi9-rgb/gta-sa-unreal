#pragma once

#include "CoreMinimal.h"

#include "GunAimedEvent.h"
#include "PlayerCommandAttack.h"

#include <cstdint>

// The host's CEntity::RegisterReference (0x571B70) / CleanUpOldReference (0x571A00) for the core
// objects that keep an entity in an explicit handle field (ADR 0202): each registered field is
// kept by its stable address and zeroed when its entity leaves the world, as the exe's
// reference list does when CWorld::Remove deletes the entity. The handles are the host's own:
// the player and the ambient peds (by population id); zero is null.
class FSaEntityReferences final : public sa::GunAimedAtReferences, public sa::PlayerAttackReferences
{
public:
    static constexpr std::uint32_t kPlayer = 1;
    // The ambient ped's handle: its population id, biased as AmbientGroupHandle biases it so the
    // negative ids of the test and script-made peds stay above the player and null.
    static std::uint32_t AmbientPed(int32 PopulationId)
    {
        return 2u + static_cast<std::uint32_t>(PopulationId + (1 << 20));
    }
    static int32 PopulationIdOf(std::uint32_t Handle)
    {
        return static_cast<int32>(Handle - 2u) - (1 << 20);
    }

    void Register(std::uint32_t& Field) override
    {
        if (Field != 0)
        {
            Fields.FindOrAdd(Field).AddUnique(&Field);
        }
    }
    void CleanUp(std::uint32_t& Field) override
    {
        if (Field == 0)
        {
            return;
        }
        if (TArray<std::uint32_t*>* Registered = Fields.Find(Field))
        {
            Registered->RemoveSingleSwap(&Field);
            if (Registered->Num() == 0)
            {
                Fields.Remove(Field);
            }
        }
    }
    // The entity left the world: every field that names it becomes null.
    void Forget(std::uint32_t Handle)
    {
        if (TArray<std::uint32_t*>* Registered = Fields.Find(Handle))
        {
            for (std::uint32_t* Field : *Registered)
            {
                *Field = 0;
            }
            Fields.Remove(Handle);
        }
    }
    // Forget each ambient ped Exists no longer finds (the peds leave the world in several places:
    // CPopulation, the car jack, the traffic occupants, the scripts).
    template <typename FExists>
    void ForgetGoneAmbientPeds(FExists Exists)
    {
        TArray<std::uint32_t> Gone;
        for (const TPair<std::uint32_t, TArray<std::uint32_t*>>& Pair : Fields)
        {
            if (Pair.Key != kPlayer && !Exists(PopulationIdOf(Pair.Key)))
            {
                Gone.Add(Pair.Key);
            }
        }
        for (const std::uint32_t Handle : Gone)
        {
            Forget(Handle);
        }
    }
    int32 Num() const { return Fields.Num(); }

private:
    TMap<std::uint32_t, TArray<std::uint32_t*>> Fields;
};
