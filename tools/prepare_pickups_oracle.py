"""Run the 1.0 US pickup code (CPickups, CPickup) in Unicorn on random pools and players.

Usage: python tools/prepare_pickups_oracle.py <gta_sa.exe> <weapon.dat> <melee.dat> <fixture> [--scenes N]

CWeaponInfo::Initialise loads the user's weapon.dat first (as prepare_weapon_oracle.py). These run
unmodified: CPickups::GenerateNewOne (0x456F20), GenerateNewOne_WeaponType (0x457380),
CreateSomeMoney (0x458970), CPickups::Update (0x458DE0), CPickup::Update (0x457410),
GiveUsAPickUpObject (0x4567E0), PickUpShouldBeInvisible (0x454D20), IsVisible (0x454C70),
GivePlayerGoodiesWithPickUpMI (0x4564F0), ExtractAmmoFromPickup (0x454BE0), Remove (0x4556C0),
RemovePickUp (0x4573D0), IsPickUpPickedUp (0x454B40), RemoveMissionPickUps (0x456DE0),
RemovePickUpsInArea (0x456D30), RemoveUnnecessaryPickups (0x4563A0), RemovePickupObjects
(0x455470), TestForPickupsInBubble (0x456450), TryToMerge_WeaponType (0x4555A0), PassTime
(0x455200), UpdateMoneyPerDay (0x455680), Init (0x454A70), ReInit (0x456E60), WeaponForModel,
the text index lookups, CPlayerPed::DoesPlayerWantNewWeapon (0x609710), CPed::GiveDelayedWeapon
(0x5E89B0, 0x5E8910), GrantAmmo (0x5DF220), GiveWeapon (0x5E6080), CWeapon::Reload, Initialise
and CPed::GetWeaponSkill.

Substituted and recorded: CObject::Create (a blank object with a matrix; the object's
orientation, RW frame and reference calls do nothing), CWorld::Add / Remove, the object's
destructor, CRadar::ClearBlipForEntity, FindPlayerPed / FindPlayerCoors / FindPlayerVehicle,
CVehicle::IsSphereTouchingVehicle, CPlayerPed::CanPlayerStartMission, the pad queries and
StartShake, the game-state checks (mission, kill frenzy, localisation, co-op), the task
lookups, the frontend audio report, CPed::Say, CHud::SetHelpMessage / HelpMessageDisplayed,
CText::Get (returns the key), CMessages::InsertNumberInString, CStreaming::RequestModel,
CWaterLevel::GetWaterLevel, CExplosion::AddExplosion, the stats calls, SetWantedLevel, the
oyster / horseshoe rewards, the jet pack task and event, CWorld::FindGroundZFor3DCoord, rand,
GetIsLineOfSightClear and TestSphereAgainstWorld (for CreatePickupCoorsCloseToCoors 0x458A80, which runs)
(the MSVC LCG) and what prepare_weapon_oracle.py substitutes for the weapon slots.

The fixture is a list of scenes: an initial pool, statics and player, then operations with
the executable's results (the return value, the recorded calls and every pickup, static and
player field that changed). It is derived data and stays in the build directory.
"""
import argparse
from pathlib import Path
import random
import struct

from prepare_weapon_oracle import WeaponOracle, common, weapon_tuple, PED, INTEL, PDATA, PAD, OTHER, CODE
from surfaces_handling_oracle import bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

POOL, COUNT = 0x9788C0, 620
COLLECTED, COLLECTED_INDEX, HELP_COUNT = 0x978628, 0x978624, 0x8A5F48
ON_WEAPON, BUFFER = 0x97D640, 0x97D644
NOW, FRAME, STEP = 0xB7CB84, 0xB7CB4C, 0xB7CB5C
CAMERA_MATRIX, CAMERA_POS, WIDESCREEN = 0xB6F03C, 0xB6F02C, 0xB6F065
CUTSCENE_LOAD, CUTSCENE_RUNNING, REPLAY = 0xB5F84C, 0xB5F851, 0xA43088
PLAYERS, PLAYER_IN_FOCUS = 0xB7CD98, 0xB7CD74
VEHICLE_POOL, STREAMING = 0xB74494, 0x8E4CD0
MODEL_BASE, MODEL_STRIDE, MODEL_COUNT = 0x7000000, 0x40, 20000
GXT_STRING = 0xC1B100

WANTED, PMATRIX, VEH = 0x6007800, 0x6008800, 0x6009800
AREA = 0x6100000
OBJECTS, OBJECT_SIZE, OBJECT_COUNT = AREA, 0x200, 2048
TABLES = AREA + 0x100000
VTABLE, DELETE, POOL_STRUCT, POOL_FLAGS = TABLES, TABLES + 0x1000, TABLES + 0x2000, TABLES + 0x3000
MODEL_VTABLE, MODEL_TYPE_CODE, SCRATCH, POOL_OBJECTS = TABLES + 0x4000, TABLES + 0x5000, TABLES + 0x6000, TABLES + 0x10000

# ModelIndices words and the stock ids (PickupModels in Pickups.h).
MODELS = {'money': (0x8CD59C, 1212), 'adrenaline': (0x8CD5BC, 1241), 'bodyArmour': (0x8CD5C0, 1242),
          'info': (0x8CD5C4, 1239), 'health': (0x8CD5C8, 1240), 'bonus': (0x8CD5CC, 1248),
          'bribe': (0x8CD5D0, 1247), 'killFrenzy': (0x8CD5D4, 1254), 'camera': (0x8CD5D8, 1253),
          'revenue': (0x8CD5E0, 1274), 'saveGame': (0x8CD5E4, 1277), 'property': (0x8CD5E8, 1272),
          'propertyForSale': (0x8CD5EC, 1273), 'clothes': (0x8CD5F0, 1275),
          'twoPlayerKillFrenzy': (0x8CD5F4, 1313), 'twoPlayerCoop': (0x8CD5F8, 1314),
          'oyster': (0x8CD750, 953), 'horseshoe': (0x8CD754, 954)}
