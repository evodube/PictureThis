"""Fallout 4 nifs as blocks of bytes: enough to take one apart, change it and write it again."""
import struct
class Nif:
    """Blocks as bytes, strings and header read: enough to take a Fallout 4 nif apart and write it again."""
    def __init__(s,d):
        s.head=d[:d.index(b'\n')+1]; p=len(s.head); s.ver,s.end,s.uv,nb,s.bs=struct.unpack_from('<IBIII',d,p); p+=17
        a=p
        for _ in range(4): p+=1+d[p]
        s.exp=d[a:p]
        nt=struct.unpack_from('<H',d,p)[0]; p+=2; T=[]
        for _ in range(nt):
            l=struct.unpack_from('<I',d,p)[0]; T.append(d[p+4:p+4+l].decode()); p+=4+l
        ix=struct.unpack_from('<%dH'%nb,d,p); p+=2*nb
        sz=struct.unpack_from('<%dI'%nb,d,p); p+=4*nb
        ns=struct.unpack_from('<I',d,p)[0]; p+=8; s.str=[]
        for _ in range(ns):
            l=struct.unpack_from('<I',d,p)[0]; s.str.append(d[p+4:p+4+l]); p+=4+l
        g=struct.unpack_from('<I',d,p)[0]; assert g==0; p+=4
        s.b=[]
        for i,z in zip(ix,sz): s.b.append([T[i],bytearray(d[p:p+z])]); p+=z
        s.foot=d[p:]
    def write(s):
        T=[]; 
        for t,_ in s.b:
            if t not in T: T.append(t)
        o=s.head+struct.pack('<IBIII',s.ver,s.end,s.uv,len(s.b),s.bs)+s.exp+struct.pack('<H',len(T))
        for t in T: o+=struct.pack('<I',len(t))+t.encode()
        o+=b''.join(struct.pack('<H',T.index(t)) for t,_ in s.b)+b''.join(struct.pack('<I',len(b)) for _,b in s.b)
        o+=struct.pack('<II',len(s.str),max([0]+[len(x) for x in s.str]))
        for x in s.str: o+=struct.pack('<I',len(x))+x
        return o+struct.pack('<I',0)+b''.join(bytes(b) for _,b in s.b)+s.foot
    def s_(s,i): return s.str[i].decode('cp1252') if 0<=i<len(s.str) else None
