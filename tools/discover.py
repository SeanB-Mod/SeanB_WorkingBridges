"""Suggest relocated code and data references from two local JWE3 executables.
This offline tool never enables hooks or changes the registry or game files.
Review the suggested addresses, branch targets, data layouts and guards.
"""
import ast
import argparse
import hashlib,json,struct
from pathlib import Path
from collections import Counter
from bisect import bisect_right
ROOT=Path(__file__).resolve().parents[1]
def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()

class Image:
    """Read file-backed PE sections without loading or running the game."""
    def __init__(self, path):
        self.sections = []
        self.sha = digest(path)
        with path.open('rb') as f:
            dos = f.read(64)
            if dos[:2] != b'MZ':
                raise ValueError('Missing DOS signature')
            f.seek(struct.unpack_from('<I',dos,60)[0])
            sig, machine, n, self.stamp, _, _, opt, _ = struct.unpack('<4sHHIIIHH', f.read(24))
            header = f.read(opt)
            if (sig,machine,header[:2]) != (b'PE\0\0',0x8664,b'\x0b\x02') or not 0<n<97:
                raise ValueError('Unexpected PE format')
            self.size = struct.unpack_from('<I',header,56)[0]
            sections = list(struct.iter_unpack('<8sIIII12xI',f.read(n*40)))
            for name,vs,rva,size,offset,flags in sections:
                if not size: continue
                if offset+size > path.stat().st_size or rva+min(vs,size)>self.size:
                    raise ValueError('Invalid section')
                f.seek(offset)
                self.sections.append((rva,f.read(min(vs,size)),flags))
        self.code = [(r,b) for r,b,flags in self.sections if flags & 0x20000000]
        if not self.code: raise ValueError('No code section')

    def read(self,r,n):
        for start,b,_ in self.sections:
            if start<=r and r+n<=start+len(b): return b[r-start:r-start+n]
        return b''

def locate(image, r, window):
    """Vote with non-overlapping anchors on both sides. Reject tied or sparse evidence."""
    votes = Counter()
    sides = {}
    for j in range(0,len(window),16):
        part = window[j:j+16]
        if len(set(part))<6 or len(part)!=16: continue
        hits = []
        for start,code in image.code:
            lo=max(0,r-start-0x200000)
            hi=min(len(code),r-start+0x200000)
            if hi<=lo: continue
            pos=code.find(part,lo,hi)
            if pos<0: continue
            if code.find(part,pos+1,hi)>=0:
                hits=[None,None]
                break
            hits.append(start+pos+96-j)
        if len(hits)==1:
            p=hits[0]
            votes[p]+=1
            sides.setdefault(p,set()).add(j<96)
    top=votes.most_common(2)
    if not top: return None
    p,n=top[0]
    if n<3 or len(sides[p])<2 or (len(top)>1 and n-top[1][1]<2): return None
    actual=image.read(p-8,21)
    if len(actual)!=21 or actual[8]!=window[96]: return None
    return p

def ranges(path,img):
    with path.open('rb') as f:
        header=f.read(4096)
    base=struct.unpack_from('<I',header,60)[0]
    start,size=struct.unpack_from('<II',header,base+160)
    rows=list(struct.iter_unpack('<III',img.read(start,size)))
    if not rows: raise ValueError('Missing PE function ranges')
    def bounds(x):
        i=bisect_right(rows,(x,2**32))-1
        lo,hi,_=rows[i]
        return (x-lo,hi-x) if i>=0 and lo<=x<hi else None
    return bounds

