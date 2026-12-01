"""Native traffic crew instructions; CPed allocation/tasks are explicit host boundaries."""
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP
from population_oracle import PopulationOracle, info, signed, bits, identity

CAR, MATRIX, PED, HANDLING, STRUCT = 0x4003000, 0x4005000, 0x40b0000, 0x400a000, 0x400b000


class CrewOracle(PopulationOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.next_ped = PED
        self.ped_args = {}
        self.last_anim = (0, 0)
        for addr in [0x612710, 0x650280, 0x610f20, 0x6d1610, 0x611570,
                     0x5e01a0, 0x5e4390, 0x54f610, 0x4d4610, 0x5ded10,
                     0x56e010, 0x4d3990, 0x4007100, 0x4007120, 0x4087e0]:
            self.uc.hook_add(UC_HOOK_CODE, self.services, begin=addr, end=addr)
        self.uc.mem_write(0x4007100, b'\xc3')
        self.uc.mem_write(0x4007120, b'\xc3')
        self.uc.mem_write(0x4007200, b'\xb8\x06\x00\x00\x00\xc3')
        self.write(0x4006000+0xbc, '<I', 0x4007120)
        self.write(0x4006000+0x38, '<I', 0x4007100)
        self.write(0x4006000+0x10, '<I', 0x4007200)
        self.write(CAR, '<I', 0x4006000)
        self.write(CAR+0x14, '<I', MATRIX)
        self.write(CAR+0x384, '<I', HANDLING)
        self.write(CAR+0x4a4, '<B', 1)
        self.write(0xc0bc68, '<I', 0xba1df0)
        self.write(0xc0bc6c, '<I', 5)
        info(self, [0]*10, 0, 5, 15)
        for i in range(600):
            self.meta(i, 4, 0, 1, 65535, 1, 0, 0)
        for i in [280,281,282,283,284,285,286,287]:
            self.write(self.model(i)+0x28, '<i', 6)
        for i in [274,275,276]: self.write(self.model(i)+0x28, '<i', 18)
        for i in [277,278,279]: self.write(self.model(i)+0x28, '<i', 19)
        for g in range(57):
            ids = [100+3*(g-42)+i if 42 <= g < 52 else 150+i for i in range(3)]
            self.write(0xc0ecc0+g*2, '<H', 3)
            self.write(0xc0f358+g*42, '<21H', *ids, *([2000]*18))
            if 42 <= g < 52:
                for i in ids: self.write(self.model(i)+0x28, '<i', g-35)

    @staticmethod
    def model(i):
        return 0x4010000 + 128*i

    def meta(self, i, kind, refs, loaded, mask, rw, state, race):
        p = self.model(i)
        self.write(0xa9b0c8+4*i, '<I', p)
        self.write(p, '<I', 0x4006000)
        self.write(p+8, '<h', refs)
        self.write(p+0x1c, '<I', 0x400d000 if rw else 0)
        self.write(p+0x28, '<i', kind)
        self.write(p+0x30, '<H', mask)
        self.write(p+0x3a, '<B', race)
        self.write(0x8e4cd0+20*i, '<B', 1 if loaded else state)

    def vehicle(self, model, cls=0, max_p=3, kind=0, subtype=0, flags=0, van=0):
        self.write(CAR+0x22, '<H', model)
        self.write(CAR+0x460, '<9I', *([0]*9))
        self.write(CAR+0x488, '<B', max_p)
        self.write(CAR+0x590, '<2i', kind, subtype)
        self.write(CAR+0x429, '<B', (2 if flags & 2 else 0) | (8 if flags & 4 else 0))
        self.write(HANDLING+0xcc, '<I', flags)
        self.write(self.model(model)+0x3c, '<i', kind)
        self.write(self.model(model)+0x4d, '<b', cls)
        self.write(self.model(model)+0x5c, '<I', STRUCT)
        self.van = van
        self.ride_group = -1
        self.next_ped = PED
        self.ped_args = {}

    def services(self, uc, addr, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp+4+4*n, '<I')[0]
        this = uc.reg_read(UC_X86_REG_ECX)
        value, pop = 0, 0
        if addr == 0x612710:
            kind, model = arg(0), arg(1)
            resolved = model
            if kind == 6 and model < 8:
                cops = [-1,284,285,285,286,287,6,283]
                if model == 0: resolved = self.call_nested_default_cop()
                else: resolved = cops[model]
            value = self.next_ped
            self.next_ped += 0x800
            self.uc.mem_write(value, bytes(0x800))
            self.write(value+0x22, '<H', resolved)
            self.write(value+0x598, '<I', kind)
            self.ped_args[value] = [model,kind,0,0]
            self.ref(resolved,1)
        elif addr == 0x650280:
            ped, car, door, driver = [arg(i) for i in range(4)]
            self.ped_args[ped][3] = signed(door)
            seat = -1 if driver else {8:0,11:1,9:2}.get(door,0)
            if not driver and (self.read(CAR+0x429,'<B')[0]&2):
                seat = next(i for i in range(8) if not self.read(CAR+0x464+i*4,'<I')[0])
            self.write(car+0x460+(seat+1)*4,'<I',ped)
        elif addr == 0x6d1610:
            for i in range(8):
                if self.read(CAR+0x464+i*4,'<I')[0] == arg(0):
                    self.write(CAR+0x464+i*4,'<I',0)
            pop = 4
        elif addr == 0x610f20:
            self.ref(self.read(arg(0)+0x22,'<H')[0],-1)
        elif addr == 0x5e4390:
            self.ped_args[this][2] = 1
            pop = 8
        elif addr == 0x54f610:
            self.pose = bytes(uc.mem_read(arg(0),64))
            pop = 4
        elif addr == 0x4d4610:
            self.last_anim = (arg(1),arg(2))
        elif addr == 0x56e010:
            self.write(arg(0),'<3f',0.,0.,0.)
            value = arg(0)
        elif addr == 0x4d3990: value = 123
        elif addr == 0x4087e0: self.requests.append(arg(0))
        elif addr == 0x4007100: value = 123 if self.van else -1
        elif addr == 0x4007120:
            if self.ride_group >= 0:
                self.write(0x4007300,'<i',self.ride_group)
                value = 0x4007300
        ret, = self.read(sp,'<I')
        uc.reg_write(UC_X86_REG_EAX,value&0xffffffff)
        uc.reg_write(UC_X86_REG_ESP,sp+4+pop)
        uc.reg_write(UC_X86_REG_EIP,ret)

    def call_nested_default_cop(self):
        level = self.read(0xba6718,'<I')[0]
        ids = [283,280,281,282,284]
        if self.read(0x8e4cd0+20*ids[level],'<B')[0] == 1: return ids[level]
        return next(i for i in ids if self.read(0x8e4cd0+20*i,'<B')[0]==1)

    def ref(self, model, change):
        p = self.model(model)+8
        self.write(p,'<h',self.read(p,'<h')[0]+change)

    def crew(self):
        rows=[]
        for i in range(9):
            ped = self.read(CAR+0x460+i*4,'<I')[0]
            rows.extend([self.read(ped+0x22,'<H')[0],self.read(ped+0x598,'<i')[0],
                         *self.ped_args[ped]] if ped else [-1,0,-1,0,0,0])
        return rows