MESSAGES = [None, 'PROP_3', 'PROP_4', 'prop_3', 'OTHER']
OBJECT_FLAGS = 0x200000F


def signed(value):
    return struct.unpack('<i', struct.pack('<I', value & 0xFFFFFFFF))[0]


class PickupOracle(WeaponOracle):
    def __init__(self, exe, weapon, melee):
        super().__init__(exe, weapon, melee)
        self.uc.mem_map(AREA, 0x200000)
        self.frame = {}
        self.seed = 0
        self.close = None  # CreatePickupCoorsCloseToCoors: the answers of its world queries, in call order
        self.next_object = 0
        # callee-popped bytes of the substituted functions
        extra = {
            0x5A1F60: 0, 0x439A80: 0xC, 0x532B00: 0, 0x446F90: 0, 0x571B70: 4, 0x563220: 0, 0x563280: 0,
            0x587C60: 0, 0x56E010: 0, 0x56E0D0: 0, 0x6D84D0: 0x10, 0x609590: 0, 0x540670: 0, 0x540A70: 0,
            0x53F920: 0xC, 0x53F210: 0, 0x464D50: 0, 0x56D2A0: 0, 0x56D200: 0, 0x600EE0: 4, 0x506EA0: 0xC,
            0x588BE0: 0, 0x6A0050: 4, 0x69DE90: 0, 0x588B50: 0, 0x4087E0: 0, 0x6EB690: 0, 0x736A50: 0,
            0x55D030: 0, 0x559AF0: 0, 0x609F10: 4, 0x4552D0: 0, 0x455390: 0, 0x61A5A0: 0, 0x67B4E0: 0x10,
            0x4B0A00: 0xC, 0x4AB420: 8, 0x4B0A50: 0, 0x441DB0: 0, 0x5696C0: 0, 0x821B1E: 0, DELETE: 4,
            0x56A490: 0, 0x569E20: 0,
        }
        for address, pops in extra.items():
            self.pops[address] = pops
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)
        self.uc.mem_write(DELETE, b'\xc2\x04\x00')
        self.write(VTABLE, '<I', DELETE)
        # mov al, [ecx + 0x30]; ret  -- CBaseModelInfo::GetModelType
        self.uc.mem_write(MODEL_TYPE_CODE, b'\x8a\x41\x30\xc3')
        self.write(MODEL_VTABLE + 0x10, '<I', MODEL_TYPE_CODE)
        self.weapon_models = {}
        for model in range(MODEL_COUNT):
            record = MODEL_BASE + model * MODEL_STRIDE
            weapon_type, = self.read(record + 0x24, '<i')
            self.write(record, '<I', MODEL_VTABLE)
            self.write(record + 0x30, '<B', 4 if weapon_type else 1)
            if weapon_type:
                self.weapon_models[model] = weapon_type
        for address, model in MODELS.values():
            self.write(address, '<H', model)
        self.slot_types = {}
        for weapon_type in range(1, 47):
            slot, = self.read(0xC8AAB8 + 0x70 * weapon_type + 0x14, '<i')
            self.slot_types.setdefault(slot, []).append(weapon_type)
        self.loaded = bytes([1]) + bytes(19)
        self.loaded = self.loaded * MODEL_COUNT
        self.unloaded = bytes(20 * MODEL_COUNT)

    # ---- substituted functions -------------------------------------------------------------
    def stub(self, uc, address, size, user):
        f = self.frame
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        argf = lambda i: self.read(sp + 4 + 4 * i, '<f')[0]
        ecx = uc.reg_read(UC_X86_REG_ECX)
        result = 0
        floating = None
        if address == 0x5A1F60:
            if f.get('canCreate', 1):
                result = self.new_object(arg(0) & 0xFFFF)
        elif address in (0x439A80, 0x532B00, 0x446F90, 0x571B70, 0x563220, 0x563280, DELETE, 0x4B0A00, 0x4B0A50):
            pass
        elif address == 0x587C60:
            self.calls.append('blip:%x' % arg(1))
        elif address == 0x56E010:
            self.write(arg(0), '<3f', *f['coors'])
            result = arg(0)
        elif address == 0x56E0D0:
            result = VEH if f['inVehicle'] else 0
        elif address == 0x56E210:
            index = signed(arg(0))
            result = PED if index <= 0 else (OTHER if f.get('second') else 0)
        elif address == 0x6D84D0:
            result = f['touchPlayer'] if ecx == VEH else f['touchAny']
            if ecx == VEH:
                self.calls.append('touch:%s' % '/'.join('%08x' % bits(argf(i)) for i in range(4)))
        elif address == 0x609590:
            result = f['canStart']
        elif address == 0x540670:
            result = f['padTarget']
        elif address == 0x540A70:
            result = f['collectDown']
        elif address == 0x53F920:
            self.calls.append('shake')
        elif address == 0x53F210:
            result = f['pad2delta']
        elif address == 0x464D50:
            result = f['onMission']
        elif address == 0x43D1F0:
            result = f['frenzy']
        elif address == 0x56D2A0:
            result = f['killFrenzy']
        elif address == 0x56D200:
            result = f['german']
        elif address == 0x441390:
            result = f['coop']
        elif address == 0x601110:
            result = INTEL + 0x200 if f['jetpack'] else 0
        elif address == 0x600EE0:
            result = INTEL + 0x300 if f['busy'] else 0
        elif address == 0x506EA0:
            self.calls.append('fe:%d' % arg(0))
        elif address == 0x588BE0:
            text = 'clear' if arg(0) == 0 else self.cstring(arg(0))
            self.calls.append('help:%s:%d:%d:%d' % (text, arg(1) & 0xFF, arg(2) & 0xFF, arg(3) & 0xFF))
        elif address == 0x6A0050:
            result = arg(0)
        elif address == 0x69DE90:
            text = '%s#%d' % (self.cstring(arg(0)), signed(arg(1)))
            self.uc.mem_write(arg(7), text.encode('ascii') + b'\0')
        elif address == 0x588B50:
            result = f['helpShown']
        elif address == 0x4087E0:
            self.calls.append('request:%d' % signed(arg(0)))
        elif address == 0x6EB690:
            if f['water']:
                self.write(arg(3), '<f', f['waterLevel'])
            self.calls.append('water:%08x/%08x/%08x' % (bits(argf(0)), bits(argf(1)), bits(argf(2))))
            result = f['water']
        elif address == 0x736A50:
            self.calls.append('explosion:%08x/%08x/%08x' % (bits(argf(3)), bits(argf(4)), bits(argf(5))))
        elif address == 0x55D030:
            self.calls.append('healthstat:%d' % signed(arg(0)))
        elif address == 0x559AF0:
            floating = f['sprintReset']
        elif address == 0x609F10:
            self.calls.append('wanted:%d' % signed(arg(0)))
        elif address == 0x4552D0:
            self.calls.append('oyster')
        elif address == 0x455390:
            self.calls.append('horseshoe')
        elif address == 0x61A5A0:
            result = SCRATCH
        elif address == 0x67B4E0:
            result = ecx
        elif address == 0x4AB420:
            self.calls.append('jetpack')
        elif address == 0x441DB0:
            floating = 0.0
        elif address == 0x5696C0 and self.close is not None:
            found, z = self.close['ground'].pop(0)
            self.calls.append('ground:%08x/%08x/%08x' % (bits(argf(0)), bits(argf(1)), bits(argf(2))))
            self.write(arg(3), '<B', found)
            floating = z
        elif address == 0x5696C0:
            self.write(arg(3), '<B', f['ground'])
            floating = f['groundZ']
        elif address == 0x56A490:
            a, b = self.read(arg(0), '<3f'), self.read(arg(1), '<3f')
            self.calls.append('los:%s:%s' % ('/'.join('%08x' % bits(v) for v in a + b),
                                             ''.join('%d' % (arg(i) & 0xFF) for i in range(2, 9))))
            result = self.close['los'].pop(0)
        elif address == 0x569E20:
            self.calls.append('sphere:%s:%s:%x' % ('/'.join('%08x' % bits(argf(i)) for i in range(4)),
                                                   ''.join('%d' % (arg(i) & 0xFF) for i in range(5, 11)), arg(4)))
            result = 0x1234 if self.close['sphere'].pop(0) else 0
        elif address == 0x821B1E:
            self.seed = (self.seed * 214013 + 2531011) & 0xFFFFFFFF
            result = (self.seed >> 16) & 0x7FFF
        else:
            return super().stub(uc, address, size, user)
        ret, = self.read(sp, '<I')
        if floating is not None:
            self.write(CODE + 0x100, '<f', floating)
            uc.reg_write(UC_X86_REG_ESP, sp + self.pops[address])
            self.write(sp + self.pops[address], '<I', ret)
            uc.reg_write(UC_X86_REG_EIP, CODE)
            return
        uc.reg_write(UC_X86_REG_EAX, int(result) & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + self.pops[address])
        uc.reg_write(UC_X86_REG_EIP, ret)

    def new_object(self, model):
        address = OBJECTS + (self.next_object % OBJECT_COUNT) * OBJECT_SIZE
        self.next_object += 1
        self.uc.mem_write(address, bytes(OBJECT_SIZE))
        self.write(address, '<I', VTABLE)
        self.write(address + 0x14, '<I', address + 0x180)
        self.write(address + 0x22, '<H', model)
        return address

    # ---- state ------------------------------------------------------------------------------
    def set_pickup(self, index, p):
        base = POOL + index * 0x20
        obj = 0
        if p['obj']:
            o = p['obj']
            obj = self.new_object(o['model'] & 0xFFFF)
            self.write(obj + 0x180 + 0x30, '<3f', *o['pos'])
            self.write(obj + 0x44, '<3f', *o['speed'])
            self.write(obj + 0x140, '<I', o['flags'])
            self.write(obj + 0x13D, '<B', o['bonus'])
            self.write(obj + 0x13E, '<H', o['cost'])
            self.write(obj + 0x1C, '<I', 0x100000 if o['uw'] else 0)
            self.write(obj + 0x40, '<I', 0x20000000 if o['sc'] else 0)
        self.write(base, '<fIII3hHhHBB', p['revenue'], obj, p['ammo'], p['regen'], *p['pos'], p['mpd'], p['model'],
                   p['ref'], p['type'], p['flags'])

    def entry(self, raw):
        rev, obj, ammo, regen, x, y, z, mpd, model, ref, ptype, flags = raw
        out = [('%08x' % rev), ammo, regen, x, y, z, mpd, model, ref, ptype, flags, 1 if obj else 0]
        if obj:
            matrix, = self.read(obj + 0x14, '<I')
            position = self.read(matrix + 0x30, '<3I')
            speed = self.read(obj + 0x44, '<3I')
            omodel, = self.read(obj + 0x22, '<h')
            oflags, = self.read(obj + 0x140, '<I')
            bonus, = self.read(obj + 0x13D, '<B')
            cost, = self.read(obj + 0x13E, '<H')
            entity, = self.read(obj + 0x1C, '<I')
            physical, = self.read(obj + 0x40, '<I')
            out += [omodel, oflags & OBJECT_FLAGS, bonus, cost] + ['%08x' % v for v in position + speed]
            out += [(entity >> 20) & 1, (physical >> 29) & 1]
        return ','.join(str(v) for v in out)

    def pool(self):
        data = bytes(self.uc.mem_read(POOL, COUNT * 0x20))
        return [self.entry(raw) for raw in struct.iter_unpack('<IIII3hHhHBB2x', data)]

    def statics(self):
        collected = self.read(COLLECTED, '<20i')
        index, = self.read(COLLECTED_INDEX, '<H')
        count, = self.read(HELP_COUNT, '<B')
        on_weapon, buffer = self.read(ON_WEAPON, '<2i')
        return '%s;%d;%d;%d;%d' % (','.join(str(v) for v in collected), index, count, on_weapon, buffer)

    def player(self):
        health, armour = self.read(PED + 0x540, '<I')[0], self.read(PED + 0x548, '<I')[0]
        money, = self.read(PLAYERS + 0xB8, '<i')
        active, = self.read(PED + 0x718, '<b')
        chosen, = self.read(PDATA + 0x20, '<b')
        delayed, dammo = self.read(PED + 0x710, '<iI')
        pflags, = self.read(PDATA + 0x34, '<I')
        adren, = self.read(PDATA + 0x3C, '<I')
        sprint, = self.read(PDATA + 0x18, '<I')
        return '%08x;%08x;%d;%s;%d;%d;%d;%d;%d;%d;%08x' % (health, armour, money, self.slots_out().replace(';', '|'),
                                                         active, chosen, delayed, dammo, pflags, adren, sprint)

    def begin(self, s):
        """Scene start: the ped of prepare_weapon_oracle.py plus the player fields pickups use."""
        self.scene = s
        self.ped(s)
        self.write(PED + 0x540, '<f', s['health'])
        self.write(PED + 0x548, '<f', s['armour'])
        self.write(PED + 0x710, '<iI', s['delayed'], s['dammo'])
        self.write(PDATA, '<I', WANTED)
        self.write(PDATA + 0x18, '<f', s['sprint'])
        self.write(PDATA + 0x3C, '<I', s['adren'])
        self.uc.mem_write(PLAYERS, bytes(0x190 * 2))
        self.write(PLAYERS, '<I', PED)
        self.write(PLAYERS + 0xB8, '<i', s['money'])
        self.write(PLAYERS + 0x14D, '<B', int(s['fastReload']))
        self.next_object = 0
        self.write(PLAYER_IN_FOCUS, '<B', 0)
        self.write(CAMERA_MATRIX, '<I', 0)
        self.write(GXT_STRING, '<I', 0)

    def apply(self, f):
        """The per-operation inputs."""
        self.frame = f
        self.write(NOW, '<I', f['now'])
        self.write(FRAME, '<I', f['frame'])
        self.write(STEP, '<f', f['step'])
        self.write(CAMERA_POS, '<3f', *f['camera'])
        self.write(REPLAY, '<B', f['replay'])
        self.write(CUTSCENE_LOAD, '<I', 2 if f['cutLoaded'] else 0)
        self.write(CUTSCENE_RUNNING, '<B', f['cutRunning'])
        self.write(WIDESCREEN, '<B', f['widescreen'])
        self.uc.mem_write(STREAMING, self.loaded if f['loaded'] else self.unloaded)
        self.write(PED + 0x14, '<I', PMATRIX if f['matrix'] else 0)
        self.write(PMATRIX + 0x30, '<3f', *f['pos'])
        self.write(PED + 4, '<3f', *f['pos'])
        self.write(PED + 0x530, '<I', f['pedState'])
        self.write(PDATA + 0x6C, '<I', f['lastHS'])
        self.write(WANTED + 0x2C, '<i', f['wanted'])
        self.write(PLAYERS + 0x14F, '<BB', f['maxHealth'], f['maxArmour'])
        self.write(PAD + 0x10A, '<H', f['padMode'])
        self.write(PAD + 0x10E, '<H', f['controlsOff'])
        vehicles = f['vehicles']
        self.write(POOL_STRUCT, '<IIi', POOL_OBJECTS, POOL_FLAGS, 2)
        self.uc.mem_write(POOL_FLAGS, bytes([0 if i < vehicles else 0x80 for i in range(2)]))
        self.write(VEHICLE_POOL, '<I', POOL_STRUCT)


