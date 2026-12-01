"""Run the 1.0 US sniper shot, mouse target and SpeedFX code in Unicorn and write a fixture for
tests/sniper_hud_behavior.cpp.

Executes, as original code:
  - CWeapon::FireSniper (0x73AAC0) with CBulletInfo::AddBullet (0x736010) and CVector::Normalise;
  - CBulletInfo::Update (0x7360D0) with Normalise, the vector operators and the CRT asin;
  - CPlayerPed::Compute3rdPersonMouseTarget (0x60B650);
  - CPlayerPed::DrawTriangleForMouseRecruitPed (0x60BA80) up to RwIm3DTransform;
  - CPostEffects::SpeedFX (0x7030A0) up to each DrawQuad.
Every call into another system (line tests, the occupant check, damage events, crimes,
effects, InflictDamage, ObjectDamage, forces, audio, events, the camera's target vector, the
groups, rand, render states) is a Python stub that returns the case's input and records its
arguments in order. Only generated data is written; no executable bytes are stored. Needs
unicorn and capstone.

Usage: python tools/prepare_sniper_hud_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import math
from pathlib import Path
import random
import struct

import prepare_vehicle_damage_oracle as base
from prepare_vehicle_damage_oracle import f32, fmt_f, RETURN, STACK, HEAP
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_FPCW

FIRE_SNIPER, UPDATE, MOUSE_TARGET, TRIANGLE, SPEED_FX = 0x73AAC0, 0x7360D0, 0x60B650, 0x60BA80, 0x7030A0
STUBS = RETURN + 0x3000
POOL = 0xC88740
NOW, TIME_STEP = 0xB7CB84, 0xB7CB5C
CAMERA_ACTIVE, CAM0 = 0xB6F081, 0xB6F19C        # Cams[0]: mode +0xC, look direction +0x28,
CAM_MODE, CAM_LOOK, CAM_FRONT, CAM_SOURCE = 0xB6F1A8, 0xB6F1C4, 0xB6F32C, 0xB6F338  # front, source
USE_MOUSE = 0xB6EC2E
MOON = 0x8D4B60
CAMERA_MATRIX, CAMERA_HEADING, CAMERA_PLACEMENT = 0xB6F03C, 0xB6F038, 0xB6F02C
RW_ENGINE = 0xC97B24
IM3D_VERTICES = 0xC4D958
IMF_UV = 0xC40164
QUAD_UV = (0xC401EC, 0xC401F0, 0xC40208, 0xC4020C, 0xC40224, 0xC40228, 0xC40240, 0xC40244)


def vec_hex(v):
    return ' '.join(fmt_f(c) for c in v)


class Oracle(base.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        handlers = {
            # FireSniper.
            0x743C60: self.weapon_info,
            0x53FB70: lambda uc: self.ret(uc, 0x7700 + self.arg(uc, 0), 0),
            0x53F9A0: self.shake,
            0x50A970: lambda uc: self.log(uc, f"camshake {fmt_f(self.arg(uc, 1, '<f'))}", 0),
            0x532010: lambda uc: self.log(uc, f"crime {self.arg(uc, 0)} {self.id_of(self.arg(uc, 1))} "
                                              f"{self.id_of(self.arg(uc, 2))}", 0),
            0x4AC610: self.gun_shot,
            0x4ABA50: lambda uc: self.ret(uc, self.event_group, 0),
            0x4AB420: lambda uc: self.log(uc, 'eventadd', 8),
            0x4B1FD0: self.whizzed,
            0x602590: lambda uc: self.log(uc, f"interesting {self.arg(uc, 0)} {self.id_of(self.arg(uc, 1))}", 8),
            0x4B2070: lambda uc: self.ret(uc, 0, 0),
            0x4AC720: lambda uc: self.ret(uc, 0, 0),
            # Update.
            0x5E4220: lambda uc: self.ret(uc, int(self.valid.get(uc.reg_read(UC_X86_REG_ECX), True)), 0),
            0x73F480: self.occupant,
            0x5DEF60: self.local_direction,
            0x73A530: lambda uc: self.log(uc, f"damage {self.id_of(self.arg(uc, 0))} {self.id_of(self.arg(uc, 1))} "
                                              f"{self.arg(uc, 2)} {self.arg(uc, 3, '<i')} {self.arg(uc, 4) & 0xFF} "
                                              f"{self.arg(uc, 5) & 0xFF}", 0),
            0x56D230: lambda uc: self.ret(uc, int(self.case['blood']), 0),
            0x49EB00: lambda uc: self.log(uc, f"blood {self.arg(uc, 2)} {fmt_f(self.arg(uc, 3, '<f'))}", 0x10),
            0x4D6A70: lambda uc: self.ret(uc, self.assoc if self.case['assoc800'] else 0, 0),
            0x4D4610: self.blend,
            0x4CEA80: lambda uc: self.ret(uc, 0, 4),
            0x49F300: lambda uc: self.log(uc, 'tyrefx', 8),
            0x6D7C90: lambda uc: self.log(uc, f"inflict {self.id_of(uc.reg_read(UC_X86_REG_ECX))} "
                                              f"{self.id_of(self.arg(uc, 0))} {self.arg(uc, 1)} "
                                              f"{fmt_f(self.arg(uc, 2, '<f'))}", 0x18),
            0x53A050: lambda uc: self.log(uc, f"fire {self.id_of(self.arg(uc, 0))} {self.id_of(self.arg(uc, 1))}", 0x18),
            0x420D40: lambda uc: self.ret(uc, int(self.case['visible']), 8),
            0x59F0C0: lambda uc: self.ret_float(uc, f32(0.25 + 0.01 * (self.arg(uc, 0) & 0xFF))),
            0x49F3D0: lambda uc: self.log(uc, f"impactfx {self.arg(uc, 2) & 0xFF} {self.arg(uc, 3)} "
                                              f"{fmt_f(self.arg(uc, 4, '<f'))}", 0x14),
            0x5A0D90: lambda uc: self.log(uc, f"objectdamage {self.id_of(uc.reg_read(UC_X86_REG_ECX))} "
                                              f"{fmt_f(self.arg(uc, 0, '<f'))} {self.id_of(self.arg(uc, 3))} "
                                              f"{self.arg(uc, 4)}", 0x14),
            0x4633E0: lambda uc: self.ret(uc, int(self.static.get(uc.reg_read(UC_X86_REG_ECX), False)), 0),
            0x542800: lambda uc: self.ret(uc, 0, 0),
            0x5429F0: self.move_force,
            0x506EC0: lambda uc: self.log(uc, f"bullethit {self.id_of(self.arg(uc, 0))} {self.arg(uc, 1) & 0xFF} "
                                              f"{fmt_f(self.arg(uc, 3, '<f'))}", 0x10),
            0x71C0D0: lambda uc: self.log(uc, f"glass {self.id_of(self.arg(uc, 0))}", 0),
            0x6C6890: self.heli,
            STUBS + 0x10: self.burst,
            STUBS + 0x20: self.set_static,
            # Compute3rdPersonMouseTarget.
            0x5E6580: lambda uc: self.ret(uc, self.case.get('skill', 1), 0),
            0x514970: self.target_vector,
            0x5E0170: lambda uc: self.ret(uc, int(self.alive.get(uc.reg_read(UC_X86_REG_ECX), False)), 0),
            0x5631C0: lambda uc: self.ret(uc, 0, 0),
            0x571A00: lambda uc: self.ret(uc, 0, 4),
            0x571B70: lambda uc: self.ret(uc, 0, 4),
            0x600C60: lambda uc: self.ret(uc, int(self.case['seeing']), 4),
            STUBS + 0x30: lambda uc: self.ret(uc, self.case['taskType'], 0),
            0x5EFFE0: lambda uc: self.log(uc, f"say {self.arg(uc, 0)}", 0x18),
            0x5F7E80: lambda uc: self.ret(uc, self.group if self.case['group'] else 0, 0),
            0x5F7F40: lambda uc: self.ret(uc, int(self.case['sameGroup']), 0),
            0x4B5620: lambda uc: self.ret(uc, self.alloc(0x40), 0),
            0x4B0700: lambda uc: self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 4),
            0x4ADFD0: lambda uc: self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 8),
            0x5F7470: lambda uc: self.log(uc, 'groupevent', 4),
            0x4AE070: lambda uc: self.ret(uc, 0, 0),
            0x4B07B0: lambda uc: self.ret(uc, 0, 0),
            # The triangle and SpeedFX.
            STUBS + 0x40: lambda uc: self.ret(uc, 1, 0),   # RwRenderStateSet / Get
            0x7EF450: self.im3d,
            0x700CC0: lambda uc: self.ret(uc, 0, 0),
            0x700D70: lambda uc: self.ret(uc, 0, 0),
            0x700E00: lambda uc: self.ret(uc, 0, 0),
            0x821B1E: self.rand,
            0x700EC0: self.quad,
            0x56BA00: self.line_of_sight,
        }
        for address, handler in handlers.items():
            if address >= STUBS:
                self.uc.mem_write(address, b'\xC3')
            if address not in self.stubs:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler
        self.stubs[0x56E210] = lambda uc: self.ret(uc, self.player, 0)
        # RwEngineInstance: the render state functions at +0x20 (set) and +0x24 (get).
        self.top = HEAP + 0x80000
        table = self.alloc(0x100)
        self.write(table + 0x20, '<I', STUBS + 0x40)
        self.write(table + 0x24, '<I', STUBS + 0x40)
        self.write(RW_ENGINE, '<I', table)
        self.fixed_top = self.top

    # --- common ---
    def reset(self, c):
        self.case, self.top, self.events, self.ids = c, HEAP, [], {0: -1}
        self.valid, self.static, self.alive, self.rand_index = {}, {}, {}, 0
        self.event_group = self.alloc(0x40)
        self.assoc = self.alloc(0x40)
        self.group = self.alloc(0x100)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)

    def log(self, uc, text, pop):
        self.events.append(text)
        self.ret(uc, 0, pop)

    def id_of(self, address):
        return self.ids.get(address, -9)

    def run(self, start, ecx, *args):
        self.write(STACK, '<I' + 'I' * len(args), RETURN, *args)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.emu_start(start, RETURN, count=3_000_000)

    def weapon_info(self, uc):
        self.ret(uc, self.info_std if self.arg(uc, 1) == 1 else self.info_skill, 0)

    def make_info(self, fire, rng, flags, damage):
        info = self.alloc(0x80)
        self.write(info, '<I', fire)
        self.write(info + 4, '<f', rng)
        self.write(info + 0x18, '<I', flags)
        self.write(info + 0x22, '<h', damage)
        return info

    def entity(self, e, ident):
        address = self.alloc(0x900)
        self.ids[address] = ident
        vtable = self.alloc(0x200)
        self.write(vtable + 0xB0, '<I', STUBS + 0x10)
        self.write(vtable + 0x10, '<I', STUBS + 0x20)
        self.write(address, '<I', vtable)
        self.write(address + 4, '<3f', *e['position'])
        self.write(address + 0x18, '<I', self.alloc(0x40))
        self.write(address + 0x22, '<h', e['model'])
        self.write(address + 0x36, '<B', e['type'])
        self.write(address + 0x40, '<I', e['physical'])
        self.write(address + 0x12C, '<f', e['brightness'])
        self.write(address + 0x530, '<I', e['pedState'])
        self.write(address + 0x598, '<I', e['pedType'])
        self.write(address + 0x540, '<f', e['health'])
        self.write(address + 0x544, '<f', e['maxHealth'])
        if e['type'] == 4:
            self.write(address + 0x144, '<B', e['effect'])
            info = self.alloc(0x80)
            self.write(info + 0x48, '<I', e['breakMode'])
            self.write(info + 0x34, '<f', e['smash'])
            self.write(info + 0x18, '<f', e['colMult'])
            self.write(info + 0x14, '<f', e['uproot'])
            self.write(address + 0x160, '<I', info)
        self.static[address] = e['static']
        return address

    # --- FireSniper ---
    def shake(self, uc):
        self.events.append(f"shake {uc.reg_read(UC_X86_REG_ECX) - 0x7700} {self.arg(uc, 0)} {self.arg(uc, 1)} "
                           f"{fmt_f(self.arg(uc, 2, '<f'))} {fmt_f(self.arg(uc, 3, '<f'))} {fmt_f(self.arg(uc, 4, '<f'))}")
        self.ret(uc, 0, 0x14)

    def gun_shot(self, uc):
        firer = self.arg(uc, 0)
        start = [self.arg(uc, 1 + i, '<f') for i in range(3)]
        end = [self.arg(uc, 4 + i, '<f') for i in range(3)]
        self.events.append(f"gunshot {self.id_of(firer)} {vec_hex(start)} {vec_hex(end)} {self.arg(uc, 7) & 0xFF}")
        self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 0x20)

    def whizzed(self, uc):
        start = self.read(self.arg(uc, 1), '<3f')
        end = self.read(self.arg(uc, 2), '<3f')
        self.events.append(f"whizz {self.id_of(self.arg(uc, 0))} {vec_hex(start)} {vec_hex(end)} {self.arg(uc, 3) & 0xFF}")
        self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 0x10)

    def fire_sniper(self, c):
        self.reset(c)
        self.info_std = self.info_skill = self.make_info(0, 0.0, 0, c['damage'])
        firer = self.entity(c['firer'], 1)
        if c['firer']['type'] == 2 and c['driver']:
            driver = self.entity(dict(c['firer'], type=3), 2)
            self.write(firer + 0x460, '<I', driver)
        self.player = firer if c['firerIsPlayer'] else self.entity(dict(c['firer'], type=3), 3)
        self.write(self.player + 0x14, '<I', 0)
        self.write(CAMERA_ACTIVE, '<B', 0)
        self.write(CAM_MODE, '<h', c['camMode'])
        self.write(CAM_FRONT, '<3f', *c['front'])
        self.write(CAM_SOURCE, '<3f', *c['source'])
        self.write(MOON, '<i', c['moon'])
        self.write(NOW, '<I', c['now'])
        for i in range(8):
            self.write(POOL + i * 0x2C + 0xC, '<B', int(c['busy'][i]))
        weapon = self.alloc(0x20)
        self.write(weapon, '<I', c['weapon'])
        self.run(FIRE_SNIPER, weapon, firer)
        result = self.uc.reg_read(base.UC_X86_REG_EAX) & 0xFF
        out = [f'ret {result}', f"moon {self.read(MOON, '<i')[0]}"]
        for i in range(8):
            if not c['busy'][i] and self.read(POOL + i * 0x2C + 0xC, '<B')[0]:
                t, cr, dt = self.read(POOL + i * 0x2C, '<IIf')
                pos = self.read(POOL + i * 0x2C + 0x10, '<3f')
                vel = self.read(POOL + i * 0x2C + 0x1C, '<3f')
                dmg, = self.read(POOL + i * 0x2C + 0x28, '<h')
                out.append(f'bullet {i} {t} {self.id_of(cr)} {fmt_f(dt)} {vec_hex(pos)} {vec_hex(vel)} {dmg}')
        for i in range(8):
            self.write(POOL + i * 0x2C + 0xC, '<B', 0)
        return out + self.events

    # --- Update ---
    def line_of_sight(self, uc):
        if self.case['kind'] == 'mouse':
            return self.mouse_line(uc)
        start, end = self.read(self.arg(uc, 0), '<3f'), self.read(self.arg(uc, 1), '<3f')
        self.events.append(f'los {vec_hex(start)} {vec_hex(end)} {self.id_of(self.read(0xB7CD68, "<I")[0])}')
        hits = self.case['hits']
        hit = hits[self.los_index] if self.los_index < len(hits) else None
        self.los_index += 1
        self.write(self.arg(uc, 3), '<I', 0)
        if hit is None:
            self.ret(uc, 0, 0)
            return
        colpoint = self.arg(uc, 2)
        self.write(colpoint, '<3f', *hit['point'])
        self.write(colpoint + 0x10, '<3f', *hit['normal'])
        self.write(colpoint + 0x20, '<BBBBBB', 0, 0, 0, hit['surface'], hit['piece'], hit['lighting'])
        self.write(self.arg(uc, 3), '<I', self.entities[hit['entity']])
        self.ret(uc, 1, 0)

    def occupant(self, uc):
        hit = self.case['hits'][self.los_index - 1]
        swap = hit.get('occupant')
        self.events.append(f'occupant {self.arg(uc, 2)}')
        if swap is not None:
            self.write(self.arg(uc, 0), '<I', self.entities[swap['entity']])
            self.write(self.arg(uc, 1), '<3f', *swap['point'])
        self.ret(uc, 0, 0)

    def local_direction(self, uc):
        x, y = self.read(self.arg(uc, 0), '<2f')
        self.events.append(f'localdir {fmt_f(x)} {fmt_f(y)}')
        self.ret(uc, self.case['direction'], 4)

    def blend(self, uc):
        self.events.append(f'blend {self.arg(uc, 1)} {self.arg(uc, 2)} {fmt_f(self.arg(uc, 3, "<f"))}')
        self.ret(uc, self.assoc, 0)

    def burst(self, uc):
        self.events.append(f"burst {self.id_of(uc.reg_read(UC_X86_REG_ECX))} {self.arg(uc, 0) & 0xFF} {self.arg(uc, 1) & 0xFF}")
        self.ret(uc, 0, 8)

    def set_static(self, uc):
        self.events.append(f"notstatic {self.id_of(uc.reg_read(UC_X86_REG_ECX))} {self.arg(uc, 0) & 0xFF}")
        self.static[uc.reg_read(UC_X86_REG_ECX)] = bool(self.arg(uc, 0) & 0xFF)
        self.ret(uc, 0, 4)

    def move_force(self, uc):
        force = [self.arg(uc, i, '<f') for i in range(3)]
        self.events.append(f"moveforce {self.id_of(uc.reg_read(UC_X86_REG_ECX))} {vec_hex(force)}")
        self.ret(uc, 0, 0xC)

    def heli(self, uc):
        start, end = self.read(self.arg(uc, 0), '<3f'), self.read(self.arg(uc, 1), '<3f')
        self.events.append(f'heli {vec_hex(start)} {vec_hex(end)}')
        self.ret(uc, 0, 0)

    def update(self, c):
        self.reset(c)
        self.los_index = 0
        self.entities = []
        for i, e in enumerate(c['entities']):
            self.entities.append(self.entity(e, 10 + i))
        creators = []
        for i, b in enumerate(c['bullets']):
            cr = b['creator']
            if cr is None:
                creators.append(0)
                continue
            address = self.entity(cr, 100 + i)
            self.valid[address] = cr['valid']
            if cr['attached'] is not None:
                self.write(address + 0xFC, '<I', self.entities[cr['attached']])
            if cr['playerData']:
                data = self.alloc(0x200)
                self.write(data + 0x9C, '<i', -1)
                self.write(address + 0x480, '<I', data)
            creators.append(address)
        for i in range(8):
            slot = POOL + i * 0x2C
            self.write(slot, '<IIfB', 0, 0, 0.0, 0)
            if i < len(c['bullets']):
                b = c['bullets'][i]
                self.write(slot, '<IIfB', b['type'], creators[i], b['destroy'], int(b['active']))
                self.write(slot + 0x10, '<3f', *b['position'])
                self.write(slot + 0x1C, '<3f', *b['velocity'])
                self.write(slot + 0x28, '<h', b['damage'])
        self.write(NOW, '<I', c['now'])
        self.write(TIME_STEP, '<f', c['step'])
        self.run(UPDATE, 0)
        out = []
        for i in range(len(c['bullets'])):
            slot = POOL + i * 0x2C
            t, cr, dt, active = self.read(slot, '<IIfB')
            pos = self.read(slot + 0x10, '<3f')
            out.append(f'slot {i} {self.id_of(cr)} {active} {vec_hex(pos)}')
            if c['bullets'][i]['creator'] is not None and c['bullets'][i]['creator']['playerData']:
                data, = self.read(creators[i] + 0x480, '<I')
                last, = self.read(data + 0x9C, '<i')
                if last != -1:
                    out.append(f'lastbuilding {i} {last}')
        for i in range(8):
            self.write(POOL + i * 0x2C + 0xC, '<B', 0)
        return out + self.events

    # --- Compute3rdPersonMouseTarget ---
    def target_vector(self, uc):
        rng = self.arg(uc, 0, '<f')
        pos = [self.arg(uc, 1 + i, '<f') for i in range(3)]
        self.events.append(f'targetvector {fmt_f(rng)} {vec_hex(pos)}')
        self.write(self.arg(uc, 4), '<3f', *self.case['vecSource'])
        self.write(self.arg(uc, 5), '<3f', *self.case['vecTarget'])
        self.ret(uc, 0, 0x18)

    def mouse_line(self, uc):
        start, end = self.read(self.arg(uc, 0), '<3f'), self.read(self.arg(uc, 1), '<3f')
        args = [self.arg(uc, 4 + i) & 0xFF for i in range(8)]
        self.events.append(f'los {vec_hex(start)} {vec_hex(end)} {" ".join(map(str, args))} '
                           f'{self.id_of(self.read(0xB7CD68, "<I")[0])} {self.read(0xB7CD6F, "<B")[0]}')
        self.write(self.arg(uc, 3), '<I', 0)
        hit = self.case['hit']
        if hit == 'none':
            self.ret(uc, 0, 0)
            return
        self.write(self.arg(uc, 3), '<I', self.player if hit == 'player' else self.target)
        self.ret(uc, 1, 0)

    def mouse(self, c):
        self.reset(c)
        self.player = self.entity(c['playerEntity'], 1)
        self.target = self.entity(c['targetEntity'], 2)
        self.alive[self.target] = c['alive']
        self.alive[self.player] = True
        old = self.entity(c['targetEntity'], 3) if c['oldTarget'] else 0
        self.write(self.player + 0x79C, '<I', old)
        self.write(self.player + 0x7A0, '<I', c['keepUntil'])
        self.write(self.player + 0x718, '<b', 2)
        self.write(self.player + 2 * 0x1C + 0x5A0, '<I', c['weapon'])
        intelligence = self.alloc(0x200)
        self.write(self.target + 0x47C, '<I', intelligence)
        if c['taskSlot'] >= 0:
            task = self.alloc(0x20)
            vtable = self.alloc(0x40)
            self.write(vtable + 0x10, '<I', STUBS + 0x30)
            self.write(task, '<I', vtable)
            self.write(intelligence + 4 + 4 * c['taskSlot'], '<I', task)
        self.info_std = self.make_info(c['stdFire'], c['range'], c['flags'], 0)
        self.info_skill = self.make_info(c['stdFire'], c['range'], c['flags'], 0)
        self.write(USE_MOUSE, '<B', int(c['useMouse']))
        self.write(CAMERA_ACTIVE, '<B', 0)
        self.write(CAM_FRONT, '<3f', *c['front'])
        self.write(CAM_SOURCE, '<3f', *c['source'])
        self.write(NOW, '<I', c['now'])
        self.run(MOUSE_TARGET, self.player, int(c['notMelee']))
        ped, = self.read(self.player + 0x79C, '<I')
        keep, = self.read(self.player + 0x7A0, '<I')
        return [f'target {self.id_of(ped)} {keep}'] + self.events

    # --- the triangle ---
    def im3d(self, uc):
        for i in range(3):
            v = self.read(IM3D_VERTICES + i * 0x24, '<3f')
            colour, = self.read(IM3D_VERTICES + i * 0x24 + 0x18, '<I')
            self.events.append(f'vertex {vec_hex(v)} {colour:08x}')
        self.ret(uc, 0, 0)

    def triangle(self, c):
        self.reset(c)
        self.player = self.entity(c['playerEntity'], 1)
        target = self.entity(c['targetEntity'], 2)
        self.write(self.player + 0x79C, '<I', target)
        if c['hasMatrix']:
            matrix = self.alloc(0x48)
            self.write(matrix, '<3f', *c['right'])
            self.write(matrix + 0x30, '<3f', *c['camera'])
            self.write(CAMERA_MATRIX, '<I', matrix)
        else:
            self.write(CAMERA_MATRIX, '<I', 0)
            self.write(CAMERA_HEADING, '<f', c['heading'])
            self.write(CAMERA_PLACEMENT, '<3f', *c['camera'])
        self.run(TRIANGLE, self.player)
        return list(self.events)

    # --- SpeedFX ---
    def rand(self, uc):
        value = self.case['rands'][self.rand_index]
        self.rand_index += 1
        self.ret(uc, value, 0)

    def quad(self, uc):
        uv = [self.read(a, '<f')[0] for a in QUAD_UV]
        self.events.append(f"quad {' '.join(fmt_f(v) for v in uv)} {self.arg(uc, 7) & 0xFF}")
        self.ret(uc, 0, 0)

    def speed_fx(self, c):
        self.reset(c)
        self.write(CAMERA_ACTIVE, '<B', 0)
        self.write(CAM_LOOK, '<i', c['look'])
        self.write(IMF_UV, '<4f', *c['uvRect'])
        self.run(SPEED_FX, 0, struct.unpack('<I', struct.pack('<f', c['speed']))[0])
        return list(self.events)


def unit(rng):
    while True:
        v = [rng.uniform(-1, 1) for _ in range(3)]
        n = math.sqrt(sum(c * c for c in v))
        if n > 0.1:
            return tuple(f32(c / n) for c in v)


def near(rng, around, r):
    return tuple(f32(around[i] + rng.uniform(-r, r)) for i in range(3))


def random_entity(rng, kind, around):
    return {
        'type': kind, 'position': near(rng, around, rng.choice([0.5, 3.0, 30.0])),
        'model': rng.choice([400, 1000, 3000, -1]), 'physical': rng.choice([0, 0, 4, 0x20, 0x84]),
        'brightness': f32(rng.uniform(0, 1)), 'pedState': rng.choice([1, 0x36, 0x37, 7, 0x32]),
        'pedType': rng.choice([0, 1, 4, 6, 7, 7, 8]), 'health': f32(rng.choice([100.0, 0.0, -5.0, 50.0, 150.0, 33.3])),
        'maxHealth': f32(rng.choice([100.0, 176.0, 50.0])),
        'effect': rng.choice([0, 1, 20, 199, 200, 202]), 'breakMode': rng.choice([0, 1, 2]),
        'smash': f32(rng.uniform(0, 3)), 'colMult': f32(rng.choice([0.2, 0.5, 1.0, 99.9, 100.0])),
        'uproot': f32(rng.choice([0.0, -1.0, 50.0])), 'static': rng.random() < 0.6,
    }


ENTITY_FIELDS = ['type', 'position', 'model', 'physical', 'brightness', 'pedState', 'pedType', 'health', 'maxHealth',
                 'effect', 'breakMode', 'smash', 'colMult', 'uproot', 'static']
FLOATS = {'brightness', 'health', 'maxHealth', 'smash', 'colMult', 'uproot'}


def format_entity(e):
    out = []
    for name in ENTITY_FIELDS:
        v = e[name]
        if name == 'position':
            out.append(vec_hex(v))
        elif name in FLOATS:
            out.append(fmt_f(v))
        else:
            out.append(str(int(v)))
    return ' '.join(out)


def fire_case(rng):
    firer = random_entity(rng, rng.choice([3, 3, 3, 2]), (0, 0, 0))
    firer['pedType'] = rng.choice([0, 0, 1, 4, 7])
    front = unit(rng) if rng.random() < 0.8 else (f32(rng.uniform(-0.05, 0.05)), f32(-0.99), f32(0.14))
    if rng.random() < 0.05:
        front = (0.0, 0.0, 0.0)
    return {
        'kind': 'fire', 'firer': firer, 'firerIsPlayer': rng.random() < 0.8, 'driver': rng.random() < 0.5,
        'camMode': rng.choice([7, 7, 4, 53, 0x22, 0x2E, 8, 0x33, 0x2A, 0x27, 0x28, 0x34, 46]),
        'front': front, 'source': tuple(f32(rng.uniform(-2000, 2000)) for _ in range(2)) + (f32(rng.uniform(0, 80)),),
        'moon': rng.randrange(8), 'now': rng.choice([0, 1000, 123456, 0x7FFFFE00, 0xFFFFFF00]),
        'weapon': rng.choice([34, 34, 34, 23, 17, 33]), 'damage': rng.choice([125, 40, -3]),
        'busy': [rng.random() < 0.3 for _ in range(8)],
    }


def format_fire(c):
    return ' '.join(str(x) for x in [
        format_entity(c['firer']), int(c['firerIsPlayer']), int(c['driver']), c['camMode'], vec_hex(c['front']),
        vec_hex(c['source']), c['moon'], c['now'], c['weapon'], c['damage'], ''.join(str(int(b)) for b in c['busy'])])


def update_case(rng):
    entities = [random_entity(rng, rng.choice([1, 2, 3, 3, 4, 4, 5]), (0, 0, 0)) for _ in range(rng.randrange(1, 4))]
    bullets = []
    for _ in range(rng.randrange(1, 5)):
        creator = None
        if rng.random() < 0.85:
            creator = random_entity(rng, rng.choice([3, 3, 2]), (0, 0, 0))
            creator['valid'] = rng.random() < 0.9
            creator['attached'] = rng.randrange(len(entities)) if rng.random() < 0.2 else None
            creator['playerData'] = creator['type'] == 3 and rng.random() < 0.7
        position = tuple(f32(rng.uniform(-3100, 3100) if rng.random() < 0.1 else rng.uniform(-100, 100))
                         for _ in range(2)) + (f32(rng.uniform(0, 50)),)
        bullets.append({'type': rng.choice([34, 34, 34, 37, 22]), 'creator': creator,
                        'destroy': f32(rng.choice([500.0, 1500.0, 2000.0, 999.0])), 'active': rng.random() < 0.85,
                        'position': position, 'velocity': tuple(f32(16 * c) for c in unit(rng)),
                        'damage': rng.choice([125, 40, -7])})
    hits = []
    for _ in bullets:
        if rng.random() < 0.3:
            hits.append(None)
            continue
        hit = {'point': near(rng, (0, 0, 0), 20), 'normal': unit(rng), 'surface': rng.randrange(180),
               'piece': rng.choice([0, 3, 9, 13, 14, 16, 17]), 'lighting': rng.randrange(256),
               'entity': rng.randrange(len(entities))}
        if rng.random() < 0.15:
            hit['occupant'] = {'entity': rng.randrange(len(entities)), 'point': near(rng, (0, 0, 0), 20)}
        hits.append(hit)
    return {'kind': 'update', 'entities': entities, 'bullets': bullets, 'hits': hits,
            'now': rng.choice([0, 999, 1000, 1001, 1500, 2500, 0x80000100]),
            'step': f32(rng.choice([1.0, 1.6666666, 0.5, 2.5])), 'blood': rng.random() < 0.8,
            'visible': rng.random() < 0.7, 'direction': rng.randrange(4), 'assoc800': rng.random() < 0.5}


def format_update(c):
    parts = [str(len(c['entities']))] + [format_entity(e) for e in c['entities']] + [str(len(c['bullets']))]
    for b in c['bullets']:
        cr = b['creator']
        parts.append(str(b['type']))
        if cr is None:
            parts.append('0')
        else:
            parts.append('1 ' + format_entity(cr) + f" {int(cr['valid'])} "
                         f"{-1 if cr['attached'] is None else cr['attached']} {int(cr['playerData'])}")
        parts += [fmt_f(b['destroy']), str(int(b['active'])), vec_hex(b['position']), vec_hex(b['velocity']),
                  str(b['damage'])]
    parts.append(str(len(c['hits'])))
    for h in c['hits']:
        if h is None:
            parts.append('0')
            continue
        parts += ['1', vec_hex(h['point']), vec_hex(h['normal']), str(h['surface']), str(h['piece']),
                  str(h['lighting']), str(h['entity'])]
        if 'occupant' in h:
            parts += ['1', str(h['occupant']['entity']), vec_hex(h['occupant']['point'])]
        else:
            parts.append('0')
    parts += [str(c['now']), fmt_f(c['step']), str(int(c['blood'])), str(int(c['visible'])), str(c['direction']),
              str(int(c['assoc800']))]
    return ' '.join(parts)


def mouse_case(rng):
    player = random_entity(rng, 3, (0, 0, 0))
    target = random_entity(rng, 3, (0, 0, 0))
    return {
        'kind': 'mouse', 'playerEntity': player, 'targetEntity': target, 'alive': rng.random() < 0.8,
        'oldTarget': rng.random() < 0.4, 'keepUntil': rng.choice([0, 500, 1500, 0xFFFFFFF0]),
        'weapon': rng.choice([22, 23, 24, 30, 31, 34, 5]), 'taskSlot': rng.choice([-1, 0, 1, 2]),
        'taskType': rng.choice([0x259, 0x259, 400, 1000]), 'stdFire': rng.choice([1, 1, 0]),
        'range': f32(rng.choice([35.0, 50.0, 100.0, 0.0])), 'flags': rng.choice([1, 1, 0, 0x21]),
        'useMouse': rng.random() < 0.9, 'notMelee': rng.random() < 0.8, 'front': unit(rng),
        'source': near(rng, player['position'], 5), 'now': rng.choice([0, 1000, 1499, 1501, 60000]),
        'seeing': rng.random() < 0.8, 'group': rng.random() < 0.3, 'sameGroup': rng.random() < 0.4,
        'vecSource': near(rng, (0, 0, 0), 10), 'vecTarget': near(rng, (0, 0, 0), 60),
        'hit': rng.choice(['none', 'player', 'ped', 'ped', 'ped']), 'skill': rng.choice([0, 1, 2]),
    }


def format_mouse(c):
    return ' '.join(str(x) for x in [
        format_entity(c['playerEntity']), format_entity(c['targetEntity']), int(c['alive']), int(c['oldTarget']),
        c['keepUntil'], c['weapon'], c['taskSlot'], c['taskType'], c['stdFire'], fmt_f(c['range']), c['flags'],
        int(c['useMouse']), int(c['notMelee']), vec_hex(c['front']), vec_hex(c['source']), c['now'], int(c['seeing']),
        int(c['group']), int(c['sameGroup']), vec_hex(c['vecSource']), vec_hex(c['vecTarget']),
        {'none': 0, 'player': 1, 'ped': 2}[c['hit']], c['skill']])


def triangle_case(rng):
    player = random_entity(rng, 3, (0, 0, 0))
    target = random_entity(rng, 3, player['position'])
    target['position'] = near(rng, player['position'], rng.choice([2.0, 15.0, 80.0]))
    return {'kind': 'triangle', 'playerEntity': player, 'targetEntity': target, 'hasMatrix': rng.random() < 0.8,
            'right': unit(rng), 'camera': near(rng, player['position'], 6), 'heading': f32(rng.uniform(-4, 4))}


def format_triangle(c):
    return ' '.join(str(x) for x in [format_entity(c['playerEntity']), format_entity(c['targetEntity']),
                                     int(c['hasMatrix']), vec_hex(c['right']), vec_hex(c['camera']),
                                     fmt_f(c['heading'])])


def speed_case(rng):
    return {'kind': 'speed', 'speed': f32(rng.choice([0.0, 0.59, 0.6, 0.65, 0.7, 0.8, 0.9, 0.93, 0.95, 0.96, 1.0, 1.5,
                                                      rng.uniform(0, 1.3)])),
            'look': rng.choice([0, 1, 2, 3, 3]),
            'uvRect': (0.0, 0.0, f32(rng.choice([0.625, 1.0, 0.75, 0.9375])), f32(rng.choice([0.703125, 1.0, 0.5859375]))),
            'rands': [rng.randrange(32768) for _ in range(2)]}


def format_speed(c):
    return f"{fmt_f(c['speed'])} {c['look']} {vec_hex(c['uvRect'])} {c['rands'][0]} {c['rands'][1]}"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261117)
    parser.add_argument('--cases', type=int, default=2000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    kinds = [('fire', fire_case, format_fire, oracle.fire_sniper),
             ('update', update_case, format_update, oracle.update),
             ('mouse', mouse_case, format_mouse, oracle.mouse),
             ('triangle', triangle_case, format_triangle, oracle.triangle),
             ('speed', speed_case, format_speed, oracle.speed_fx)]
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# sniper hud oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for name, make, fmt, run in kinds:
            for _ in range(args.cases):
                c = make(rng)
                events = run(c)
                out.write(f'{name} {fmt(c)} = ' + '; '.join(events) + '\n')
    print(f'sniper hud oracle: {args.cases} cases of each kind -> {args.fixture}')


if __name__ == '__main__':
    main()
