"""Mask.exe（KQ8）を読むための小道具: dis <va> [n] / xref <va> / str <文字列> / call <iat>"""
import re, struct, sys, os
import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
P = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))), 'Kings Quest 8', 'Mask.exe')
pe = pefile.PE(P, fast_load=True)
data = pe.__data__
IB = pe.OPTIONAL_HEADER.ImageBase
md = Cs(CS_ARCH_X86, CS_MODE_32)
def va2off(va): return pe.get_offset_from_rva(va - IB)
def off2va(o): return pe.get_rva_from_offset(o) + IB
def dis(va, n=60):
    off = va2off(va)
    for ins in md.disasm(bytes(data[off:off + n * 10]), va):
        print("%08x: %-22s %s %s" % (ins.address, ins.bytes.hex(), ins.mnemonic, ins.op_str))
        n -= 1
        if n <= 0: break
def find(b):
    return [off2va(m.start()) for m in re.finditer(re.escape(b), data)]
def xref(va):
    """va を即値で持つ所（push imm / mov reg, imm / call rel）"""
    out = []
    le = struct.pack('<I', va)
    for m in re.finditer(re.escape(le), data):
        try: out.append(off2va(m.start()))
        except Exception: pass
    # call rel32
    t = pe.sections[0]; base = t.PointerToRawData; n = t.SizeOfRawData; vb = IB + t.VirtualAddress
    for m in re.finditer(b'\xe8', data[base:base + n]):
        o = m.start()
        rel = struct.unpack_from('<i', data, base + o + 1)[0]
        if vb + o + 5 + rel == va: out.append(vb + o)
    return out
if __name__ == '__main__':
    c = sys.argv[1]
    if c == 'dis': dis(int(sys.argv[2], 16), int(sys.argv[3]) if len(sys.argv) > 3 else 60)
    elif c == 'xref': print([hex(x) for x in xref(int(sys.argv[2], 16))])
    elif c == 'str':
        for v in find(sys.argv[2].encode() + (b'\0' if len(sys.argv) < 4 else b'')):
            print(hex(v), [hex(x) for x in xref(v)])

def vtables(cls):
    """RTTI の名前（.?AVGFXFont@@）から vtable を探す"""
    td = [v - 8 for v in find(cls.encode() + b'\0')]
    out = []
    for t in td:
        for col in find(struct.pack('<I', t)):
            # COL: sig, offset, cdOffset, pTypeDescriptor, pClassHierarchy → pTypeDescriptor は +12
            c = col - 12
            for vt in find(struct.pack('<I', c)):
                out.append(vt + 4)
    return out
