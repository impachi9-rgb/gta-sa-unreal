"""Nine remaining CTagManager operations on synthetic entities/model/atomic state.

Primary source: gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
src/Game/Control/tag.cpp. Only two model-info virtual accessors are answered;
all tag bodies, patched/moved entries and visibility user-value helpers run.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_tags_oracle import Emu, DESC, NUM_TAGS, NUM_TAGGED, ENTITIES, RETURN, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

ATOMIC, GEOMETRY, MATERIALS, MATERIAL0, MATERIAL1, MODEL, VTABLE = [ENTITIES+n for n in
    [0x8000,0x9000,0xa000,0xa100,0xa200,0xb000,0xd000]]
MATRICES = ENTITIES+0xc000


def prepare(args):
    o = Emu(args.exe)
    rng = random.Random(0x8249cc60)
    counts = dict(P=0,M=0,A=0,D=0)
    rw_type = 0

    def write(address,fmt,*values):
        o.uc.mem_write(address,struct.pack(fmt,*values))

    def read(address,fmt):
        return struct.unpack(fmt,o.uc.mem_read(address,struct.calcsize(fmt)))

    def virtual(uc,address,size,user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, = read(sp,'<I')
        uc.reg_write(UC_X86_REG_EAX,(rw_type&0xffffffff) if address == RETURN+0x100 else MODEL)
        uc.reg_write(UC_X86_REG_ESP,sp+4)
        uc.reg_write(UC_X86_REG_EIP,ret)

    for address in [RETURN+0x100,RETURN+0x120]:
        o.uc.hook_add(UC_HOOK_CODE,virtual,begin=address,end=address)
    write(VTABLE+0x24,'<I',RETURN+0x100)
    write(VTABLE+4,'<I',RETURN+0x120)
    write(MODEL,'<I',VTABLE)
    write(ENTITIES+0x22,'<h',1)
    write(0xa9b0c8+4,'<I',MODEL)
    write(0x8d608c,'<I',0x60) # synthetic visibility plugin offset, not a core field offset
    write(ATOMIC+0x18,'<I',GEOMETRY)
    write(GEOMETRY+0x20,'<I',MATERIALS)
    write(MATERIALS,'<2I',MATERIAL0,MATERIAL1)

    args.fixture.parent.mkdir(parents=True,exist_ok=True)
    with args.fixture.open('w',encoding='ascii',newline='\n') as output:
        def emit(tag,*values):
            output.write(' '.join(map(str,[tag,*values]))+'\n')
            counts[tag] += 1

        for total in range(151):
            for tagged in [*range(total+1),-1,-2147483648,2147483647,16777217]:
                write(NUM_TAGS,'<II',total,tagged&0xffffffff)
                result = o.call(0x49cda0,[])
                emit('P',total,tagged,result if result < 0x80000000 else result-0x100000000)
        for flags in range(65536):
            rw_type,disabled = 1,flags&1
            write(MODEL+0x12,'<H',(flags&0x7fff)|(0x8000 if disabled else 0))
            emit('M',rw_type,flags,disabled,o.call(0x49cce0,[ENTITIES])&255)
        for rw_type in [-1,0,1,2,5,0x7fffffff]:
            for flags in [0,0x3000,0x3800,0xb000,0xffff]:
                for disabled in [0,1]:
                    write(MODEL+0x12,'<H',(flags&0x7fff)|(0x8000 if disabled else 0))
                    emit('M',rw_type,flags,disabled,o.call(0x49cce0,[ENTITIES])&255)

        for mode in range(3):
            for index in range(1024):
                user = ((index%4)*0x5500)+(index%256)
                flags,pipe0,pipe1,tagpipe = [rng.getrandbits(32) for _ in range(4)]
                alpha = (rng.getrandbits(24)<<8)|(index%256)
                write(ATOMIC+0x62,'<H',user)
                write(GEOMETRY+8,'<I',flags)
                write(MATERIAL0+8,'<I',pipe0)
                write(MATERIAL1+8,'<I',pipe1)
                write(0xa9ad78,'<I',tagpipe)
                if mode == 0:
                    o.call(0x49cd30,[ATOMIC,alpha])
                elif mode == 1:
                    o.call(0x49ce10,[ATOMIC])
                result = o.call(0x49cd40,[ATOMIC])&255
                emit('A',mode,user,flags,pipe0,pipe1,tagpipe,alpha,
                     read(ATOMIC+0x62,'<H')[0],read(GEOMETRY+8,'<I')[0],
                     read(MATERIAL0+8,'<I')[0],read(MATERIAL1+8,'<I')[0],result)

        for index in range(1024):
            total = [0,1,2,150,rng.randrange(151)][index%5]
            tagged = rng.randrange(151)
            rows = [[rng.randrange(16),rng.randrange(256)] for _ in range(total)]
            positions = [[rng.randrange(2),*[rng.getrandbits(32) for _ in range(3)]] for _ in range(17)]
            if total > 1:
                rows[-1][0] = rows[0][0] # duplicate lookup must select the LAST descriptor
            query = 16 if index%7 == 0 or not total else rows[rng.randrange(total)][0]
            atomic = int(index%2 == 0 or query == 16)
            user = rng.randrange(65536)
            selected = rng.randrange(total) if total else -1
            for entity,(matrix,x,y,z) in enumerate(positions):
                address = ENTITIES+entity*0x40
                write(address+4,'<3I',*([bits(1000.),bits(-1000.),bits(2000.)] if matrix else [x,y,z]))
                write(address+0x14,'<I',MATRICES+entity*0x40 if matrix else 0)
                write(address+0x18,'<I',ATOMIC if entity == query and atomic else 0)
                write(MATRICES+entity*0x40+0x30,'<3I',x,y,z)
            for i in range(150):
                entity,alpha = rows[i] if i < total else [0,0x9b]
                write(DESC+i*8,'<IB3s',ENTITIES+entity*0x40,alpha,b'\xa5\xc3\x67')
            write(NUM_TAGS,'<II',total,tagged)
            write(ATOMIC+0x62,'<H',user)
            restart = index%3 == 0
            if restart:
                o.call(0x49cc60,[])
            found = o.call(0x49ccb0,[ENTITIES+query*0x40])
            found = (found-DESC)//8 if found else -1
            alpha = o.call(0x49cf90,[ENTITIES+query*0x40])&255
            pos = [0,0,0]
            if selected >= 0:
                reference = o.call(0x49cea0,[selected])
                entity = rows[selected][0]
                expected_reference = (MATRICES+entity*0x40+0x30) if positions[entity][0] else ENTITIES+entity*0x40+4
                if reference != expected_reference:
                    raise ValueError('Wrong native position reference')
                pos = read(reference,'<3I')
            after = [read(DESC+i*8+4,'<B')[0] for i in range(total)]
            for i in range(total,150):
                if read(DESC+i*8+4,'<B')[0] != 0x9b:
                    raise ValueError('Restart changed unused descriptors')
            if read(NUM_TAGS,'<I')[0] != total or read(ATOMIC+0x62,'<H')[0] != user:
                raise ValueError('Restart changed tag count or atomic alpha')
            emit('D',int(restart),total,tagged,query,atomic,user,selected,
                 *(v for row in positions for v in row),*(v for row in rows for v in row),
                 found,alpha,*pos,read(NUM_TAGGED,'<I')[0],*after)

    args.fixture.with_suffix('.identity.json').write_text(json.dumps({
        'exe_sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256':hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'primary_source':'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8:src/Game/Control/tag.cpp',
        'cases':counts,'method':'Original tag/visibility instructions, x87 PC=24; two model-info virtual accessors',
    },indent=2)+'\n')
    print(f'{counts} tag-operation cases generated from original helpers and moved bodies')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('fixture',type=Path)
    prepare(parser.parse_args())
