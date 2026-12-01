"""Run the 1.0 US CMenuManager::DisplayHelperText (0x57E240) in Unicorn with no key given.

A synthetic CMenuManager holds the helper index (+0x1B18), its fading alpha (+0x1AEC), the page
(+0x15D) and the selected entry (+0x54); the entry's action byte is written into the page table
(0x8CE012 + page * 0xE2 + entry * 0x12), and the pause-mode clock (0xB7CB7C) and the time of the
last fade step (0xBA82A0) decide whether the alpha steps. CText::Get (0x6A0050) records the key,
CFont::SetColor (0x719430) the colour, the other CFont setters and PrintStringFromBottom are
skipped; CMenuManager::StretchY (0x573410) records the distances it is asked for (the last one is
how far above the bottom the text goes).

Fixture lines: `helper <index> <alpha> <page> <action> <step> = <key> <colour alpha> <bottom>
<index after> <alpha after>`, where <step> is 1 when the clock passed the last step by more than
10 ms and <bottom> is the float's bits in hex. Only generated fixture data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import Oracle
from prepare_ped_physics_oracle import EXE_HASH, bits
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

DISPLAY_HELPER_TEXT = 0x57E240
TEXT_GET = 0x6A0050
SET_COLOR = 0x719430
STRETCH_Y = 0x573410
SKIPPED = (0x719380, 0x719490, 0x719610, 0x719590, 0x71A820)   # SetScale, style, orientation, edge, print
PAGES = 0x8CE012
PAUSE_CLOCK, LAST_STEP = 0xB7CB7C, 0xBA82A0


class HelperOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.keys, self.colours, self.heights = [], [], []

        def ret(uc, value, pop):
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.reg_write(UC_X86_REG_EAX, value)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])

        def text_get(uc, *_):
            sp = uc.reg_read(UC_X86_REG_ESP)
            key, = struct.unpack('<I', uc.mem_read(sp + 4, 4))
            self.keys.append(bytes(uc.mem_read(key, 8)).split(b'\0')[0].decode())
            ret(uc, 0x7000, 4)

        def set_color(uc, *_):
            sp = uc.reg_read(UC_X86_REG_ESP)
            self.colours.append(bytes(uc.mem_read(sp + 4, 4)))
            ret(uc, 0, 0)

        def stretch_y(uc, *_):
            # Records the distance and lets the original run.
            sp = uc.reg_read(UC_X86_REG_ESP)
            self.heights.append(struct.unpack('<I', uc.mem_read(sp + 4, 4))[0])

        self.uc.hook_add(UC_HOOK_CODE, text_get, begin=TEXT_GET, end=TEXT_GET)
        self.uc.hook_add(UC_HOOK_CODE, set_color, begin=SET_COLOR, end=SET_COLOR)
        self.uc.hook_add(UC_HOOK_CODE, stretch_y, begin=STRETCH_Y, end=STRETCH_Y)
        for address in SKIPPED:
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, *_: ret(uc, 0, 0), begin=address, end=address)

    def put(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))


def prepare(args):
    o = HelperOracle(args.exe)
    menu = o.alloc(bytes(0x1C00))
    rng = random.Random(0x57E240)
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for _ in range(args.cases):
            helper = rng.choice([0, 0, 0, 1, 2, 3, 4, 5, 6, 7, -1, rng.randint(0, 8)])
            alpha = rng.choice([300, 255, 256, 2, 1, 3, 0, -5, rng.randint(-10, 310)])
            page = rng.choice([0, 5, 5, rng.randint(0, 44)])
            entry = rng.randint(0, 11)
            action = rng.choice([2, 3, 4, 5, 6, 7, 8, 9, 56, 57, 1, 0, rng.randint(0, 255)])
            step = rng.randrange(2)
            clock = rng.randint(6000, 10_000_000)
            last = clock - (rng.randint(11, 5000) if step else rng.randint(0, 10))
            o.put(menu + 0x1B18, '<i', helper)
            o.put(menu + 0x1AEC, '<i', alpha)
            o.put(menu + 0x15D, '<b', page)
            o.put(menu + 0x54, '<i', entry)
            o.put(PAGES + page * 0xE2 + entry * 0x12, '<B', action)
            o.put(PAUSE_CLOCK, '<I', clock)
            o.put(LAST_STEP, '<I', last)
            o.keys, o.colours, o.heights = [], [], []
            o.call(DISPLAY_HELPER_TEXT, 0, ecx=menu)
            key = o.keys[-1]
            colour = o.colours[-1][3]
            bottom = o.heights[-1]
            out.write(f'helper {helper} {alpha} {page} {action} {step} = {key} {colour} {bottom:08x} '
                      f'{o.read(menu + 0x1B18, "<i")[0]} {o.read(menu + 0x1AEC, "<i")[0]}\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86; original DisplayHelperText with CText::Get and CFont recorded'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} helper texts')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=5000)
    prepare(parser.parse_args())
