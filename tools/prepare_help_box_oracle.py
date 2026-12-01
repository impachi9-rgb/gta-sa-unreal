"""Help box x86 oracle: gameplay and CFont run unmodified; capture CSprite2d draw submissions."""
import argparse,random,struct
from pathlib import Path
from surfaces_handling_oracle import Oracle,bits,f32,identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP,UC_X86_REG_EAX,UC_X86_REG_ECX,UC_X86_REG_EIP

class HelpOracle(Oracle):
    def __init__(self,exe):
        super().__init__(exe);self.draws=[];self.audio=[];self.briefs=[];self.texture=0
        self.uc.mem_map(0,0x1000);self.write(0,'<I',0xffffffff)
        self.uc.mem_map(0x4000000,0x100000)
        self.write(0xc97b24,'<I',0x4009000);self.write(0x4009020,'<I',0x3000800)
        self.uc.mem_write(0x3000800,b'\xc3')
        for addr in [0x727b60,0x728200,0x727b30,0x7273d0,0x70cf20,0x506ea0,0x69dd50,0x6a0050,0x558e40,0x5303d0,0x56e210]:
            self.uc.hook_add(UC_HOOK_CODE,self.capture,begin=addr,end=addr)
        self.uc.mem_write(0x4008000,b'Statistic\0')
        self.call(0x58fda0,this=0xbab22c)
        self.call(0x52d260,this=0xb70198)
        self.write(0x400b480,'<I',0x400c000);self.write(0x400c038,'<I',0)
    def capture(self,uc,address,size,data):
        sp=uc.reg_read(UC_X86_REG_ESP);arg=lambda i:self.read(sp+4+4*i,'<I')[0]
        pop=0;result=0
        if address in [0x727b60,0x728200]:
            rect=self.read(arg(0),'<4I')
            if address==0x728200:rect=(rect[0],rect[3],rect[2],rect[1])
            colour=self.read(arg(1),'<I')[0]
            uv=self.read(sp+12,'<8I') if address==0x728200 else tuple(bits(x) for x in [.0009765625,.0009765625,1.0009765625,.0009765625,.0009765625,1.0009765625,1.0009765625,1.0009765625])
            # CRect memory is left,bottom,right,top; the core names the second/fourth components y1/y2.
            self.draws.append((self.texture if address==0x728200 else -1,*rect,colour,*uv))
        elif address==0x727b30:self.texture=(uc.reg_read(UC_X86_REG_ECX)-0xc71ad0)//4
        elif address==0x506ea0:self.audio.append(arg(0));pop=12
        elif address==0x69dd50:self.briefs.append(self.cstring(arg(0)) if arg(0) else '')
        elif address==0x6a0050:result=0x4008000;pop=4
        elif address==0x56e210:result=0x400b000
        elif address==0x5303d0:
            action=self.cstring(0xb703bc+40*arg(0));label='W' if action=='GO_FORWARD' else 'SPACE' if action=='PED_SPRINT' else 'KEY'
            self.uc.mem_write(arg(1),label.encode()+b'\0');pop=12
        elif address==0x558e40:
            # Return the host-supplied stat value using a tiny fld instruction thunk.
            ret=self.read(sp,'<I')[0];uc.reg_write(UC_X86_REG_ESP,sp+4)
            self.uc.mem_write(0x3000900,b'\xd9\x05\x00\xa0\x00\x04\x68'+struct.pack('<I',ret)+b'\xc3')
            uc.reg_write(UC_X86_REG_EIP,0x3000900);return
        ret=self.read(sp,'<I')[0];uc.reg_write(UC_X86_REG_EAX,result)
        uc.reg_write(UC_X86_REG_ESP,sp+4+pop);uc.reg_write(UC_X86_REG_EIP,ret)
    def font(self,w,h):
        self.uc.mem_write(0xc71a60,bytes(64));self.write(0xc71a60,'<I',0x00ffffff)
        self.write(0xc71a64,'<2f',1.,1.);self.write(0xc71a70,'<2f',float(w),0.)
        self.write(0xc71a7d,'<B',1);self.write(0xc71a80,'<f',255.)
        self.write(0xc71a84,'<I',0x80808080);self.write(0xc71a88,'<2f',float(w),float(w))
        self.uc.mem_write(0xc718b0,bytes(([10+i%21 for i in range(208)]+[10,30])*2))
        self.write(0xc716a8,'<I',0xc716b0);self.write(0xc71acc,'<h',0)
        self.uc.mem_write(0xc71aa0,bytes(48));self.write(0xc17044,'<2i',w,h)
    def state(self):
        return [*self.read(0xbaa460,'<I'),self.read(0xbaa464,'<B')[0],self.read(0xbaa468,'<I')[0],
                self.read(0xbaa46c,'<H')[0],self.read(0xbaa470,'<H')[0],self.read(0xbaa472,'<B')[0],
                *self.read(0xbaa474,'<3I')]+[bytes(self.uc.mem_read(p,400)).hex() for p in [0xbaa7a0,0xbaa610,0xbaa480]]

