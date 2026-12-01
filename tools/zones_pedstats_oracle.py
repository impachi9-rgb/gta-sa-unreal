"""Shared services for the zones/pedstats executable oracles.

Gameplay and protected entry points run unmodified. Only host services are injected.
"""
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX

from surfaces_handling_oracle import Oracle, bits, identity


class ZonesPedOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        # The native C++ array initializer installs a 32-bit SEH frame through fs:[0].
        self.uc.mem_map(0,0x1000)
        self.write(0,'<I',0xffffffff)
        self.heap = 0x3050000
        self.player = (0.,0.,0.)
        self.eligibility = []
        for address in [0x821195,0x5bf400,0x56e010,0x443f80]:
            self.uc.hook_add(UC_HOOK_CODE,self.host,begin=address,end=address)

    def load_scene(self, text):
        chunks = []
        for line in text.splitlines(keepends=True):
            chunks.extend(line[i:i+511] for i in range(0,len(line),511))
        self.lines = iter(chunks)
        self.uc.mem_write(0x303f000,b'zone-input.ipl\0')
        hook = self.uc.hook_add(UC_HOOK_CODE,
            lambda uc,a,s,d: uc.reg_write(UC_X86_REG_EIP,0x3000000),
            begin=0x5b8a25,end=0x5b8a25)
        try:
            self.call(0x5b8700,0x303f000)
        finally:
            self.uc.hook_del(hook)

    def host(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        result = 0
        if address == 0x821195:
            count, = self.read(sp+4,'<I')
            result = self.heap
            self.heap += (count+15)&~15
        elif address == 0x56e010:
            target, = self.read(sp+4,'<I')
            self.write(target,'<3f',*self.player)
            result = target
        elif address == 0x443f80:
            target, = self.read(sp+4,'<I')
            index = (target-0xba1df0)//17
            result = self.eligibility[index] if index<len(self.eligibility) else 0
        ret, = self.read(sp,'<I')
        uc.reg_write(UC_X86_REG_EAX,result)
        uc.reg_write(UC_X86_REG_ESP,sp+4)
        uc.reg_write(UC_X86_REG_EIP,ret)
