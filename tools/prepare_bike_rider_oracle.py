"""Run the reviewed native rider animation functions; animation allocation is a host boundary."""
import argparse
import math
from pathlib import Path
import random
import struct

from population_oracle import PopulationOracle
from surfaces_handling_oracle import bits, identity, f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_EDI, UC_X86_REG_EBP

PED, BIKE, MATRIX, HANDLING, BH = 0x4000000, 0x4001000, 0x4002000, 0x4003000, 0x4004000
ANIMS, HIERARCHIES, BONES = 0x4020000, 0x4030000, 0x4040000
SOURCES = {
    'Entity/Vehicle/Bike.cpp': '548db297ab4a0a6df5eafb192969786a96d6b1eacc1632f9fe1963d573d1478c',
    'Entity/Vehicle/Bike.h': 'ee00eb273e45b9ade6fe65c550ab274bce1da133c14418033bab001be13c840d',
    'Entity/Vehicle/Bmx.cpp': 'e1811bd3601241db716f11d8113775aaaf176000bc05462d2a9c2ecbe0b73bc5',
    'Entity/Vehicle/Bmx.h': '973ebb137609ea14fe271b3af789489f1c5889ee4ffe7510738770e9d29d6f7a',
    'Entity/Ped/Ped.cpp': '516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604',
    'Pad.cpp': 'd8e5c02e9c9b787cbdb96a15aadc8a200495385887e56635f07adbfb2901a1d9',
    'VehicleAnimGroupData.cpp': '837cd1598ce22d4fe6051820c97ec8b408a5cf79a4af1dede38a3fb33f3c3e3a',
    'RideAnimData.h': '8f124d85e94f07bd17ebe09c2446bbbebbb46521bcaba89c5c1db0b6b45e5ecf',
}