# ---- scene generation ------------------------------------------------------------------------
def frame(rng, now, around):
    """Random per-operation inputs with the player near `around` (a pickup position)."""
    choice = rng.random()
    if choice < 0.55:
        offset = (rng.choice([0.0, 0.5, 1.0, 1.3, 1.35, 1.4, rng.uniform(-2, 2)]),
                  rng.choice([0.0, 0.2, 0.3, rng.uniform(-1.5, 1.5)]),
                  rng.choice([0.0, 0.5, 1.9, 2.0, 2.1, -1.9, -2.1, rng.uniform(-3, 3)]))
    elif choice < 0.8:
        offset = (rng.uniform(-14, 14), rng.uniform(-14, 14), rng.uniform(-3, 3))
    else:
        offset = (rng.uniform(-150, 150), rng.uniform(-150, 150), rng.uniform(-5, 5))
    pos = tuple(f32(around[i] + offset[i]) for i in range(3))
    in_vehicle = rng.random() < 0.25
    coors = pos if not in_vehicle or rng.random() < 0.5 else tuple(f32(v + rng.uniform(-3, 3)) for v in pos)
    camera = tuple(f32(v + rng.choice([0.0, rng.uniform(-30, 30), rng.uniform(-130, 130)])) for v in pos)
    return {
        'now': now, 'frame': rng.randrange(0, 5000), 'step': f32(rng.choice([1.0, 1.6667, rng.uniform(0.2, 3.0)])),
        'camera': camera, 'replay': int(rng.random() < 0.02), 'cutLoaded': int(rng.random() < 0.05),
        'cutRunning': int(rng.random() < 0.05), 'widescreen': int(rng.random() < 0.07),
        'loaded': int(rng.random() < 0.9), 'matrix': int(rng.random() < 0.8), 'pos': pos, 'coors': coors,
        'inVehicle': int(in_vehicle), 'pedState': rng.choice([1, 1, 1, 1, 1, 16, 22, 54, 55, 50]),
        'lastHS': rng.choice([0, 0, 0, max(0, now - rng.randrange(0, 3000))]),
        'wanted': rng.choice([0, 0, 1, 2, 6]), 'maxHealth': rng.choice([100, 100, 150, 176]),
        'maxArmour': rng.choice([100, 100, 150]), 'padMode': rng.choice([0, 0, 1, 2, 3, 4]),
        'controlsOff': int(rng.random() < 0.1), 'vehicles': rng.choice([0, 0, 1, 2]),
        'canCreate': int(rng.random() < 0.95), 'second': int(rng.random() < 0.05),
        'touchPlayer': int(rng.random() < 0.5), 'touchAny': int(rng.random() < 0.3),
        'canStart': int(rng.random() < 0.8), 'padTarget': int(rng.random() < 0.1),
        'collectDown': int(rng.random() < 0.3), 'pad2delta': rng.choice([0, 499, 500, 100000]),
        'onMission': int(rng.random() < 0.15), 'frenzy': int(rng.random() < 0.05),
        'killFrenzy': int(rng.random() < 0.8), 'german': int(rng.random() < 0.1), 'coop': int(rng.random() < 0.05),
        'jetpack': int(rng.random() < 0.1), 'busy': int(rng.random() < 0.05), 'helpShown': int(rng.random() < 0.3),
        'water': int(rng.random() < 0.6), 'waterLevel': f32(around[2] + rng.uniform(-3, 3)),
        'sprintReset': f32(rng.uniform(100, 3000)), 'ground': int(rng.random() < 0.8),
        'groundZ': f32(around[2] + rng.uniform(-2, 2)),
    }