def expand(previous,current,profile):
    a,b=Image(previous),Image(current)
    if a.sha!=profile['sha256']:raise ValueError('Wrong baseline')
    before,after=ranges(previous,a),ranges(current,b)
    code={int(r,16):locate(b,int(r,16),bytes.fromhex(w)) for r,w in profile['windows'].items()}
    primary=sum(v is not None for v in code.values())
    shifts=Counter(v-r for r,v in code.items() if v and before(r)==after(v))
    def nearby(r):
        # Consider only moves corroborated by several independently matched sites.
        bounds=before(r)
        if not bounds:return None
        sample=a.read(r-96,208)
        matches=[]
        for delta,votes in shifts.items():
            if votes<3 or after(r+delta)!=bounds:continue
            t=b.read(r+delta-96,208)
            if len(t)!=208 or sample[96]!=t[96]:continue
            blocks=[i for i in range(0,208,8) if sample[i:i+8]==t[i:i+8] and len(set(t[i:i+8]))>=4]
            if len(blocks)>=6 and min(blocks)<96 and max(blocks)>=96:matches.append(r+delta)
        return matches[0] if len(matches)==1 else None
    def wider(r):
        # Repeated functions can have identical local call sites. Require
        # independent unique blocks on both flanks and matching unwind bounds.
        if not before(r):return None
        sides=[]
        for sign in (-1,1):
            votes=Counter()
            for offset in range(128,4097,64):
                j=sign*offset
                z=a.read(r+j,16)
                if len(set(z))<6:continue
                hits=[]
                for start,blob in b.code:
                    lo=max(0,r-start-0x40000)
                    hi=min(len(blob),r-start+0x40000)
                    if hi<=lo:continue
                    pos=blob.find(z,lo,hi)
                    if pos<0:continue
                    if blob.find(z,pos+1,hi)>=0:
                        hits=[None,None]
                        break
                    hits.append(start+pos-j)
                if len(hits)==1:votes[hits[0]]+=1
            top=votes.most_common(2)
            if not top or top[0][1]<3 or (len(top)>1 and top[0][1]-top[1][1]<2):return None
            sides.append(top[0][0])
        x=sides[0]
        if x!=sides[1] or after(x)!=before(r) or a.read(r,1)!=b.read(x,1):return None
        if sum(u==v for u,v in zip(a.read(r-96,208),b.read(x-96,208)))>=184:return x
    for r,v in code.items():
        if not v:code[r]=nearby(r) or wider(r)
    # Resolve pointer slots only if a neighbourhood of old and new function
    # pointers corroborates the same table. Global variables remain manual.
    tables={}
    def pointer(img,r):
        data=img.read(r,8)
        return int.from_bytes(data,'little')-0x140000000 if len(data)==8 else -1
    for name in profile['data']:
        r=int(name,16)
        target=pointer(a,r)
        if not code.get(target):continue
        values=[]
        for start,blob,flags in b.sections:
            if flags&0x20000000:continue
            lo=max(0,r-start-0x40000)
            hi=min(len(blob),r-start+0x40000)
            needle=(code[target]+0x140000000).to_bytes(8,'little')
            while lo<hi:
                pos=blob.find(needle,lo,hi)
                if pos<0:break
                lo=pos+1
                x=start+pos
                if x%8:continue
                pairs=set()
                for j in range(-80,88,8):
                    u,v=pointer(a,r+j),pointer(b,x+j)
                    if shifts[v-u]>=3 and before(u) and before(u)==after(v):pairs.add((u,v))
                if len(pairs)>=4:values.append((len(pairs),x))
        values.sort(reverse=True)
        if values and (len(values)==1 or values[0][0]>=values[1][0]+3):tables[r]=values[0][1]
    print('Strict code matches',primary,'expanded',sum(bool(v) for v in code.values()),'table slots',len(tables),flush=True)
    return {**code,**tables}


def baseline(path,version):
    text=(ROOT/'src/Shared/Profiles/registry.h').read_text()
    body=text.split('wb_layouts[3]={',1)[1].split('};',1)[0]
    for line in body.splitlines():
        if not line.strip():continue
        name,length,expected,sections,references=ast.literal_eval(line.strip().rstrip(',').replace('{','[').replace('}',']'))
        if name!=version:continue
        with path.open('rb') as stream:
            stream.seek(1024)
            content=stream.read(length)
        if len(content)!=length or hashlib.sha256(content).digest()!=bytes(expected):
            raise ValueError("Baseline file does not match the verified registry")
        old=Image(path)
        if len(references)!=395:raise ValueError("Unexpected registry reference count")
        windows={hex(r):old.read(r-96,208).hex() for r in references[:357]}
        if any(len(w)!=416 for w in windows.values()):raise ValueError("Missing baseline code window")
        return dict(sha256=old.sha,windows=windows,data=[hex(r) for r in references[357:]])
    raise ValueError("Unknown baseline version")

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version",choices=("1.6.2","1.6.3","1.6.4"))
    parser.add_argument("old",type=Path)
    parser.add_argument("new",type=Path)
    parser.add_argument("report",type=Path)
    args=parser.parse_args()
    profile=baseline(args.old,args.version)
    found=expand(args.old,args.new,profile)
    candidates={hex(r):found.get(r) for r in set(found)|{int(x,16) for x in profile["data"]}}
    result=dict(approved=False,baseline=args.version,old_sha256=profile["sha256"],new_sha256=digest(args.new),candidates=dict(sorted(candidates.items())))
    args.report.write_text(json.dumps(result,indent=2)+"\n")
    print("Candidates requiring review:",sum(not v for v in candidates.values()),"Report:",args.report)

if __name__=="__main__":main()