class RiderOracle(PopulationOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.assocs = set()
        self.rotations = []
        self.events = 0
        for address in [0x4d68b0, 0x4d4610, 0x4d3aa0, 0x4cea80, 0x5df8f0,
                        0x5df510, 0x4afcf0, 0x4ab420, 0x4afe70, 0x7eb7c0,
                        0x535300, 0x5dec00, 0x734a40, 0x7c51a0, 0x7c5120]:
            self.uc.hook_add(UC_HOOK_CODE, self.services, begin=address, end=address)

    def services(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp+4+4*n, '<I')[0]
        this = uc.reg_read(UC_X86_REG_ECX)
        result, pop = 0, 0
        if address == 0x5df8f0: result = self.player
        elif address == 0x5df510:
            self.write(0x3020080, '<d', self.skill)
            uc.reg_write(UC_X86_REG_EIP, 0x3000100)
            return
        elif address == 0x4d68b0:
            result = self.anim(arg(1)) if arg(1) in self.assocs else 0
        elif address in (0x4d4610, 0x4d3aa0):
            aid = arg(2)
            if aid not in self.assocs:
                self.assocs.add(aid)
                self.set_anim(aid, [0.0 if address == 0x4d4610 else 1.0, 0., 0., 1., 0., 2.], 3)
            if address == 0x4d4610:
                self.write(self.anim(aid)+0x1c, '<I', arg(3))
            result = self.anim(aid)
        elif address == 0x4cea80:
            self.write(this+0x20, '<I', arg(0)); pop = 4
        elif address == 0x4afcf0: pop = 44
        elif address == 0x4ab420: self.events += 1; pop = 8
        elif address == 0x7eb7c0: self.rotations.append(self.read(sp+12, '<f')[0])
        elif address == 0x5dec00: pop = 4
        elif address == 0x535300: result = 0x4012000
        elif address == 0x734a40: result = 0x4019000
        elif address == 0x7c51a0: result = arg(1)
        elif address == 0x7c5120: result = BONES
        ret = self.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp+4+pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    @staticmethod
    def anim(aid): return ANIMS+aid*0x80

    def set_anim(self, aid, floats, flags):
        self.assocs.add(aid)
        address = self.anim(aid)
        self.uc.mem_write(address, bytes(0x40))
        self.write(address+0x14, '<I', HIERARCHIES+aid*0x20)
        self.write(HIERARCHIES+aid*0x20+0x10, '<f', floats[5])
        self.write(address+0x18, '<5f', *floats[:5])
        self.write(address+0x2e, '<H', flags)

    def animations(self):
        result = [len(self.assocs)]
        for aid in sorted(self.assocs):
            vals = self.read(self.anim(aid)+0x18, '<5I')
            result += [aid, *vals, self.read(HIERARCHIES+aid*0x20+0x10, '<I')[0],
                       self.read(self.anim(aid)+0x2e, '<H')[0]]
        return result


def matrix(o, ptr, values):
    o.write(ptr, '<16f', *values)


def riding(o, emit, rng):
    for case in range(1400):
        bmx = case >= 700
        seed = rng.getrandbits(32)
        o.seed, o.assocs, o.rotations, o.events = seed, set(), [], 0
        o.player = rng.randrange(2)
        o.skill = rng.choice([0., .25, .5, 1.])
        fields = [rng.choice([1., 50./30., 2.]), rng.choice([1., 50./30.]),
                  rng.uniform(-.4,1.5), rng.uniform(-1.2,1.2), rng.uniform(-1,1),
                  rng.uniform(-.6,.6), rng.uniform(-.6,.6), rng.choice([-1.,0.,1.]),
                  rng.choice([0.,.4,1.]), rng.choice([0.,4.9,7.,9.]), rng.uniform(-6,0),
                  rng.choice([.3,.55,.8]), rng.choice([-.2,-.3,-.4]),
                  rng.choice([0.,.5,1.]), rng.choice([0.,.01,.8])]
        reverse_case = case < 30
        sprint_case = 700 <= case < 730
        if reverse_case:
            fields[2],fields[7],fields[13],fields[14] = [-4.,-1.8,-1.2][case % 3],-1.,0.,0.
        if sprint_case:
            fields[2],fields[3],fields[4],fields[7],fields[9],fields[13],fields[14] = .1,0.,0.,1.,7.,0.,0.
        ts,tn,speed,lean,fwd,al,af,gas,brake,pedals,crank,mv,mflat,ang, pitch = map(f32,fields)
        fields = list(map(f32,fields))
        model = rng.choice([481,509,510]) if bmx else 461
        passenger = rng.randrange(2)
        contacts = 1 if reverse_case else rng.randrange(3)
        wheels = [rng.choice([0.,1.]) for _ in range(4)]
        ratios = [rng.choice([.8,1.]) for _ in range(4)]
        flags = rng.randrange(256)
        o.uc.mem_write(BIKE, bytes(0x1000));o.uc.mem_write(PED, bytes(0x800))
        o.write(PED+0x18, '<I', 0x4018000)
        o.write(PED+0x490, '<I', 0x4017000)
        o.write(BIKE+0x14,'<I',MATRIX)
        o.write(BIKE+0x384,'<I',HANDLING)
        o.write(BIKE+0x63c,'<I',BH)
        o.write(BIKE+0x22,'<H',model)
        o.write(BIKE+0x36,'<B',2)
        o.write(BIKE+0x464,'<I',PED+0x1000 if passenger else 0)
        o.write(PED+0x1000+0x47c,'<I',0x4016000)
        o.write(BIKE+0x590,'<2I',9,10 if bmx else 9)
        o.write(BIKE+0x44,'<3f',0.,speed,0.)
        o.write(BIKE+0x50,'<3f',ang,0.,0.)
        o.write(BIKE+0x614,'<B',flags)
        o.write(BIKE+0x7b4,'<2B',1,1)
        o.write(BIKE+0x640,'<i6f',15,0.,lean,0.,fwd,al,af)
        o.write(BIKE+0x49c,'<2f',gas,brake)
        o.write(BIKE+0x730,'<4f',*wheels)
        o.write(BIKE+0x720,'<4f',*ratios)
        o.write(BIKE+0x804,'<B',contacts)
        o.write(BIKE+0x4b4,'<B',2)
        o.write(BIKE+0x818,'<f',pedals)
        o.write(BIKE+0x820,'<f',crank)
        o.write(BH+0x18,'<f',.75)
        o.write(BH+0x2c,'<2f',.707,-.57)
        o.write(HANDLING+0x88,'<2f',mv,mflat)
        o.write(0xb7cb58,'<2f',ts,tn)
        o.write(0xb7cb84,'<I',1000)
        matrix(o,MATRIX,[1,0,0,0,0,1,pitch,0,0,-pitch,1,0,0,0,0,0])
        for aid in range(195,209):
            if rng.randrange(3) and not (sprint_case and aid in (202,203,204,206,207,208)):
                floats=[rng.choice([0.,.2,.7,1.]),rng.choice([-4.,0.,2.]),rng.uniform(0.,1.),1.,0.,2.]
                o.set_anim(aid,floats,rng.choice([2,3,7]))
        emit('C',int(bmx),seed,o.player,passenger,model,contacts,flags,bits(o.skill),
             *(bits(v) for v in fields+wheels+ratios),*o.animations())
        if bmx:o.call(0x6bfb50,PED,0,this=BIKE)
        else:o.call(0x6b7280,PED,BIKE,BIKE+0x640,BH,0)
        emit('O',*o.read(BIKE+0x654,'<2I'),*o.read(BIKE+0x820,'<3I'),
             o.read(BIKE+0x614,'<B')[0],o.read(BIKE+0x834,'<B')[0],
             o.read(BIKE+0x7b4,'<B')[0], o.read(BIKE+0x7b5,'<B')[0],
             o.events,len(o.rotations),*(bits(v) for v in o.rotations),o.rand(),*o.animations())


def hands(o, emit, rng):
    ids = [0,1,2,3,4,5,6,7,8,21,22,23,24,25,26,31,32,33,34,35,36,41,42,43,44,51,52,53,54,201,301,302]
    for case in range(400):
        model=rng.choice([481,509,510,461])
        o.player=rng.randrange(2)
        left,right=rng.randrange(2),rng.randrange(2)
        dummy=rng.choice([[0.,0.,0.],[0.,0.,.51],[.27,.32,.51]])
        angle=rng.uniform(-3,3);c,s=math.cos(angle),math.sin(angle)
        bike=[c,s,0.,0.,-s,c,0.,0.,0.,0.,1.,0.,10.,20.,30.,0.]
        bars=[1.,0.,0.,0.,0.,1.,0.,0.,0.,0.,1.,0.,.1,.4,.6,0.]
        o.uc.mem_write(BIKE, bytes(0x1000))
        o.write(BIKE+0x14,'<I',MATRIX)
        o.write(BIKE+0x22,'<H',model)
        o.write(BIKE+0x7b4,'<2B',left,right)
        o.write(BIKE+0x5a4,'<I',0x4015000)
        o.write(0xa9b0c8+model*4,'<I',0x4014000)
        o.write(0x4014000+0x5c,'<I',0x4013000)
        o.write(0x4013000+0x78,'<3f',*dummy)
        matrix(o,MATRIX,bike);matrix(o,0x4015010,bars)
        emit('H',model,o.player,left,right,*(bits(v) for v in dummy+bike+bars),len(ids))
        for bid in ids:
            m=[c,s,0.,0.,-s,c,0.,0.,0.,0.,1.,0.,
               rng.uniform(9,11),rng.uniform(19,21),rng.uniform(29,31),0.]
            matrix(o,BONES+64*bid,m)
            emit('B',bid,*(bits(v) for v in m))
        o.write(PED+0x18,'<I',0x4018000)
        o.call(0x6b7f90,PED,this=BIKE)
        emit('h',*o.read(BIKE+0x7b4,'<2B'))
        for bid in ids:emit('b',bid,*o.read(BONES+64*bid,'<16I'))


def groups_and_seats(o, emit, rng):
    # Execute constructor fragments; object/streaming construction is outside this query.
    for bmx in (False, True):
        for group in range(-3, 146):
            o.write(BIKE+0x640, '<i', group)
            o.uc.reg_write(UC_X86_REG_EAX, group & 0xffffffff)
            o.uc.reg_write(UC_X86_REG_EDI, BIKE+0x640)
            o.uc.reg_write(UC_X86_REG_EBP, BIKE)
            o.uc.emu_start(0x6bf87c if bmx else 0x6bf4b5,
                           0x6bf896 if bmx else 0x6bf4c7, count=50)
            emit('G', int(bmx), group, o.read(BIKE+0x640, '<i')[0])
    for _ in range(300):
        entering = rng.randrange(2)
        first, second = rng.randrange(88,118), rng.randrange(88,118)
        flags = rng.getrandbits(18)
        o.write(0x4011000,'<2B',first,second)
        o.write(0x4011004,'<I',flags)
        expected = o.call(0x6e3b00,359 if entering else 373,this=0x4011000)
        emit('A',entering,first,second,flags,expected)
    for _ in range(300):
        bmx = rng.randrange(2)
        seat = [f32(rng.uniform(-1,1)) for _ in range(3)]
        jump = f32(rng.uniform(-25,25))
        o.write(0x4014000+0x3c, '<I', 9)
        o.write(0x4014000+0x5c, '<I', 0x4013000)
        o.write(0x4013000+0x30, '<3f', *seat)
        o.write(BIKE+0x590, '<2I', 9, 10 if bmx else 9)
        o.write(BIKE+0x814, '<f', jump)
        o.uc.reg_write(UC_X86_REG_EDI, 0x4014000)
        o.uc.reg_write(UC_X86_REG_ECX, BIKE)
        o.uc.reg_write(UC_X86_REG_ESP, 0x20f0000)
        o.uc.emu_start(0x5df98b, 0x5dfa24, count=100)
        emit('S', bmx, *(bits(v) for v in seat+[jump]), *o.read(0x20f0008, '<3I'))


def doors(o, emit, rng):
    for case in range(400):
        # Tilted orthonormal bases exercise the unusual max.z - max.x term.
        yaw,pitch,roll = [rng.uniform(-1,1) for _ in range(3)]
        if case < 12: yaw=pitch=roll=0.
        c,s = math.cos(yaw),math.sin(yaw)
        cp,sp,cr,sr = math.cos(pitch),math.sin(pitch),math.cos(roll),math.sin(roll)
        forward=[-s*cp,c*cp,sp]
        right=[c*cr+s*sp*sr,s*cr-c*sp*sr,cp*sr]
        up=[c*-sr+s*sp*cr,s*-sr-c*sp*cr,cp*cr]
        m=list(map(f32,[*right,0.,*forward,0.,*up,0.,10.,20.,30.,0.]))
        offset=[f32(rng.uniform(-1,1)) for _ in range(3)]
        seat=[f32(rng.uniform(-1,1)) for _ in range(3)]
        if case < 12:
            offset = seat = [0.,0.,0.]
            m[12:15] = [0.,0.,0.]
        box=[-1.,-2.,-3.,f32(rng.uniform(.2,2)),2.,f32(rng.uniform(.3,3))]
        o.write(BIKE+0x14,'<I',MATRIX)
        matrix(o,MATRIX,m)
        o.write(0x4012000,'<6f',*box)
        o.call(0x6bf230, 0x4011000, *(bits(v) for v in offset+seat),this=BIKE)
        emit('D',*(bits(v) for v in m+box+offset+seat),*o.read(0x4011000,'<3I'))


def accelerate_edges(o, emit, rng):
    for case in range(400):
        mode = rng.choice([-1,0,1,2,3,4])
        disabled = rng.randrange(2)
        new,old = rng.randrange(2)*255,rng.randrange(2)*255
        ny,oy = rng.choice([-128,0,128]),rng.choice([-128,0,128])
        pad = 0x4011000
        o.uc.mem_write(pad,bytes(0x120))
        o.write(pad+0x10a,'<H',mode & 0xffff);o.write(pad+0x10e,'<H',disabled)
        o.write(pad+0x20,'<h',new);o.write(pad+0x50,'<h',old)
        o.write(pad+6,'<h',ny);o.write(pad+0x36,'<h',oy)
        expected = o.call(0x540440,this=pad) & 0xff
        emit('P',mode,disabled,new,old,ny,oy,expected)


def main():
    p=argparse.ArgumentParser();p.add_argument('exe',type=Path);p.add_argument('output',type=Path)
    p.add_argument('--upstream',type=Path);a=p.parse_args()
    o=RiderOracle(a.exe);a.output.parent.mkdir(parents=True,exist_ok=True)
    with a.output.open('w',encoding='ascii',newline='\n') as f:
        emit=lambda *v:f.write(' '.join(map(str,v))+'\n')
        rng=random.Random(0xB1CE)
        riding(o,emit,rng)
        hands(o,emit,rng)
        groups_and_seats(o,emit,rng)
        doors(o,emit,rng)
        accelerate_edges(o,emit,rng)
    identity(a.exe,[],a.output,SOURCES,a.upstream)


if __name__=='__main__':main()

