"""Independent parse of each .dat, to cross-check the C loader."""
import os,sys,re
def parse(path):
    secs,cur,num={},[],None
    for ln in open(path,errors='replace').read().split('\n'):
        s=ln.strip(); f=s.split('\t')[0].split()[0] if s else ''
        if f=='-1' or (s.isdigit() and s==f):
            if f=='-1':
                if num is not None: secs.setdefault(num,[]).extend(cur)
                cur,num=[],None
            else:
                if num is not None: secs.setdefault(num,[]).extend(cur)
                num,cur=int(s),[]
            continue
        if num is not None: cur.append(ln)
    if num is not None: secs.setdefault(num,[]).extend(cur)
    return secs
def dialect(secs):
    for ln in secs.get(3,[]):
        t=ln.replace('\t',' ').split()
        if len(t)>=2: return 'symbolic' if not t[1].lstrip('-').isdigit() else 'classic'
    return 'classic'
def split_id(ln):
    p=ln.split('\t',1)
    if len(p)<2: p=ln.split(None,1)
    if len(p)<2: return None,None
    k=p[0].strip()
    if not k.lstrip('-').isdigit(): return None,None
    return int(k), p[1].strip()

def audit(name, path):
    secs=parse(path); d=dialect(secs)
    vsec, tsec = (3,4) if d=='symbolic' else (4,3)
    issues=[]
    # vocabulary
    vocab={}
    for ln in secs.get(vsec,[]):
        i,t=split_id(ln)
        if i is None: continue
        w=t.split()[0].lower()[:5]
        vocab.setdefault(w,set()).add(i)
    # Collisions after truncation are INHERENT to the format and the
    # original relies on them ("steps" is both a motion and an object).
    # They are only a problem if the engine cannot disambiguate by
    # class, which it now does -- so report as informational.
    dup={w:v for w,v in vocab.items() if len(v)>1}
    unresolvable={}
    for w,v in dup.items():
        classes={('motion' if i<1000 else 'object' if i<2000 else 'action') for i in v}
        if len(classes)<len(v):   # two ids in the SAME class = genuinely ambiguous
            unresolvable[w]=sorted(v)
    if unresolvable:
        issues.append(f"{len(unresolvable)} word(s) ambiguous WITHIN one class (engine picks the first): "
                      + ", ".join(f"{w}->{v}" for w,v in list(unresolvable.items())[:3]))
    # rooms
    rooms=set()
    for ln in secs.get(1,[]):
        i,_=split_id(ln)
        if i is not None: rooms.add(i)
    maxroom=max(rooms) if rooms else 0
    # travel destinations
    baddest=set(); badfrom=set()
    for ln in secs.get(tsec,[]):
        t=ln.replace('\t',' ').split()
        if len(t)<2 or not t[0].isdigit(): continue
        frm=int(t[0])
        if frm not in rooms: badfrom.add(frm)
        if not t[1].lstrip('-').isdigit(): continue
        m=int(t[1]); dest=m%1000
        if dest and dest<=300 and dest not in rooms: baddest.add(dest)
    if badfrom: issues.append(f"travel FROM {len(badfrom)} unknown room(s): {sorted(badfrom)[:5]}")
    if baddest: issues.append(f"travel TO {len(baddest)} unknown room(s): {sorted(baddest)[:5]}")
    # objects
    propw = 4 if d=='symbolic' else 3
    objs={}; cur=None
    for ln in secs.get(5,[]):
        i,t=split_id(ln)
        if i is None: continue
        key=ln.split('\t')[0].split()[0]
        if len(key)==propw and key.isdigit():
            if cur: objs[cur]['props'].append(t)
        else:
            cur=i; objs[i]={'name':t,'props':[]}
    placed={}
    for ln in secs.get(7,[]):
        t=ln.replace('\t',' ').split()
        if t and t[0].isdigit():
            nums=[x for x in t[1:] if x.lstrip('-').isdigit()]
            if nums: placed[int(t[0])]=[int(x) for x in nums[:2]]
    # An object listed in section 7 with location 0 is deliberately
    # "nowhere" at the start; it needs no section-5 description.
    unnamed=[o for o in placed if o not in objs and placed[o] and placed[o][0]!=0]
    if unnamed: issues.append(f"{len(unnamed)} placed object(s) have NO section-5 entry: {sorted(unnamed)[:5]}")
    badloc=[o for o,l in placed.items() if l and abs(l[0])>maxroom]
    if badloc: issues.append(f"{len(badloc)} object(s) placed in a non-existent room: {sorted(badloc)[:5]}")
    neg=[o for o,l in placed.items() if l and l[0]<0]
    # messages
    msgs=set()
    for ln in secs.get(6,[]):
        i,_=split_id(ln)
        if i is not None: msgs.add(i)
    # hints reference messages
    for ln in secs.get(11,[]):
        t=ln.replace('\t',' ').split()
        if len(t)>=5 and all(x.lstrip('-').isdigit() for x in t[:5]):
            q,a=int(t[3]),int(t[4])
            for m in (q,a):
                if m and m not in msgs: issues.append(f"hint {t[0]} references missing message {m}")
    print(f"--- {name}  [{d} dialect]")
    print(f"    rooms {len(rooms)} (max {maxroom})  objects {len(objs)} named / {len(placed)} placed"
          f"  vocab {len(vocab)}  messages {len(msgs)}")
    if neg: print(f"    note: {len(neg)} object(s) with NEGATIVE start location {sorted(neg)[:5]} (read as fixed-in-place)")
    if issues:
        for x in issues: print(f"    ISSUE: {x}")
    else:
        print("    no structural issues found")
    return issues

files=[("Woods 350 (built in)","tools/reference/glorkz")]
for f in sorted(os.listdir("campaigns")):
    if f.endswith(".dat"): files.append((f,"campaigns/"+f))
total=0
for n,p in files: total+=len(audit(n,p))
print(f"\n{total} structural issue(s) across all campaigns")