def frame_text(f):
    keys = ['now', 'frame', 'replay', 'cutLoaded', 'cutRunning', 'widescreen', 'loaded', 'inVehicle', 'pedState',
            'lastHS', 'wanted', 'maxHealth', 'maxArmour', 'padMode', 'controlsOff', 'vehicles', 'canCreate', 'second',
            'touchPlayer', 'touchAny', 'canStart', 'padTarget', 'collectDown', 'pad2delta', 'onMission', 'frenzy',
            'killFrenzy', 'german', 'coop', 'jetpack', 'busy', 'helpShown', 'water', 'ground']
    out = ['%s=%d' % (k, f[k]) for k in keys]
    out += ['%s=%08x' % (k, bits(f[k])) for k in ['step', 'waterLevel', 'sprintReset', 'groundZ']]
    out += ['%s=%s' % (k, ','.join('%08x' % bits(v) for v in f[k])) for k in ['camera', 'pos', 'coors']]
    return ' '.join(out)


def models(o, rng):
    weapon = rng.choice(sorted(o.weapon_models))
    special = rng.choice([v[1] for v in MODELS.values()] + [0x172, 0x172, 0x16E])
    return rng.choice([weapon, weapon, weapon, special, special, rng.choice([1210, 1279, 3013, 2, 400])])


