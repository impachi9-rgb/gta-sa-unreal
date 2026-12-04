"""Execute reviewed helicopter flight, controls and rotor instructions."""
import argparse
import json
from pathlib import Path
import random
from population_oracle import PopulationOracle
from surfaces_handling_oracle import bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESI, UC_X86_REG_EBX, UC_X86_REG_EIP

OBJECT, HANDLING = 0x4000000, 0x4002000

def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path); p.add_argument('output', type=Path)
    p.add_argument('--upstream', type=Path)
    a = p.parse_args()
    o = PopulationOracle(a.exe)
    def stop(uc, address, size, data): uc.reg_write(UC_X86_REG_EIP, 0x3000000)
    for address in (0x6c4f43, 0x6c5200, 0x6c5404):
        o.uc.hook_add(UC_HOOK_CODE, stop, begin=address, end=address)
    rng = random.Random(0x6c4e60)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii', newline='\n') as f:
        for i in range(3000):
            speed = f32(rng.choice([0., .15, .219, .22, .221, rng.uniform(-.01,.4)]))
            dt = f32(rng.choice([0., 1., 50./30., 3.]))
            status, model = rng.randrange(10), rng.choice([487,465,501])
            flags, physical, models = rng.getrandbits(32), rng.choice([0,0x100]), rng.choice([0,0x2000000])
            records = rng.randrange(7)
            o.uc.mem_write(OBJECT, bytes(0x1000))
            o.write(OBJECT+0x36, '<B', (status << 3)|2)
            o.write(OBJECT+0x22, '<h',model)
            o.write(OBJECT+0x384, '<I',HANDLING)
            o.write(HANDLING+0xcc,'<I',models)
            o.write(OBJECT+0x40,'<I',physical)
            o.write(OBJECT+0x428,'<I',flags)
            o.write(OBJECT+0x84c,'<f',speed)
            o.write(OBJECT+0xb8,'<B',records)
            o.write(0xb7cb5c,'<f',dt)
            o.uc.reg_write(UC_X86_REG_ESI,OBJECT); o.uc.reg_write(UC_X86_REG_EBX,0)
            o.call(0x6c4e7f)
            result=[o.read(OBJECT+0x84c,'<I')[0],o.read(OBJECT+0x428,'<I')[0],o.read(OBJECT+0xb8,'<B')[0]]
            f.write('R '+' '.join(map(str,[bits(speed),bits(dt),status,model,flags,physical,models,records,*result]))+'\n')
        from heli_flying_oracle import flight_scenes
        flight_scenes(a.exe, f)
        from heli_controls_oracle import control_and_angle_scenes
        control_and_angle_scenes(a.exe, f)
        from heli_controls_oracle import player_control_scenes
        player_control_scenes(a.exe, f)
    sources = {'Entity/Vehicle/Heli.cpp': '98b87443a388ffd5304ad7a43fc26d9f33f350fd337da32b8960e6a1b6937eaa', 'Entity/Vehicle/Heli.h': 'fa65cd1d588f214a1b17f220cde51719e51db688021c9f89ac3e43d4b9a99a34', 'Entity/Vehicle/Vehicle.cpp': '9253b75e3709bd13fa245ff3f249d837f2b9faa15cdc808d06dc00cbd0fbd042', 'Entity/Vehicle/Automobile.cpp': '0c3283afecf3cb20d9ba62c0c16b2da0869a5e5820d5087146441fbe6aa1d8db', 'Pad.cpp': 'd8e5c02e9c9b787cbdb96a15aadc8a200495385887e56635f07adbfb2901a1d9'}
    identity(a.exe, [], a.output, sources, a.upstream)

if __name__ == '__main__': main()
