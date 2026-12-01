"""Drive a fixed route in the running original game and record the player's vehicle.

The reference gta_sa.exe 1.0 US must be running with the player in the game proper. Nothing
on disk is changed and nothing is saved; while the tool runs it writes into the game's
memory only:
  spawn    the cheat CQZIJMB (CCheat::StockCarCheat, 0x43A4B0) spawns the model of the
           immediate at 0x43A4B1 (504, bloodra); `spawn --model 492` patches that immediate in
           the running process, types the cheat and restores the immediate.
  record   puts the player's vehicle at the start pose (matrix, zero speeds), waits for it
           to settle, then holds the route's keys by game time (SendInput scan codes to the
           foreground game window) and writes one CSV line per frame.
  --frame-limiter turns on the menu's frame limiter (30 FPS) while recording.
  --no-traffic sets CCarCtrl::CarDensityMultiplier and CPopulation::PedDensityMultiplier to 0.

Per frame k the tool reads, right after CTimer's frame counter moves on (before CPad::Update
and the world of frame k+1): the vehicle state at the end of frame k, the pad state frame k
used (NewState) and CTimer::ms_fTimeStep of frame k (read at the previous change).

Usage:
  python tools/vehicle_route.py status
  python tools/vehicle_route.py spawn --model 492
  python tools/vehicle_route.py record --route tools/routes/grove.route --start x,y,z,heading --out run.csv
"""
import argparse
import ctypes
import ctypes.wintypes as wt
import math
import struct
import sys
import time
from sa_paths import lookup as sa_lookup  # noqa: E402

EXE = sa_lookup("SA_EXE") or ""
FRAME_COUNTER, TIME_MS, TIME_STEP = 0xB7CB4C, 0xB7CB84, 0xB7CB5C
PLAYER_PED = 0xB7CD98           # CWorld::Players[0].m_pPed
GAME_STATE = 0xC8D4C0           # gGameState, 9 in the game proper
PAD0 = 0xB73458                 # CPad::Pads[0]: NewState (0x30 bytes), OldState
CAR_DENSITY, PED_DENSITY = 0x8A5B20, 0x8D2530
FRAME_LIMITER = 0xBA6794       # CMenuManager::m_bPrefsFrameLimiter (RsGlobal.frameLimit 0xC1704C is 30)
CHEAT_MODEL = 0x43A4B1          # push imm32 of CCheat::StockCarCheat
PED_VEHICLE = 0x58C             # CPed::m_pVehicle
VEH_MATRIX, VEH_MOVE, VEH_TURN = 0x14, 0x44, 0x50
VEH_MODEL, VEH_DRIVER = 0x22, 0x460
VEH_STEER, VEH_GAS, VEH_BRAKE, VEH_GEAR = 0x494, 0x49C, 0x4A0, 0x4A8
SCAN = {'W': 0x11, 'S': 0x1F, 'A': 0x1E, 'D': 0x20, 'SPACE': 0x39, 'F': 0x21}

kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
user32 = ctypes.WinDLL('user32', use_last_error=True)
psapi = ctypes.WinDLL('psapi', use_last_error=True)