def random_pickup(o, rng, centre, now):
    ptype = rng.choice(list(range(1, 23)) + [2, 2, 3, 3, 4, 8, 15, 16, 18])
    model = models(o, rng)
    pos = tuple(int((centre[i] + rng.choice([0.0, rng.uniform(-8, 8), rng.uniform(-120, 120)])) * 8) for i in range(3))
    flags = rng.choice([8, 8, 8, 9, 0, 1, 0xA, 0xC, rng.randrange(256)])
    has_object = bool(flags & 8) and not flags & 1 and rng.random() < 0.8
    obj = None
    if has_object:
        obj = {'model': model if rng.random() < 0.95 else models(o, rng),
               'pos': tuple(f32(v / 8) for v in pos),
               'speed': (f32(rng.uniform(-0.1, 0.1)), f32(rng.uniform(-0.1, 0.1)), f32(rng.uniform(-0.2, 0.05))),
               'flags': (1 | (rng.choice([0, 0, 0, 0x2000000])) | (flags & 2)) & OBJECT_FLAGS,
               'bonus': 0, 'cost': 0, 'uw': 0, 'sc': 0}
    return {'revenue': f32(rng.choice([0.0, 5.0, 9.99, 10.0, 250.5, rng.uniform(0, 20000)])), 'obj': obj,
            'ammo': rng.choice([0, 0, 1, 30, 500, 10000, 0xFFFFFFF0, rng.randrange(100000), 20000000]),
            'regen': max(0, now + rng.choice([-50000, -1, 0, 1, 5000, rng.randrange(-40000, 40000)])),
            'pos': tuple(max(-32768, min(32767, v)) for v in pos), 'mpd': rng.choice([0, 100, 5000, 65535]),
            'model': model, 'ref': rng.choice([1, 2, 77, 0xFFFD, 0xFFFE, 0xFFFF]), 'type': ptype, 'flags': flags}


GOODIES = ['health', 'health', 'bodyArmour', 'bodyArmour', 'adrenaline', 'bribe', 'bribe', 'info', 'bonus', 'killFrenzy',
           'oyster', 'horseshoe', 'saveGame', 'camera', 'twoPlayerKillFrenzy', 'twoPlayerCoop', 'clothes']


