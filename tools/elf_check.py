import struct

def elf_info(path):
    d=path.read_bytes()
    if len(d) < 64 or d[:6] != b'\x7fELF\x02\x01' or struct.unpack_from('<HH', d, 16) != (3, 62):
        raise ValueError("Expected an x86-64 little-endian ELF shared object")
    entry,ph,sh=struct.unpack_from('<3Q',d,24)
    ps,pn,ss,sn=struct.unpack_from('<HHHH',d,54)
    layout=[]
    for i in range(pn):
        kind,flags,off,va,_,size,mem,align=struct.unpack_from('<II6Q',d,ph+i*ps)
        if kind==1:
            if align != 16384 or off % align or va % align or size > mem or off + size > len(d):
                raise ValueError(f"Invalid load segment {i}")
            layout.append(flags)
            if flags & 1 and not va <= entry < va + size:
                raise ValueError("Entry point outside executable segment")
    sections=[struct.unpack_from('<II6Q',d,sh+i*ss) for i in range(sn)]
    deps,imports=[],set()
    for i,s in enumerate(sections):
        if s[1] not in (6,11): continue
        names=sections[struct.unpack_from('<I',d,sh+i*ss+40)[0]][4]
        def name(j): return d[names+j:d.index(b'\0',names+j)].decode()
        raw=d[s[4]:s[4]+s[5]]
        if s[1]==6:
            deps.extend(name(v) for t,v in struct.iter_unpack('<QQ',raw) if t==1)
        else:
            imports.update(name(n) for n,_,_,idx,_,_ in struct.iter_unpack('<IBBHQQ',raw) if not idx and n)
    return layout,deps,imports
