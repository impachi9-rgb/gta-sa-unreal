"""CObject's twelve base operations, hash-pinned 1.0 US, x87 PC=24.

Only renderer endpoints and model/TXD resource retention are services. Reference registration,
rope lookup (including its trampoline) and both vector cross products execute original code.
No protection instructions are skipped. Fixtures remain build output.
"""
import random

from exe_oracle import ExeOracle, Fixture, bits, oracle_arguments, s32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_ESP

OBJ = ExeOracle.DATA
DUMMY, NODE, MODEL, MATRIX = OBJ + 0x1000, OBJ + 0x2000, OBJ + 0x3000, OBJ + 0x4000
ROPES = 0xB768B8


def main():
    args = oracle_arguments(__doc__, seed=172)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    events = []

    def renderer(code):
        def invoke(machine, arg):
            events.append(code)
            if code in (4, 7):
                assert machine.uc.reg_read(UC_X86_REG_ECX) == OBJ
        return invoke

    for address, code in ((0x6FFFE0, 1), (0x735D30, 2), (0x735C70, 3),
                          (0x533D30, 4), (0x534310, 7)):
        o.service(address, renderer(code))

    # Resource-retention services observe the *original* full-width lookup/argument and the
    # object's already-written fields. Their internal refcounts are outside this wrapper proof.
    model_arg = 0
    model_seen = 0

    def retain_model(machine, arg):
        assert machine.uc.reg_read(UC_X86_REG_ECX) == MODEL
        events.extend((8, model_seen, machine.read(OBJ + 0x14A, '<h')[0]))

    def retain_txd(machine, arg):
        events.extend((9, s32(arg(0)), machine.read(OBJ + 0x16A, '<h')[0],
                       machine.read(OBJ + 0x16C, '<I')[0]))

    o.service(0x4C4BA0, retain_model)
    o.service(0x731A00, retain_txd)

    # Pure observations: these functions are NOT replaced.
    def observe(uc, address, size, user):
        nonlocal model_seen
        sp = uc.reg_read(UC_X86_REG_ESP)
        if address == 0x59F33B:
            model_seen = s32(uc.reg_read(UC_X86_REG_EAX))
        elif address == 0x571B70:
            slot = o.read(sp + 4, '<I')[0]
            assert slot == OBJ + 0x170
            events.extend((5, uc.reg_read(UC_X86_REG_ECX), o.read(slot, '<I')[0]))
        elif address == 0x4C84B0:
            assert uc.reg_read(UC_X86_REG_ECX) == MODEL
            events.extend((6, o.read(OBJ + 0x14A, '<h')[0],
                           o.read(0xB4E47C, '<I')[0], *o.read(sp + 4, '<4I')))
        else:
            events.extend((10, o.read(sp + 4, '<I')[0]))

    for address in (0x59F33B, 0x571B70, 0x4C84B0, 0x556000):
        o.uc.hook_add(UC_HOOK_CODE, observe, begin=address, end=address)

    indices = [0, 1, 32767, 32768, 65535, 65536, 65537, -32768, -1, 0x7FFFFFFF, -0x80000000]
    float_edges = [0, 0x80000000, 1, 0x80000001, 0x3F800000, 0xBF800000,
                   0x7F7FFFFF, 0x7F800000, 0xFF800000, 0x7FC12345]
    with Fixture(args.fixture) as fixture:
        for case in range(1024):
            created = case & 255
            flags = rng.getrandbits(32)
            # Enumerate independent rendering gates, including a signed parent-model index.
            flags = (flags & ~0x02000280) | ((case & 1) << 25) | (((case >> 1) & 1) << 7) | (((case >> 2) & 1) << 9)
            if case >= 256:
                created = (2, 3, 4)[case % 3]
            physical, reset = rng.getrandbits(32), (0, 1, 2, 255)[case % 4]
            parent = (-1, 0, 1, 32767, -32768, -2)[(case // 4) % 6]
            texture, model_arg, txd = rng.getrandbits(32), indices[case % len(indices)], indices[(case // 3) % len(indices)]
            height = float_edges[case % len(float_edges)] if case < 100 else bits(rng.uniform(-100, 100))
            carried, rope_index = rng.getrandbits(32), case % 8
            colours = [rng.randrange(256) for _ in range(4)]
            inputs = [created, flags, physical, reset, parent, texture, model_arg, txd, height, carried, rope_index, *colours]
            o.zero(OBJ, 0x5000)
            o.write(OBJ + 0x13C, '<B', created)
            o.write(OBJ + 0x140, '<I', flags)
            o.write(OBJ + 0x40, '<I', physical)
            o.write(OBJ + 0x14A, '<h', parent)
            o.write(OBJ + 0x14C, '<4B', *colours)
            o.write(OBJ + 0x16C, '<I', texture ^ 0xFFFFFFFF)
            # A live dummy and a free reference node let RegisterReference execute unchanged.
            o.write(DUMMY + 0x36, '<B', 5)
            o.write(0xBA1768, '<I', NODE)
            o.write((0xA9B0C8 + 4 * model_arg) & 0xFFFFFFFF, '<I', MODEL)
            o.write((0xA9B0C8 + 4 * parent) & 0xFFFFFFFF, '<I', MODEL)
            o.zero(ROPES, 8 * 0x328)
            # Active nonmatching entries surround the matching rope in each of eight slots.
            for index in range(8):
                o.write(ROPES + index * 0x328 + 0x300, '<I', OBJ + 4)
                o.write(ROPES + index * 0x328 + 0x325, '<B', 1)
            o.write(ROPES + rope_index * 0x328 + 0x300, '<I', OBJ)
            o.write(ROPES + rope_index * 0x328 + 0x318, '<II', carried, bits(0.25))
            o.write(0xB4E47C, '<I', 0x12345678)
            events.clear()
            deletion = o.call(0x59F120, this=OBJ) & 255
            target = o.call(0x59F320, this=OBJ) & 255
            o.call(0x553E10, reset, this=OBJ)
            o.call(0x59F110, this=OBJ)
            o.call(0x59F160, DUMMY, this=OBJ)
            assert o.read(DUMMY + 0x24, '<I')[0] == NODE
            assert o.read(NODE + 4, '<I')[0] == OBJ + 0x170
            o.call(0x59F180, this=OBJ)
            renderer_texture = o.read(0xB4E47C, '<I')[0]
            o.call(0x59F330, model_arg, this=OBJ)
            o.call(0x59F350, texture, txd, this=OBJ)
            before = o.call_float(0x59F380, this=OBJ)
            o.call(0x59F3A0, height, this=OBJ)
            carried_result = o.call(0x59F3C0, this=OBJ)
            after = o.read(ROPES + rope_index * 0x328 + 0x31C, '<I')[0]
            outputs = [deletion, target, o.read(OBJ + 0x170, '<I')[0],
                       o.read(OBJ + 0x14A, '<h')[0], o.read(OBJ + 0x16A, '<h')[0],
                       o.read(OBJ + 0x16C, '<I')[0], renderer_texture, before, after, carried_result]
            fixture.emit('C', *inputs, *outputs, len(events), *events)

        for case in range(512):
            angle = [0.0, -0.0, 1.0, -1.0, 3.141592653589793, -3.141592653589793][case] if case < 6 else rng.uniform(-3.141592653589793, 3.141592653589793)
            words = [rng.getrandbits(32) for _ in range(16)]
            # General finite, non-unit right vectors; signed zero retained.
            for i in range(3):
                words[i] = bits((-0.0, 0.0, 1.0, -1.0)[(case + i) % 4]) if case < 16 else bits(rng.uniform(-4, 4))
            o.write(MATRIX, '<16I', *words)
            o.call(0x59F200, MATRIX, bits(angle))
            fixture.emit('M', bits(angle), *words, *o.read(MATRIX, '<16I'))
    print('object base operations: 1536 cases, 12 functions; original reference/rope/vector logic executes')


if __name__ == '__main__':
    main()
