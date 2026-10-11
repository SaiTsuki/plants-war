import re, sys, struct
so = open(sys.argv[1],'rb').read()
src = open(sys.argv[2], encoding='utf-8', errors='replace').read()
def vread(addr, n):
    addr -= 0x10000
    if addr < 0x116c18: return so[addr:addr+n]
    if 0x117c80 <= addr < 0x117c80+0x2868: o = addr-0x117c80+0x116c80; return so[o:o+n]
    return None
def cstr(addr):
    b = vread(addr, 256)
    if not b: return None
    e = b.find(b'\0')
    if e < 0: return None
    s = b[:e]
    try: t = s.decode('utf-8')
    except: return None
    if not t or any(ord(c)<32 and c not in '\n\t' for c in t): return None
    return t
pat = re.compile(r'\(?(?:\([a-z ]+\*\))?\(?DAT_([0-9a-f]{8}) \+ (0x[0-9a-f]+)\)?')
def rep(m):
    b = vread(int(m.group(1),16), 4)
    if not b: return m.group(0)
    a = (struct.unpack('<I', b)[0] + int(m.group(2),16)) & 0xffffffff
    s = cstr(a)
    if s is None:
        s2 = cstr(a+4)  # fallback
        return m.group(0) + f'/*@{a:x}*/'
    return '"' + s.replace('\n','\\n') + '"'
out = pat.sub(rep, src)
open(sys.argv[3],'w').write(out)
print(len(pat.findall(src)), 'refs', out.count('/*@'), 'unresolved')
pat2 = re.compile(r'\bDAT_([0-9a-f]{8})\b(?! \+)(?!/\*=)')
def rep2(m):
    b = vread(int(m.group(1),16), 4)
    if not b: return m.group(0)
    i = struct.unpack('<i', b)[0]; f = struct.unpack('<f', b)[0]
    fs = f'|{f:g}f' if 1e-4 < abs(f) < 1e7 else ''
    return f'{m.group(0)}/*={i}{fs}*/'
out = pat2.sub(rep2, out)
open(sys.argv[3],'w').write(out)
