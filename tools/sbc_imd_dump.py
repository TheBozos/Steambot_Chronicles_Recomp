"""sbc_imd_dump.py <ram.bin> <primitive address>: an IMD geometry primitive (type 72) read from a RAM snapshot
(SBC_DUMP_RAM=<kick>): its DMA `ret` tag at +0x10, then VIF data; each batch is two GIF tags unpacked to VU1 address 0
(PACKED, NREG 3: ST, RGBAQ, XYZF2) and its vertices, three V4-16 vectors each, unpacked at address 2.
"""
import struct, sys
ram=open(sys.argv[1] if __name__ == '__main__' and len(sys.argv) > 1 else 'build/ram_5600.bin','rb').read()
def w(a): return struct.unpack_from('<I',ram,a&0x1ffffff)[0]
def h(a): return struct.unpack_from('<h',ram,a&0x1ffffff)[0]
def parse(p, verbose=False):
    tag=w(p+0x10); qwc=tag&0xffff
    end=p+0x20+qwc*16
    at=p+0x18; batches=[]; tags=None; cl=wl=1
    while at<end:
        code=w(at); cmd=(code>>24)&0x7f; imm=code&0xffff; num=(code>>16)&0xff; at+=4
        if cmd>=0x60:
            vn=(cmd>>2)&3; vl=cmd&3; nn=num or 256
            bits=16 if vl==3 else (32>>vl)*(vn+1)
            words=(nn*bits+31)//32
            if cmd==0x6c and (imm&0x3ff)==0:
                tags=[(w(at+i*16),w(at+i*16+4),w(at+i*16+8),w(at+i*16+12)) for i in range(nn)]
            elif cmd==0x6d:
                verts=[]
                for i in range(nn):
                    verts.append([h(at+i*8+k*2) for k in range(4)])
                batches.append((tags,imm&0x3ff,verts))
            elif verbose: print(f'  UNPACK {cmd:#x} num {nn} addr {imm&0x3ff:#x}')
            at+=words*4; continue
        if cmd==0x20: at+=4
        elif cmd in (0x30,0x31): at+=16
        elif cmd==0x4a: at+=(num or 256)*8
        elif cmd in (0x50,0x51): at+=(imm or 65536)*16
        elif cmd==1: cl,wl=imm&0xff,(imm>>8)&0xff
        elif verbose and cmd not in (0,0x10,0x11,0x13,0x17,0x14): print(f'  {cmd:#x} {imm:#x}')
    return batches
if __name__=='__main__':
    p=int(sys.argv[2],16) if len(sys.argv)>2 else 0x11bcb40
    b=parse(p, True)
    print(len(b),'batches')
    for tags,addr,verts in b[:2]:
        lo=tags[0][0]|(tags[0][1]<<32); print('tag nloop',lo&0x7fff,'prim',hex((lo>>47)&0x7ff),'regs',hex(tags[0][2]),'verts',len(verts)//3)
        for i in range(0,min(len(verts),12),3): print(verts[i],verts[i+1],verts[i+2])
