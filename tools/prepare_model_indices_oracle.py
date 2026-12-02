"""Run InitModelIndices (0x5BCA10) over synthetic named model-index state."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle

# Names from the name map only; the ordering matches ModelIndexSlot's alphabetical names.
ADDRESSES = (
    0x8CD630,  # MI_AIRPORTRADAR
    0x8CD710,  # MI_ATM
    0x8CD618,  # MI_BARRIER1
    0x8CD774,  # MI_BASKETBALL
    0x8CD638,  # MI_BEACHBALL
    0x8CD68C,  # MI_BEACHTOWEL01
    0x8CD690,  # MI_BEACHTOWEL02
    0x8CD694,  # MI_BEACHTOWEL03
    0x8CD698,  # MI_BEACHTOWEL04
    0x8CD568,  # MI_BIN
    0x8CD6A0,  # MI_BLIMP_DAY
    0x8CD69C,  # MI_BLIMP_NIGHT
    0x8CD5FC,  # MI_BOLLARDLIGHT
    0x8CD5AC,  # MI_BRIEFCASE
    0x8CD608,  # MI_BUOY
    0x8CD588,  # MI_BUSSIGN1
    0x8CD5A0,  # MI_CARMINE
    0x8CD598,  # MI_COLLECTABLE1
    0x8CD6C0,  # MI_CRANETROLLEY
    0x8CD6FC,  # MI_CRANE_HARNESS
    0x8CD700,  # MI_CRANE_MAGNET
    0x8CD714,  # MI_DEAD_TIED_COP
    0x8CD668,  # MI_DOLPHIN
    0x8CD524,  # MI_DOUBLESTREETLIGHTS
    0x8CD578,  # MI_DUMP1
    0x8CD674,  # MI_ESCALATORSTEP
    0x8CD678,  # MI_ESCALATORSTEP8
    0x8CD5B8,  # MI_EXPLODINGBARREL
    0x8CD600,  # MI_FENCE
    0x8CD604,  # MI_FENCE2
    0x8CD594,  # MI_FIRE_HYDRANT
    0x8CD650,  # MI_FISH1S
    0x8CD64C,  # MI_FISH1SINGLE
    0x8CD658,  # MI_FISH2S
    0x8CD654,  # MI_FISH2SINGLE
    0x8CD660,  # MI_FISH3S
    0x8CD65C,  # MI_FISH3SINGLE
    0x8CD75C,  # MI_FLARE
    0x8CD720,  # MI_FREEFALL_BOMB
    0x8CD728,  # MI_GANG_DRINK
    0x8CD72C,  # MI_GANG_SMOKE
    0x8CD5B0,  # MI_GLASS1
    0x8CD5B4,  # MI_GLASS8
    0x8CD6F4,  # MI_GRASSHOUSE
    0x8CD6F8,  # MI_GRASSPLANT
    0x8CD744,  # MI_HANGING_CARCASS
    0x8CD6E4,  # MI_HARVESTERBODYPART1
    0x8CD6E8,  # MI_HARVESTERBODYPART2
    0x8CD6EC,  # MI_HARVESTERBODYPART3
    0x8CD6F0,  # MI_HARVESTERBODYPART4
    0x8CD754,  # MI_HORSESHOE
    0x8CD558,  # MI_HOTELFAN_DAY
    0x8CD554,  # MI_HOTELFAN_NIGHT
    0x8CD55C,  # MI_HOTROOMFAN
    0x8CD76C,  # MI_HYDRAULICS
    0x8CD780,  # MI_IMY_GRAY_CRATE
    0x8CD748,  # MI_IMY_SHASH_WALL
    0x8CD644,  # MI_JELLYFISH
    0x8CD648,  # MI_JELLYFISH01
    0x8CD73C,  # MI_KMB_BOMB
    0x8CD738,  # MI_KMB_PLANK
    0x8CD734,  # MI_KMB_ROCK
    0x8CD610,  # MI_LAMPPOST1
    0x8CD62C,  # MI_LIGHTBEAM
    0x8CD61C,  # MI_LITTLEHA_POLICE
    0x8CD688,  # MI_LOTION
    0x8CD680,  # MI_LOUNGE_TOWEL_UP
    0x8CD684,  # MI_LOUNGE_WOOD_DN
    0x8CD67C,  # MI_LOUNGE_WOOD_UP
    0x8CD6BC,  # MI_MAGNOCRANE
    0x8CD6E0,  # MI_MAGNOCRANE_HOOK
    0x8CD550,  # MI_MALLFAN
    0x8CD740,  # MI_MINI_MAGNET
    0x8CD614,  # MI_MLAMPPOST
    0x8CD59C,  # MI_MONEY
    0x8CD5A4,  # MI_NAUTICALMINE
    0x8CD570,  # MI_NEWSSTAND
    0x8CD768,  # MI_NITRO_BOTTLE_DOUBLE
    0x8CD764,  # MI_NITRO_BOTTLE_LARGE
    0x8CD760,  # MI_NITRO_BOTTLE_SMALL
    0x8CD58C,  # MI_NOPARKINGSIGN1
    0x8CD6DC,  # MI_OBJECTFORBUILDINGSITECRANE1
    0x8CD6C8,  # MI_OBJECTFORMAGNOCRANE1
    0x8CD6CC,  # MI_OBJECTFORMAGNOCRANE2
    0x8CD6D0,  # MI_OBJECTFORMAGNOCRANE3
    0x8CD6D4,  # MI_OBJECTFORMAGNOCRANE4
    0x8CD6D8,  # MI_OBJECTFORMAGNOCRANE5
    0x8CD758,  # MI_OFFROAD_WHEEL
    0x8CD750,  # MI_OYSTER
    0x8CD74C,  # MI_PARACHUTE_BACKPACK
    0x8CD628,  # MI_PARKBENCH
    0x8CD548,  # MI_PARKINGMETER
    0x8CD54C,  # MI_PARKINGMETER2
    0x8CD60C,  # MI_PARKTABLE
    0x8CD560,  # MI_PHONEBOOTH1
    0x8CD590,  # MI_PHONESIGN
    0x8CD5F8,  # MI_PICKUP_2P_COOP
    0x8CD5F4,  # MI_PICKUP_2P_KILLFRENZY
    0x8CD5BC,  # MI_PICKUP_ADRENALINE
    0x8CD5C0,  # MI_PICKUP_BODYARMOUR
    0x8CD5CC,  # MI_PICKUP_BONUS
    0x8CD5D0,  # MI_PICKUP_BRIBE
    0x8CD5D8,  # MI_PICKUP_CAMERA
    0x8CD5F0,  # MI_PICKUP_CLOTHES
    0x8CD5C8,  # MI_PICKUP_HEALTH
    0x8CD5C4,  # MI_PICKUP_INFO
    0x8CD5D4,  # MI_PICKUP_KILLFRENZY
    0x8CD5DC,  # MI_PICKUP_PARACHUTE
    0x8CD5E8,  # MI_PICKUP_PROPERTY
    0x8CD5EC,  # MI_PICKUP_PROPERTY_FORSALE
    0x8CD5E0,  # MI_PICKUP_REVENUE
    0x8CD5E4,  # MI_PICKUP_SAVEGAME
    0x8CD778,  # MI_POOL_CUE_BALL
    0x8CD56C,  # MI_POSTBOX1
    0x8CD77C,  # MI_PUNCHBAG
    0x8CD6C4,  # MI_QUARRYCRANE_ARM
    0x8CD704,  # MI_QUARY_ROCK1
    0x8CD708,  # MI_QUARY_ROCK2
    0x8CD70C,  # MI_QUARY_ROCK3
    0x8CD634,  # MI_RCBOMB
    0x8CD730,  # MI_RHYMESBOOK
    0x8CD580,  # MI_ROADBLOCKFUCKEDCAR1
    0x8CD584,  # MI_ROADBLOCKFUCKEDCAR2
    0x8CD57C,  # MI_ROADWORKBARRIER1
    0x8CD6AC,  # MI_SAMSITE
    0x8CD6B0,  # MI_SAMSITE2
    0x8CD63C,  # MI_SANDCASTLE1
    0x8CD640,  # MI_SANDCASTLE2
    0x8CD66C,  # MI_SHARK
    0x8CD518,  # MI_SINGLESTREETLIGHTS1
    0x8CD51C,  # MI_SINGLESTREETLIGHTS2
    0x8CD520,  # MI_SINGLESTREETLIGHTS3
    0x8CD770,  # MI_STEREO_UPGRADE
    0x8CD528,  # MI_STREETLAMP1
    0x8CD52C,  # MI_STREETLAMP2
    0x8CD670,  # MI_SUBMARINE
    0x8CD5A8,  # MI_TELLY
    0x8CD620,  # MI_TELPOLE02
    0x8CD574,  # MI_TRAFFICCONE
    0x8CD624,  # MI_TRAFFICLIGHT01
    0x8CD4F4,  # MI_TRAFFICLIGHTS
    0x8CD508,  # MI_TRAFFICLIGHTS_3
    0x8CD50C,  # MI_TRAFFICLIGHTS_4
    0x8CD510,  # MI_TRAFFICLIGHTS_5
    0x8CD514,  # MI_TRAFFICLIGHTS_GAY
    0x8CD4FC,  # MI_TRAFFICLIGHTS_MIAMI
    0x8CD504,  # MI_TRAFFICLIGHTS_TWOVERTICAL
    0x8CD500,  # MI_TRAFFICLIGHTS_VEGAS
    0x8CD4F8,  # MI_TRAFFICLIGHTS_VERTICAL
    0x8CD6B4,  # MI_TRAINCROSSING
    0x8CD6B8,  # MI_TRAINCROSSING1
    0x8CD664,  # MI_TURTLE
    0x8CD564,  # MI_WASTEBIN
    0x8CD718,  # MI_WINDSOCK
    0x8CD724,  # MI_WONG_DISH
    0x8CD71C,  # MI_WRECKING_BALL
    0x8CD6A4,  # MI_YT_MAIN_BODY
    0x8CD6A8,  # MI_YT_MAIN_BODY2
    0x8CD530,  # MODELID_CRANE_1
    0x8CD534,  # MODELID_CRANE_2
    0x8CD538,  # MODELID_CRANE_3
    0x8CD53C,  # MODELID_CRANE_4
    0x8CD540,  # MODELID_CRANE_5
    0x8CD544,  # MODELID_CRANE_6
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(51010)
    start, size = 0x8CD4F0, 0x298
    allowed = {address + offset for address in ADDRESSES for offset in range(2)}
    lines = [f"{len(ADDRESSES)} 256"]
    for case in range(256):
        oracle.uc.mem_write(start, bytes(rng.randrange(256) for _ in range(size)))
        initial = [0 if case == 0 else 65535 if case == 1 else rng.randrange(65536)
                   for _ in ADDRESSES]
        for address, value in zip(ADDRESSES, initial):
            oracle.write(address, "<H", value)
        before = bytes(oracle.uc.mem_read(start, size))
        oracle.call(0x5BCA10)
        after = bytes(oracle.uc.mem_read(start, size))
        if any(left != right and start + index not in allowed
               for index, (left, right) in enumerate(zip(before, after))):
            raise RuntimeError("write outside named 16-bit fields")
        expected = [oracle.read(address, "<H")[0] for address in ADDRESSES]
        lines.append(" ".join(map(str, [*initial, *expected])))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
