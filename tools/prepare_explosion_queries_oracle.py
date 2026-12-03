"""Reuse the explosion runner for lifecycle/query functions, with synthetic slots only."""
import argparse
from pathlib import Path
import random
import math
import struct
from prepare_explosion_oracle import Oracle, REAL, SLOTS, random_slot, slot_words, bits, f32


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    args = parser.parse_args()
    REAL.append((0x736840, 0x736A50))  # reviewed clear, queries, shutdown and initialise
    o = Oracle(args.exe)
    o.entities, o.stray = [0x5001000, 0x5002000, 0x5003000], None
    rng = random.Random(202)
    rows = []
    for case in range(512):
        slots = [random_slot(rng, 1000) for _ in range(16)]
        for index, slot in enumerate(slots):
            slot['flag'] = rng.randrange(256)
            if case < 128:
                slot['position'] = [float(index-8), float(index%3-1), float(index%5-2)]
                slot['active'] = 1 if index == case%16 else 0
        centre = [0.0, 0.0, 0.0] if case < 128 else [f32(rng.uniform(-50, 50)) for _ in range(3)]
        radius = [0.0, 1.0, -1.0, 5.0, 10.0, 100.0][case%6]
        index = case%16
        if case >= 128:
            centre = [0.0, 0.0, 0.0]
            xyz = [f32(rng.uniform(-100, 100)) for _ in range(3)]
            slots[index]['position'] = xyz
            slots[index]['active'] = 255
            square = [f32(v*v) for v in xyz]
            distance = f32(math.sqrt(f32(f32(square[0]+square[2])+square[1])))
            radius = struct.unpack('<f', struct.pack('<I', bits(distance)+case%3-1))[0]
            if case%2:
                radius = -radius
        minimum, maximum = [-2.0, -1.0, -1.0], [2.0, 1.0, 1.0]
        replacement = [3.0, 4.0, 0.0] if case < 128 else slots[index]['position']
        if case < 128:
            minimum, maximum = replacement[:], [v+1.0 for v in replacement]
            if case%2:
                minimum, maximum = [v-1.0 for v in replacement], replacement[:]
            if case%9 == 0:
                slots[index]['active'] = 0
        if case%7 == 0:
            minimum, maximum = maximum, minimum
        kind = -1 if case%2 else slots[index]['type']
        if case%5 == 0:
            kind = slots[index]['type']+13
        initial = slot_words(slots)
        o.slots_in(slots)
        output = [o.call(0x736900, index)&255, o.call(0x736920, index)&255, o.call(0x736930, index)]
        pointer = o.call(0x736940, index)
        assert pointer == SLOTS+0x7C*index+4
        o.write(pointer, '<3f', *replacement)  # mutable reference aliases the live slot
        output.extend(o.read(pointer, '<3I'))
        o.call(0x736910, index)
        output.extend(o.slots_out())
        output.append(o.call(0x736950, kind, bits(minimum[0]), bits(maximum[0]), bits(minimum[1]),
                             bits(maximum[1]), bits(minimum[2]), bits(maximum[2]))&255)
        o.call(0x7369E0, *[bits(v) for v in centre], bits(radius))
        output.extend(o.slots_out())
        o.call(0x7368F0)
        output.extend(o.slots_out())
        o.call(0x736A40)
        output.extend(o.slots_out())
        parameters = [index, kind&0xFFFFFFFF, *[bits(v) for v in minimum+maximum+centre], bits(radius),
                      *[bits(v) for v in replacement]]
        rows.append(' '.join('%x' % v for v in parameters)+' | '+
                    ' '.join('%x' % v for v in initial)+' | '+' '.join('%x' % v for v in output))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(rows)+'\n', encoding='ascii')
    print('explosion queries: 512 generated state scenarios')


if __name__ == '__main__':
    main()
