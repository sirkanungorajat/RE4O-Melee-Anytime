import struct, sys
def exports(path):
    d=open(path,'rb').read()
    pe=struct.unpack_from('<I',d,0x3c)[0]
    nsec=struct.unpack_from('<H',d,pe+6)[0]; optsz=struct.unpack_from('<H',d,pe+20)[0]
    opt=pe+24; magic=struct.unpack_from('<H',d,opt)[0]
    ddoff=opt+(96 if magic==0x10b else 112)
    erva,esz=struct.unpack_from('<II',d,ddoff)
    secs=[]
    so=opt+optsz
    for i in range(nsec):
        va,vs,raw=struct.unpack_from('<I',d,so+i*40+12)[0],struct.unpack_from('<I',d,so+i*40+8)[0],struct.unpack_from('<I',d,so+i*40+20)[0]
        secs.append((va,vs,raw))
    def off(rva):
        for va,vs,raw in secs:
            if va<=rva<va+max(vs,1): return rva-va+raw
    e=off(erva)
    base,nf,nn,af,an,ao=struct.unpack_from('<IIIIII',d,e+16)
    names={}
    for i in range(nn):
        nrva=struct.unpack_from('<I',d,off(an)+4*i)[0]
        o=off(nrva); name=d[o:d.index(b'\0',o)].decode()
        ordi=struct.unpack_from('<H',d,off(ao)+2*i)[0]
        names[ordi]=name
    out=[]
    for i in range(nf):
        frva=struct.unpack_from('<I',d,off(af)+4*i)[0]
        if frva==0: continue
        fwd = erva<=frva<erva+esz
        out.append((base+i,names.get(i),fwd))
    return out
for o,n,f in exports(sys.argv[1]): print(o,n if n else '<noname>','FWD' if f else '')
