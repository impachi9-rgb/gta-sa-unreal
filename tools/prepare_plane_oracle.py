"""Generate ordinary-plane fixtures by executing the reviewed original x86 instructions."""
import argparse
from pathlib import Path
from plane_flying_oracle import flight_scenes
from surfaces_handling_oracle import identity

def main():
    p=argparse.ArgumentParser()
    p.add_argument('exe',type=Path);p.add_argument('output',type=Path);p.add_argument('--upstream',type=Path)
    a=p.parse_args();a.output.parent.mkdir(parents=True,exist_ok=True)
    with a.output.open('w',encoding='ascii',newline='\n') as f:
        flight_scenes(a.exe,f)
        from plane_controls_oracle import stages
        stages(a.exe,f)
    sources={
        'Entity/Vehicle/Vehicle.cpp':'9253b75e3709bd13fa245ff3f249d837f2b9faa15cdc808d06dc00cbd0fbd042',
        'Entity/Vehicle/Plane.cpp':'073ba1b91de21d33394f2ab8d90d7e1327175bc8875362208c6244e628a2808d',
        'Entity/Vehicle/Plane.h':'25bf96cd2a57dba2aceb390ea54a892017c20d926f931f967f6e04bd4b96b33b',
        'Entity/Vehicle/Automobile.cpp':'0c3283afecf3cb20d9ba62c0c16b2da0869a5e5820d5087146441fbe6aa1d8db',
        'Models/VehicleModelInfo.h':'f2a69806c67e6041a22aabbc1da1fc631172ab8781a01e81a8a64daea392be9f',
        'Pad.cpp':'d8e5c02e9c9b787cbdb96a15aadc8a200495385887e56635f07adbfb2901a1d9',
    }
    identity(a.exe,[],a.output,sources,a.upstream)
if __name__=='__main__': main()