def focused_pickup(o, rng, at, now):
    """A pickup the player can collect: visible, with its object, of a type and model that do something."""
    ptype = rng.choice([2, 2, 2, 3, 3, 3, 4, 4, 15, 15, 22, 22, 5, 1, 6, 7, 20, 8, 8, 19, 16, 16, 17, 18, 18, 18, 21])
    weapon = rng.choice(sorted(o.weapon_models))
    if ptype in (8, 19):
        model = MODELS['money'][1]
    elif ptype == 16:
        model = MODELS['revenue'][1]
    elif ptype == 17:
        model = MODELS['property'][1]
    elif ptype == 18:
        model = MODELS['propertyForSale'][1]
    else:
        choice = rng.random()
        model = weapon if choice < 0.55 else (MODELS[rng.choice(GOODIES)][1] if choice < 0.9 else
                                              rng.choice([0x172, 0x172, 0x16E, 1210]))
    flags = 8 | (2 if rng.random() < 0.15 else 0) | (4 if rng.random() < 0.15 else 0) | (rng.randrange(8) << 4)
    if rng.random() < 0.05:
        flags |= 1
    pos = tuple(max(-32768, min(32767, int(v * 8))) for v in at)
    obj = None
    if not flags & 1 and rng.random() < 0.92:
        obj = {'model': model, 'pos': tuple(f32(v / 8) for v in pos),
               'speed': (0.0, 0.0, 0.0), 'flags': 1 | (flags & 2) | (0x2000000 if rng.random() < 0.04 else 0),
               'bonus': 0, 'cost': 0, 'uw': 0, 'sc': 0}
    return {'revenue': f32(rng.choice([0.0, 9.5, 10.0, 250.5, 3000.25, rng.uniform(0, 5000)])), 'obj': obj,
            'ammo': rng.choice([0, 0, 0, 1, 30, 500, 5000, rng.randrange(3000)]),
            'regen': max(0, now + rng.choice([10000, 10000, 10000, -1, 0, -40000])), 'pos': pos,
            'mpd': rng.choice([0, 100, 5000, 65535]), 'model': model, 'ref': rng.choice([1, 2, 77, 0xFFFE]),
            'type': ptype, 'flags': flags}, weapon


def focused_frame(rng, f, pickup_at):
    """The player on the pickup, with each blocking condition rare."""
    dx = rng.choice([0.0, 0.3, 0.9, 1.2, 1.3, 1.34, 1.35, rng.uniform(-1.5, 1.5)])
    dy = rng.choice([0.0, 0.0, 0.2, rng.uniform(-0.7, 0.7)])
    dz = rng.choice([0.0, 0.5, 1.0, -1.0, 1.9, -1.9, 2.0, -2.0, 2.1, rng.uniform(-2.3, 2.3)])
    pos = (f32(pickup_at[0] + dx), f32(pickup_at[1] + dy), f32(pickup_at[2] + dz))
    in_vehicle = rng.random() < 0.12
    f.update({'pos': pos, 'coors': pos if rng.random() < 0.7 else tuple(f32(v + rng.uniform(-13, 13)) for v in pos),
              'inVehicle': int(in_vehicle), 'replay': 0, 'cutLoaded': int(rng.random() < 0.03),
              'cutRunning': int(rng.random() < 0.03), 'widescreen': int(rng.random() < 0.03),
              'loaded': int(rng.random() < 0.95), 'pedState': rng.choice([1] * 12 + [16, 22, 54, 55]),
              'frenzy': int(rng.random() < 0.03), 'jetpack': int(rng.random() < 0.08), 'busy': 0,
              'canStart': int(rng.random() < 0.9), 'canCreate': int(rng.random() < 0.97),
              'lastHS': rng.choice([0, 0, 0, 0, max(0, f['now'] - rng.randrange(0, 3000))]),
              'controlsOff': int(rng.random() < 0.05), 'onMission': int(rng.random() < 0.1),
              'coop': int(rng.random() < 0.03), 'second': int(rng.random() < 0.03),
              'wanted': rng.choice([0, 1, 1, 2, 6]), 'padTarget': int(rng.random() < 0.1)})
    return f


def player_scene(o, rng):
    s = common(rng)
    s.update({'focus': True, 'activeTask': -1, 'useGun': False, 'anim': False, 'inVehicle': False,
              'ducking': False, 'pedType': 0})
    s['slots'] = []
    for i in range(13):
        types = o.slot_types.get(i, [])
        if rng.random() < 0.45 or not types:
            s['slots'].append([0, 0, 0, 0, 0, False])
        else:
            w = weapon_tuple(rng, rng.choice(types))
            w[5] = False
            s['slots'].append(w)
    s['active'] = rng.randrange(13)
    s['chosen'] = rng.choice([0, s['active'], rng.randrange(13)])
    s['pflags'] = rng.choice([0, 0, 2, 8])
    s.update({'health': f32(rng.choice([100.0, 99.9, 99.8, 50.0, 175.9, 1.0, rng.uniform(1, 176)])),
              'armour': f32(rng.choice([0.0, 99.9, 99.8, 100.0, 150.0, rng.uniform(0, 150)])),
              'money': rng.choice([0, 100, 5000, 1000000, -50, 0x7FFFFFF0]),
              'delayed': rng.choice([55, 55, 55, 55, 22, 31]), 'dammo': rng.choice([0, 30]),
              'sprint': f32(rng.uniform(0, 500)), 'adren': rng.choice([0, 12345])})
    return s


def scene_header(s):
    fields = ['pedSkill=%d' % s['pedSkill'], 'fastReload=%d' % int(s['fastReload']),
              'stat=%08x' % bits(s['stat']), 'progress=%08x' % bits(s['progress'])]
    return ' '.join(fields)


