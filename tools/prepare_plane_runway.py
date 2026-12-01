"""Read the user's converted aircraft for a headless runway check; write only build fixtures."""
import argparse
from pathlib import Path
from vehicle_glb import load_vehicle
from surfaces_handling_oracle import bits

def main():
    p=argparse.ArgumentParser();p.add_argument('content',type=Path);p.add_argument('output',type=Path);a=p.parse_args()
    a.output.parent.mkdir(parents=True,exist_ok=True)
    with a.output.open('w',encoding='ascii') as f:
        for name in ['rustler','dodo']:
            v=load_vehicle(a.content/'vehicles'/f'{name}.glb');m=v['model']
            values=[v['wheelSizeFront'],v['wheelSizeRear'],*sum((list(x) for x in v['wheels']),[]),
                    *m['boxMin'],*m['boxMax'],*m['sphereCentre'],m['sphereRadius']]
            f.write(' '.join(map(str,[name,v['modelId'],v['handling'],*(bits(x) for x in values),len(m['spheres']),len(m['vertices']),len(m['triangles'])]))+'\n')
            for s in m['spheres']:f.write(' '.join(map(str,[*(bits(x) for x in [*s['centre'],s['radius']]),*s['surface']]))+'\n')
            for x in m['vertices']:f.write(' '.join(map(str,x))+'\n')
            for x in m['triangles']:f.write(' '.join(map(str,x))+'\n')
if __name__=='__main__':main()