class Game:
    def __init__(self):
        pid = self.find()
        access = 0x0010 | 0x0020 | 0x0008 | 0x0400  # VM_READ, VM_WRITE, VM_OPERATION, QUERY
        self.handle = kernel32.OpenProcess(access, False, pid)
        if not self.handle:
            raise SystemExit(f'cannot open gta_sa.exe ({ctypes.get_last_error()})')

    @staticmethod
    def find():
        pids = (wt.DWORD * 4096)()
        needed = wt.DWORD()
        psapi.EnumProcesses(pids, ctypes.sizeof(pids), ctypes.byref(needed))
        for pid in pids[:needed.value // 4]:
            handle = kernel32.OpenProcess(0x1000, False, pid)  # QUERY_LIMITED_INFORMATION
            if not handle:
                continue
            name = ctypes.create_unicode_buffer(1024)
            size = wt.DWORD(1024)
            ok = kernel32.QueryFullProcessImageNameW(handle, 0, name, ctypes.byref(size))
            kernel32.CloseHandle(handle)
            if ok and name.value.lower() == EXE.lower():
                return pid
        raise SystemExit('the reference gta_sa.exe is not running')

    def read(self, address, size):
        buffer = ctypes.create_string_buffer(size)
        done = ctypes.c_size_t()
        if not kernel32.ReadProcessMemory(self.handle, ctypes.c_void_p(address), buffer, size, ctypes.byref(done)):
            raise OSError(f'read {address:#x}: {ctypes.get_last_error()}')
        return buffer.raw

    def write(self, address, data, code=False):
        old = wt.DWORD()
        if code:
            kernel32.VirtualProtectEx(self.handle, ctypes.c_void_p(address), len(data), 0x40, ctypes.byref(old))
        done = ctypes.c_size_t()
        ok = kernel32.WriteProcessMemory(self.handle, ctypes.c_void_p(address), data, len(data), ctypes.byref(done))
        if code:
            kernel32.VirtualProtectEx(self.handle, ctypes.c_void_p(address), len(data), old.value, ctypes.byref(old))
        if not ok:
            raise OSError(f'write {address:#x}: {ctypes.get_last_error()}')

    def u32(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def f32(self, address):
        return struct.unpack('<f', self.read(address, 4))[0]

    def vec(self, address):
        return struct.unpack('<3f', self.read(address, 12))

    def vehicle(self):
        ped = self.u32(PLAYER_PED)
        if not ped:
            return 0, 0
        vehicle = self.u32(ped + PED_VEHICLE)
        if vehicle and self.u32(vehicle + VEH_DRIVER) == ped:
            return ped, vehicle
        return ped, 0

    def vehicle_state(self, vehicle):
        matrix = self.u32(vehicle + VEH_MATRIX)
        m = struct.unpack('<16f', self.read(matrix, 64))
        right, forward, up, pos = m[0:3], m[4:7], m[8:11], m[12:15]
        move = self.vec(vehicle + VEH_MOVE)
        turn = self.vec(vehicle + VEH_TURN)
        steer, = struct.unpack('<f', self.read(vehicle + VEH_STEER, 4))
        gas, brake = struct.unpack('<2f', self.read(vehicle + VEH_GAS, 8))
        return right, forward, up, pos, move, turn, steer, gas, brake

    def pad(self):
        state = struct.unpack('<24h', self.read(PAD0, 0x30))
        # GetSteeringLeftRight, GetAccelerate (Cross), GetBrake (Square), GetHandBrake (RS1).
        return state[0], state[16], state[14], state[6]


class KEYBDINPUT(ctypes.Structure):
    _fields_ = [('wVk', wt.WORD), ('wScan', wt.WORD), ('dwFlags', wt.DWORD), ('time', wt.DWORD),
                ('dwExtraInfo', ctypes.c_size_t)]


class INPUT(ctypes.Structure):
    class _U(ctypes.Union):
        _fields_ = [('ki', KEYBDINPUT), ('pad', ctypes.c_byte * 32)]
    _anonymous_ = ('u',)
    _fields_ = [('type', wt.DWORD), ('u', _U)]


def key(scan, down):
    event = INPUT(type=1)
    event.ki = KEYBDINPUT(0, scan, 0x0008 | (0 if down else 0x0002), 0, 0)  # SCANCODE, KEYUP
    user32.SendInput(1, ctypes.byref(event), ctypes.sizeof(INPUT))


def tap(scan, hold=0.06):
    key(scan, True)
    time.sleep(hold)
    key(scan, False)
    time.sleep(0.04)


def parse_route(path):
    steps = []
    for raw in open(path, encoding='utf-8'):
        line = raw.split('#', 1)[0].split()
        if not line:
            continue
        keys = {k.upper() for k in line[1:] if k != '-'}
        unknown = keys - {'W', 'S', 'A', 'D', 'SPACE'}
        if unknown:
            raise SystemExit(f'unknown keys {unknown}')
        steps.append((int(line[0]), keys))
    return steps


def foreground_is_game():
    hwnd = user32.GetForegroundWindow()
    pid = wt.DWORD()
    user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
    try:
        return pid.value == Game.find()
    except SystemExit:
        return False


def status(game):
    ped, vehicle = game.vehicle()
    print('game state', game.u32(GAME_STATE), 'frame', game.u32(FRAME_COUNTER), 'ms', game.u32(TIME_MS),
          'step', round(game.f32(TIME_STEP), 4))
    if ped:
        matrix = game.u32(ped + VEH_MATRIX)
        print('ped', tuple(round(v, 3) for v in game.vec(matrix + 0x30)))
    if vehicle:
        right, forward, up, pos, move, turn, steer, gas, brake = game.vehicle_state(vehicle)
        model = struct.unpack('<h', game.read(vehicle + VEH_MODEL, 2))[0]
        heading = math.degrees(math.atan2(-forward[0], forward[1]))
        print('vehicle model', model, 'pos', tuple(round(v, 3) for v in pos), 'heading', round(heading, 2),
              'speed', tuple(round(v, 4) for v in move))
    print('pad', game.pad())


def spawn(game, model):
    original = game.read(CHEAT_MODEL, 4)
    if struct.unpack('<I', original)[0] != 504:
        raise SystemExit('unexpected bytes at the cheat immediate; not patching')
    if not foreground_is_game():
        raise SystemExit('the game window must be in the foreground')
    game.write(CHEAT_MODEL, struct.pack('<I', model), code=True)
    try:
        for letter in 'CQZIJMB':
            scan = {'C': 0x2E, 'Q': 0x10, 'Z': 0x2C, 'I': 0x17, 'J': 0x24, 'M': 0x32, 'B': 0x30}[letter]
            tap(scan)
        time.sleep(1.0)
    finally:
        game.write(CHEAT_MODEL, original, code=True)
    print('cheat typed for model', model)


def patch(game, model):
    original = game.read(CHEAT_MODEL, 4)
    if struct.unpack('<I', original)[0] not in (504, model):
        raise SystemExit('unexpected bytes at the cheat immediate; not patching')
    game.write(CHEAT_MODEL, struct.pack('<I', model), code=True)
    print(f'CQZIJMB now spawns model {model}; run unpatch afterwards')


def unpatch(game):
    game.write(CHEAT_MODEL, struct.pack('<I', 504), code=True)
    print('cheat immediate restored to 504')


def place(game, vehicle, start, frames=10):
    x, y, z, heading = start
    h = math.radians(heading)
    c, s = math.cos(h), math.sin(h)
    matrix = game.u32(vehicle + VEH_MATRIX)
    rows = struct.pack('<16f', c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, x, y, z, 0)
    last = game.u32(FRAME_COUNTER)
    held = 0
    while held < frames:
        game.write(matrix, rows[:12])
        game.write(matrix + 0x10, rows[16:28])
        game.write(matrix + 0x20, rows[32:44])
        game.write(matrix + 0x30, rows[48:60])
        game.write(vehicle + VEH_MOVE, struct.pack('<6f', 0, 0, 0, 0, 0, 0))
        frame = game.u32(FRAME_COUNTER)
        if frame != last:
            held += 1
            last = frame
        time.sleep(0.0005)


def record(game, route, start, out, settle_ms, send_keys, duration_ms):
    ped, vehicle = game.vehicle()
    if not vehicle:
        raise SystemExit('the player is not driving a vehicle')
    if send_keys and not foreground_is_game():
        raise SystemExit('the game window must be in the foreground')
    # Without --send-keys the keys are pressed by someone else (the recording takes the
    # pad as the game read it); the recording then runs for --duration-ms.
    steps = parse_route(route) if route else [(0, set())]
    if start:
        place(game, vehicle, start)
    # Settle on the suspension, then start the route at a frame change.
    begin = game.u32(TIME_MS)
    while game.u32(TIME_MS) - begin < settle_ms:
        time.sleep(0.001)
    lines = ['frame,route_ms,step,steer,accel,brake,handbrake,x,y,z,fx,fy,fz,ux,uy,uz,vx,vy,vz,'
             'tx,ty,tz,steer_angle,gas,brake_pedal']
    held = set()
    last_frame = game.u32(FRAME_COUNTER)
    route_start = None
    previous_step = game.f32(TIME_STEP)
    end = duration_ms if duration_ms else steps[-1][0] + 2000
    try:
        while True:
            frame = game.u32(FRAME_COUNTER)
            if frame == last_frame:
                continue
            # Frame `frame` has begun: what we read now is frame last_frame's result.
            now_ms = game.u32(TIME_MS)
            step_now = game.f32(TIME_STEP)
            state = game.vehicle_state(vehicle)
            pad = game.pad()
            if route_start is not None:
                right, forward, up, pos, move, turn, steer, gas, brake = state
                lines.append(','.join(str(v) for v in (
                    last_frame, last_ms - route_start, f'{previous_step:.6f}', pad[0], pad[1], pad[2], 1 if pad[3] else 0,
                    *(f'{v:.5f}' for v in pos), *(f'{v:.6f}' for v in forward), *(f'{v:.6f}' for v in up),
                    *(f'{v:.6f}' for v in move), *(f'{v:.7f}' for v in turn), f'{steer:.6f}', f'{gas:.4f}', f'{brake:.4f}')))
            else:
                route_start = now_ms
            # Keys for the frame that just began (CPad::Update reads them shortly).
            elapsed = now_ms - route_start
            wanted = set()
            for time_ms, keys in steps:
                if time_ms <= elapsed:
                    wanted = keys
            if send_keys:
                for k in held - wanted:
                    key(SCAN[k], False)
                for k in wanted - held:
                    key(SCAN[k], True)
                held = wanted
            last_frame, last_ms, previous_step = frame, now_ms, step_now
            if elapsed > end:
                break
    finally:
        for k in held:
            key(SCAN[k], False)
    with open(out, 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')
    print(f'{len(lines) - 1} frames written to {out}')


def main():
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest='command', required=True)
    sub.add_parser('status')
    sp = sub.add_parser('spawn')
    sp.add_argument('--model', type=int, default=492)
    pp = sub.add_parser('patch')
    pp.add_argument('--model', type=int, default=492)
    sub.add_parser('unpatch')
    lp = sub.add_parser('place')
    lp.add_argument('--start', required=True)
    rp = sub.add_parser('record')
    rp.add_argument('--route')
    rp.add_argument('--send-keys', action='store_true')
    rp.add_argument('--duration-ms', type=int, default=0)
    rp.add_argument('--frame-limiter', action='store_true')
    rp.add_argument('--start')
    rp.add_argument('--out', required=True)
    rp.add_argument('--settle-ms', type=int, default=1500)
    for p in (sp, rp, pp, lp):
        p.add_argument('--no-traffic', action='store_true')
    args = parser.parse_args()
    game = Game()
    if game.u32(GAME_STATE) != 9:
        raise SystemExit('the game is not in the game proper yet')
    if getattr(args, 'no_traffic', False):
        game.write(CAR_DENSITY, struct.pack('<f', 0.0))
        game.write(PED_DENSITY, struct.pack('<f', 0.0))
    if args.command == 'status':
        status(game)
    elif args.command == 'spawn':
        spawn(game, args.model)
    elif args.command == 'patch':
        patch(game, args.model)
    elif args.command == 'unpatch':
        unpatch(game)
    elif args.command == 'place':
        _, vehicle = game.vehicle()
        if not vehicle:
            raise SystemExit('the player is not driving a vehicle')
        place(game, vehicle, tuple(float(v) for v in args.start.split(',')))
        print('placed')
    else:
        start = tuple(float(v) for v in args.start.split(',')) if args.start else None
        limiter = game.read(FRAME_LIMITER, 1)
        if args.frame_limiter:
            # The stock 30 FPS cap for the recording (HighFpsFixes is stock at the 50/30 step);
            # the menu preference is put back afterwards.
            game.write(FRAME_LIMITER, b'')
        try:
            record(game, args.route, start, args.out, args.settle_ms, args.send_keys, args.duration_ms)
        finally:
            game.write(FRAME_LIMITER, limiter)


if __name__ == '__main__':
    main()