def main():
    p=argparse.ArgumentParser();p.add_argument('exe',type=Path);p.add_argument('output',type=Path);p.add_argument('--upstream',type=Path);a=p.parse_args()
    o=HelpOracle(a.exe);rng=random.Random(0x588be0);a.output.parent.mkdir(parents=True,exist_ok=True)
    messages=['Short help','A long help message with several words that wrap across the native help window. '*2,
              'First line~n~Second line','~r~Red ~s~white text','+', '-','Number ~1~ / ~1~ / ~1~',
              'Press ~k~~PED_SPRINT~ then ~k~~GO_FORWARD~.']
    with a.output.open('w',encoding='ascii') as out:
        for case in range(360):
            w,h=rng.choice([(640,448),(800,600),(1280,720),(1365,767),(1920,1080)]);o.font(w,h)
            text=rng.choice(messages);quick,permanent=rng.randrange(2),rng.randrange(2)
            mode=case%5
            o.uc.mem_write(0xbaa460,bytes(0x510));o.write(0xbaa460,'<f',1.);o.write(0xbaa46c,'<H',1000)
            for address in [0xbaaec0,0xbaacc0,0x96c014,0xa43088,0xb5f851,0xb5f852,0xb6f065,0xba6793]:o.write(address,'<B',0)
            o.uc.mem_write(0x4001000,text.encode()+b'\0')
            blocked=rng.randrange(6) if case<60 else 0
            if blocked:o.write([0,0xbaaec0,0x96c014,0xa43088,0xb5f851,0xb5f852][blocked],'<B',1)
            o.audio.clear();o.briefs.clear()
            if mode==0:o.call(0x588d40,1,42,bits(5.),bits(1000.))
            elif mode==1:o.call(0x588e30,0x4001000,123,quick,permanent)
            else:o.call(0x588be0,0x4001000,quick,permanent,1)
            out.write('S '+' '.join(map(str,[case,w,h,mode,quick,permanent,blocked,text.encode().hex(),*o.state(),len(o.briefs)]))+'\n')
            for frame in range(18):
                if case>=60 and frame==2:
                    # Direct CHud requested-text change exercises DrawHelpText's replacement state 4.
                    text='Replacement with a shorter tail' if case%2 else 'Next'
                    o.uc.mem_write(0x4001000,text.encode()+b'\0');o.call(0x69db70,0xbaa7a0,0x4001000,400)
                    out.write('U '+text.encode().hex()+'\n')
                if case>=60 and frame in [4,9,13]:
                    mode=rng.randrange(3);quick,permanent=rng.randrange(2),rng.randrange(2)
                    text=rng.choice(messages+['','<null>']);blocked=rng.randrange(6)
                    increase=rng.randrange(2);stat=rng.choice([1,42,200,336,65535]);diff=rng.choice([-500.,0.,5.,129.,900.])
                    maximum=rng.choice([1.,100.,1000.,65537.,-1.]);number=rng.choice([-2147483648,-1,0,123,2147483647])
                    for address in [0xbaaec0,0x96c014,0xa43088,0xb5f851,0xb5f852]:o.write(address,'<B',0)
                    if blocked:o.write([0,0xbaaec0,0x96c014,0xa43088,0xb5f851,0xb5f852][blocked],'<B',1)
                    o.uc.mem_write(0x4001000,text.encode()+b'\0');ptr=0 if text=='<null>' else 0x4001000
                    o.briefs.clear()
                    if mode==0:o.call(0x588d40,increase,stat,bits(diff),bits(maximum))
                    elif mode==1:o.call(0x588e30,ptr,number&0xffffffff,quick,permanent)
                    else:o.call(0x588be0,ptr,quick,permanent,1)
                    out.write('T '+' '.join(map(str,[mode,quick,permanent,blocked,text.encode().hex() or '-',increase,stat,bits(diff),bits(maximum),number,*o.state(),len(o.briefs)]))+'\n')
                dt=f32(rng.choice([0.,1.,50./30.,10.,100.]));wide=int(case%11==0 and frame>5)
                cut=int(case%13==0 and frame>10)
                width=rng.choice([200.,125.,350.]);offset=rng.choice([150.,140.,165.]);menu=rng.randrange(2);primary=int(case%17==0)
                stat_value=rng.choice([0.,250.,999.,2500.])
                if o.read(0xbaa470,'<H')[0]==336:
                    stat_value=float(rng.randrange(8))
                    o.write(0xc0992c,'<7I',*[int(i<stat_value) for i in range(7)])
                o.write(0xb7cb5c,'<f',dt);o.write(0xb6f065,'<B',wide);o.write(0xb5f851,'<B',cut)
                o.write(0x8d0934,'<f',width);o.write(0x8d0938,'<f',offset);o.write(0xba6793,'<B',menu)
                o.write(0xbaacc0,'<B',primary);o.write(0x400a000,'<f',stat_value)
                o.draws.clear();o.audio.clear();o.call(0x58b6e0);o.call(0x719840)
                out.write('D '+' '.join(map(str,[bits(dt),wide,cut,bits(width),bits(offset),menu,primary,bits(stat_value),*o.state(),len(o.audio),*o.audio,len(o.draws)]))+'\n')
                for draw in o.draws:out.write('Q '+' '.join(map(str,draw))+'\n')
    sources={
        'Hud.cpp':'56bd6d4a917290b1a385e3103c800b1991948a342b923213e19fab625458522d',
        'Hud.h':'79281d4af6081a87676aa178f11fb77ed5003c1aa0a6a09965b8767e1a9209fa',
        'Font.cpp':'9939fe4afdeaa1976a1d0427d199289ff028939057d689fb18260815ade1fb49',
        'FontSpecifiers.h':'a95739de95caa9a60177f5ffc467c458213f1342b71ccf060907cee0d95fe43a',
        'Messages.cpp':'f35614fb89bc0dea6a5a14cacce952b1a22ae3ebf79cad1dbd298f76cb9433a5',
        'ControllerConfigManager.cpp':'1b3d3e875e977c8934e138e7896143e4a65c81f361aa188f037beaa10efb863e',
        'Scripts/Commands/TextCommands.cpp':'1692a73845d8408aabd8cfecc296a11bcb991930edb1eb855353ceb5844a37b3',
        'Sprite2d.cpp':'9ede49e2a3c296d75780857f40ab2a79bf2197fc9fc3f21c9472e6aa36abb1bd',
    }
    identity(a.exe,[],a.output,sources,a.upstream)
if __name__=='__main__':main()