def run_scene(o, rng, number, lines):
    s = player_scene(o, rng)
    for key in ['stat', 'progress', 'animLen', 'animTime', 'animStep', 'counter']:
        s[key] = f32(s[key])
    now = rng.choice([40000, 100000, 3000000, rng.randrange(20000, 5000000)])
    s['now'], s['prev'] = now, now - 33
    centre = (rng.uniform(-2500, 2500), rng.uniform(-2500, 2500), rng.uniform(0, 60))
    o.begin(s)
    o.uc.mem_write(POOL, bytes(COUNT * 0x20))
    o.call(0x454A70)
    o.write(ON_WEAPON, '<2i', rng.choice([0, 0, 3]), rng.choice([0, 0, 0, 4]))
    o.write(HELP_COUNT, '<B', rng.choice([10, 10, 1, 0]))
    kind = rng.random()
    filled = 0 if kind < 0.35 else (COUNT if kind > 0.9 else rng.choice([5, 20, 60, 200]))
    slots = list(range(COUNT)) if filled == COUNT else rng.sample(range(COUNT), filled)
    for index in slots:
        p = random_pickup(o, rng, centre, now)
        if filled == COUNT and rng.random() < 0.5:
            p['type'] = rng.choice([1, 2, 3, 6, 15, 16, 22])  # full pools with and without money / timed pickups
        o.set_pickup(index, p)
    if rng.random() < 0.3:
        o.write(COLLECTED, '<20i', *[rng.choice([0, 0, 0x10000 | rng.randrange(COUNT)]) for _ in range(20)])
        o.write(COLLECTED_INDEX, '<H', rng.randrange(20))
    previous = o.pool()
    default = '00000000,0,0,0,0,0,0,0,1,0,0,0'
    lines.append('scene %d %s' % (number, scene_header(s)))
    for index, text in enumerate(previous):
        if text != default:
            lines.append('p %d %s' % (index, text))
    lines.append('g %s' % o.statics())
    lines.append('pl %s' % o.player())
    handles = []
    for _ in range(rng.randrange(6, 22)):
        now += rng.choice([0, 33, 33, 34, 1000, 15000, 31000, 130000, 400000])
        live = [i for i in range(COUNT) if o.read(POOL + i * 0x20 + 0x1C, '<B')[0]]
        target = rng.choice(live) if live and rng.random() < 0.9 else rng.randrange(COUNT)
        x, y, z = o.read(POOL + target * 0x20 + 0x10, '<3h')
        around = (x / 8, y / 8, z / 8) if live else centre
        f = frame(rng, now, around)
        o.apply(f)
        o.calls = []
        op = rng.choice(['one'] * 10 + ['upd'] * 4 + ['gen'] * 4 + ['genw', 'rem', 'picked', 'picked', 'mission',
                                                                     'area', 'unnecessary', 'bubble', 'merge', 'pass',
                                                                     'mpd', 'objs', 'money', 'reinit', 'close', 'close'])
        if rng.random() < 0.55:
            # A crafted pickup under the player, the statics and the player's fields that matter.
            op = rng.choice(['one', 'one', 'one', 'upd'])
            if op == 'upd':
                target = rng.randrange(f['frame'] % 6 * COUNT // 6, (f['frame'] % 6 * COUNT + COUNT) // 6)
            p, weapon = focused_pickup(o, rng, around, now)
            o.set_pickup(target, p)
            current = o.pool()
            lines.append('p %d %s' % (target, current[target]))
            previous[target] = current[target]
            f = focused_frame(rng, f, tuple(v / 8 for v in p['pos']))
            if op == 'upd':
                f['camera'] = tuple(f32(v + rng.uniform(-20, 20)) for v in f['pos'])
            o.apply(f)
            if rng.random() < 0.6:
                o.write(BUFFER, '<i', rng.choice([0, 0, 1, 6]))
                o.write(HELP_COUNT, '<B', rng.choice([10, 10, 1, 0]))
                lines.append('g %s' % o.statics())
            if rng.random() < 0.7:
                o.write(PED + 0x540, '<f', f32(rng.choice([100.0, 99.9, 99.8, 99.7, 50.0, 1.0, 175.9, rng.uniform(1, 176)])))
                o.write(PED + 0x548, '<f', f32(rng.choice([0.0, 0.0, 99.9, 99.8, 99.7, 100.0, rng.uniform(0, 150)])))
                o.write(PLAYERS + 0xB8, '<i', rng.choice([0, 100, 5000, 1000000, -50, 0x7FFFFFF0]))
                o.write(PED + 0x710, '<iI', rng.choice([55, 55, 55, 55, 55, 22]), 0)
                wtype = o.weapon_models.get(p['model'], o.weapon_models[weapon])
                slot, = o.read(0xC8AAB8 + 0x70 * wtype + 0x14, '<i')
                if 0 <= slot < 13:
                    held = rng.choice([0, 0, wtype, wtype] + o.slot_types[slot] * 2)
                    w = weapon_tuple(rng, held) if held else [0, 0, 0, 0, 0, False]
                    if held and rng.random() < 0.3:
                        w[3] = 0
                    o.write(PED + 0x5A0 + 0x1C * slot, '<5I', *w[:5])
                    o.write(PED + 0x5A0 + 0x1C * slot + 0x18, '<I', 0)
                    if rng.random() < 0.5:
                        o.write(PED + 0x718, '<b', slot)
                if rng.random() < 0.5:
                    o.write(PDATA + 0x20, '<b', 0)
                lines.append('pl %s' % o.player())
            o.calls = []
        args = ''
        ret = 0
        if op == 'one':
            ret = o.call(0x457410, PED, VEH if f['inVehicle'] else 0, 0, this=POOL + target * 0x20) & 0xFF
            args = 'i=%d' % target
        elif op == 'upd':
            o.call(0x458DE0)
        elif op in ('gen', 'genw'):
            at = tuple(f32(around[i] + rng.choice([0.0, rng.uniform(-5, 5), rng.uniform(-200, 200)])) for i in range(3))
            ptype = rng.choice(list(range(1, 23)))
            ammo = rng.choice([0, 0, 50, 2000, rng.randrange(1 << 32)])
            empty = int(rng.random() < 0.2)
            message = rng.randrange(len(MESSAGES))
            pointer = 0
            if MESSAGES[message] is not None:
                pointer = SCRATCH + 0x100
                o.uc.mem_write(pointer, MESSAGES[message].encode('ascii') + b'\0')
            if op == 'gen':
                model = models(o, rng)
                mpd = rng.choice([0, 0, 500, 70000])
                ret = o.call(0x456F20, bits(at[0]), bits(at[1]), bits(at[2]), model, ptype, ammo, mpd, empty, pointer)
                args = 'model=%d mpd=%d' % (model, mpd)
            else:
                weapon = rng.randrange(1, 47)
                ret = o.call(0x457380, bits(at[0]), bits(at[1]), bits(at[2]), weapon, ptype, ammo, empty, pointer)
                args = 'weapon=%d' % weapon
            args += ' at=%s type=%d ammo=%d empty=%d msg=%d' % (','.join('%08x' % bits(v) for v in at), ptype, ammo,
                                                                 empty, message)
            ret = signed(ret)
            handles.append(ret)
        elif op in ('rem', 'picked', 'mpd'):
            ref, = o.read(POOL + target * 0x20 + 0x1A, '<H')
            handle = rng.choice([signed(ref << 16 | target), signed(ref << 16 | target), signed((ref + 1) << 16 | target),
                                 -1, 0] + handles + [signed(v) for v in o.read(COLLECTED, '<20i')][:3])
            if handle != -1 and (handle & 0xFFFF) >= COUNT:
                handle = -1
            money = rng.choice([0, 1234, 65535])
            if op == 'rem':
                o.call(0x4573D0, handle & 0xFFFFFFFF)
            elif op == 'picked':
                ret = o.call(0x454B40, handle & 0xFFFFFFFF) & 0xFF
            else:
                o.call(0x455680, handle & 0xFFFFFFFF, money)
            args = 'handle=%d money=%d' % (handle, money)
        elif op == 'mission':
            o.call(0x456DE0)
        elif op == 'area':
            box = [f32(around[i] + sign * rng.uniform(0, 20)) for i in range(3) for sign in (-1, 1)]
            o.call(0x456D30, *[bits(v) for v in box])
            args = 'box=%s' % ','.join('%08x' % bits(v) for v in box)
        elif op in ('unnecessary', 'bubble', 'merge'):
            at = tuple(f32(around[i] + rng.uniform(-6, 6)) for i in range(3))
            radius = f32(rng.choice([0.5, 3.0, 5.5, 30.0]))
            weapon, ptype, ammo = rng.randrange(1, 47), rng.choice([2, 3, 4, 8]), rng.randrange(1000)
            o.write(SCRATCH + 0x200, '<3f', *at)
            if op == 'unnecessary':
                o.call(0x4563A0, SCRATCH + 0x200, bits(radius))
            elif op == 'bubble':
                ret = o.call(0x456450, bits(at[0]), bits(at[1]), bits(at[2]), bits(radius)) & 0xFF
            else:
                model, = o.read(0xC8AAB8 + 0x70 * weapon + 0xC, '<i')
                ptype, = o.read(POOL + target * 0x20 + 0x1C, '<B')
                ret = o.call(0x4555A0, bits(at[0]), bits(at[1]), bits(at[2]), weapon, ptype, ammo, 0) & 0xFF
            args = 'at=%s radius=%08x weapon=%d type=%d ammo=%d' % (','.join('%08x' % bits(v) for v in at), bits(radius),
                                                                    weapon, ptype, ammo)
        elif op == 'pass':
            amount = rng.choice([0, 1000, 60000, 0xFFFFFFFF])
            o.call(0x455200, amount)
            args = 'ms=%d' % amount
        elif op == 'objs':
            o.call(0x455470)
        elif op == 'money':
            at = tuple(f32(around[i] + rng.uniform(-5, 5)) for i in range(3))
            amount = rng.choice([1, 19, 20, 55, 139, 140, 5000])
            o.seed = rng.randrange(1 << 32)
            args = 'at=%s amount=%d seed=%d' % (','.join('%08x' % bits(v) for v in at), amount, o.seed)
            o.call(0x458970, bits(at[0]), bits(at[1]), bits(at[2]), amount)
        elif op == 'reinit':
            o.call(0x456E60)
        elif op == 'close':
            # CTaskSimpleJetPack::DropJetPack: near the player, or anywhere.
            at = tuple(f32(v + rng.choice([0.0, 0.0, rng.uniform(-3, 3), rng.uniform(-50, 50)])) for v in f['coors'])
            o.seed = rng.randrange(1 << 32)
            ground_hit = rng.choice([1.0, 0.95, 0.6, 0.1, 0.0])
            los_clear = rng.choice([1.0, 0.9, 0.5, 0.1])
            sphere_hit = rng.choice([0.0, 0.0, 0.3, 0.9])
            answers = {'ground': [(int(rng.random() < ground_hit),
                                   f32(at[2] + rng.choice([-1.0, -0.9, rng.uniform(-3, 2)]))) for _ in range(32)],
                       'los': [int(rng.random() < los_clear) for _ in range(32)],
                       'sphere': [int(rng.random() < sphere_hit) for _ in range(32)]}
            args = 'at=%s seed=%d gf=%s gz=%s los=%s sph=%s' % (
                ','.join('%08x' % bits(v) for v in at), o.seed, ''.join(str(g) for g, _ in answers['ground']),
                ','.join('%08x' % bits(z) for _, z in answers['ground']), ''.join(map(str, answers['los'])),
                ''.join(map(str, answers['sphere'])))
            o.close = answers
            out = SCRATCH + 0x300
            try:
                o.call(0x458A80, bits(at[0]), bits(at[1]), bits(at[2]), out, out + 4, out + 8)
            finally:
                o.close = None
            o.calls.append('out:%s' % '/'.join('%08x' % bits(v) for v in o.read(out, '<3f')))
        current = o.pool()
        changed = ['%d=%s' % (i, current[i]) for i in range(COUNT) if current[i] != previous[i]]
        previous = current
        lines.append('op %s %s %s' % (op, args, frame_text(f)))
        lines.append('r ret=%d calls=%s g=%s pl=%s d=%s' % (ret, ','.join(o.calls) if o.calls else '-', o.statics(),
                                                         o.player(), ' '.join(changed) if changed else '-'))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('weapon', type=Path)
    parser.add_argument('melee', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--scenes', type=int, default=1500)
    args = parser.parse_args()
    o = PickupOracle(args.exe, args.weapon.read_bytes(), args.melee.read_bytes())
    rng = random.Random(0x457410)
    lines = []
    for number in range(args.scenes):
        run_scene(o, rng, number, lines)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='ascii')
    identity(args.exe, [args.weapon, args.melee], args.fixture, {}, None)
    print('pickups oracle: %d scenes, %d operations -> %s' % (args.scenes, sum(1 for l in lines if l.startswith('op ')),
                                                             args.fixture))


if __name__ == '__main__':
    main()
