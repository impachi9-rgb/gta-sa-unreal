"""Common helpers: native strings/line/counter; only raster allocation and image IO are services."""
import random
from exe_oracle import ExeOracle, Fixture, bits, oracle_arguments

BUFFER, RASTER, FILENAME = ExeOracle.DATA, ExeOracle.DATA+0x1000, ExeOracle.DATA+0x1100


def main():
    args = oracle_arguments(__doc__, seed=236)
    oracle = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    events = []
    image = 0

    def service(kind, o, arg):
        if kind == 1:
            events.extend([1, arg(0), arg(1), arg(2)])
            return image
        if kind == 3:
            events.extend([3, arg(0), int(arg(1) == RASTER)])
        elif kind == 4:
            events.extend([4, arg(0), int(arg(1) == FILENAME)])
        else:
            events.extend([kind, arg(0)])
        return 99  # ignored: the helper keeps using the original CreateImage result

    for address, kind in [(0x8026E0, 1), (0x8027A0, 2), (0x804250, 3), (0x7CF600, 4), (0x802740, 5)]:
        oracle.service(address, lambda o, arg, kind=kind: service(kind, o, arg))
    with Fixture(args.fixture) as fixture:
        for value in [0, 1, 0x7FFFFFFF, 0xFFFFFFFE, 0xFFFFFFFF]+[rng.getrandbits(32) for _ in range(32)]:
            oracle.write(0xB73708, '<I', value)
            oracle.call(0x541330)
            fixture.emit('C', value, oracle.read(0xB73708, '<I')[0])
        for case in range(768):
            initial = bytearray([0xA5]*128)
            payload = bytes([case]) if case < 256 else bytes(rng.randrange(256) for _ in range(rng.randrange(64)))
            initial[16:17+len(payload)] = payload+b'\0'
            destination = [0, 8, 16][case%3]
            oracle.uc.mem_write(BUFFER, bytes(initial))
            returned = oracle.call(0x7186E0, BUFFER+destination, BUFFER+16)
            assert returned == BUFFER+destination
            copied = list(oracle.uc.mem_read(BUFFER, 128))
            oracle.call(0x718710, BUFFER+16)
            fixture.emit('U', destination, *initial, *copied, *list(oracle.uc.mem_read(BUFFER, 128)))
        edges = [0, 0x80000000, bits(1.0), bits(-1.0), bits(1e30), bits(-1e30), 0x7F800000, 0x7FC00000]
        for case in range(512):
            values = [bits(rng.uniform(-1000, 1000)) for _ in range(7)]
            if case < 64:
                values = [0, 0, bits(1), 0, 0, 0, 0]  # exactly on the line
                if case%2:
                    values[case%7] = edges[(case//2)%len(edges)]
            if case >= 448:
                values = [rng.choice(edges) for _ in range(7)]
            result = oracle.call(0x71E050, *values)&255
            fixture.emit('L', *values, result)
        for case in range(32):
            width, height, depth = [rng.choice([0, 1, 8, 24, 32, 1024, 0xFFFFFFFF, 0x7FFFFFFF]) for _ in range(3)]
            image = 0 if case%3 == 0 else 2
            oracle.write(RASTER+0xC, '<3I', width, height, depth)
            oracle.uc.mem_write(FILENAME, f'generated-{case}.png'.encode('ascii')+b'\0')
            events.clear()
            oracle.call(0x5A4150, RASTER, FILENAME)
            fixture.emit('R', width, height, depth, image, *events)


if __name__ == '__main__':
    main()
