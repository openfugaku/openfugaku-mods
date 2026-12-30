"""Bind normal REC input readiness to checked native MENU press/release rows."""
from hashlib import sha256
from capstone.arm import ARM_OP_MEM


def menu_edges(block):
    """The press and release regions of `cmp r3, #MENU`: the key test skips to the
    next key, a zero edge test skips the press region to `cmp r3, #0x80`, and the
    release region runs from that test's skip to the next key. The regions are
    found by the branches, so a two-instruction table address (X20) aligns like a
    literal load (X70)."""
    if len(block)<8 or block[1].mnemonic!='bne':return None
    following=block[1].operands[0].imm
    for k in range(2,8):
        if block[k].mnemonic=='cmp' and block[k].op_str=='r3, #0' and block[k+1].mnemonic=='bne':break
    else:return None
    release_test=block[k+1].operands[0].imm
    for m in range(k+2,len(block)-3):
        if block[m].address==release_test:break
    else:return None
    if block[m].mnemonic!='cmp' or block[m].op_str!='r3, #0x80':return None
    skip=next((n for n in range(m+1,m+3) if block[n].mnemonic=='bne'),None)
    if skip is None:return None
    press=block[k+2].address
    release=block[skip+1].address
    if not press<release_test<release<following:return None
    return (press,release_test-press),(release,following-release)


def locate(corpus, machine, menu_key, idle_state=None):
    """The REC machine's idle states: those whose MENU press and release run
    distinct actions (X70 generation). A body whose idle state acts on press only
    (X20 generation) names it as `idle_state`; it is accepted only when no state
    takes both edges and its press acts while its release does not."""
    dispatcher=machine['entry']
    transitions,actions,_,events,counts,states=machine['tables']
    def probe(entry):
        start,end=corpus.function_at(entry)
        if start!=entry or not 0<end-entry<=0x10000:
            raise ValueError('REC event dispatcher has no bounded body')
        code=list(corpus.instructions(entry,end-entry));matches=[]
        for i,ins in enumerate(code[:-20]):
            if ins.mnemonic!='cmp' or ins.op_str!=f'r3, #{menu_key}':continue
            regions=menu_edges(code[i:i+40])
            if regions is None:continue
            rows=[]
            for first,size in regions:
                stored=None
                for item,before,_ in corpus.dataflow(first,size):
                    if item.mnemonic=='strh' and item.operands[1].type==ARM_OP_MEM:
                        source=before.get(item.reg_name(item.operands[0].reg))
                        mem=item.operands[1].mem;base=before.get(item.reg_name(mem.base))
                        if source and base and not mem.index:stored=(base[0]+mem.disp,source[0])
                    if item.mnemonic=='bl' and item.operands[0].imm==dispatcher:
                        mid=before.get('r0')
                        if mid and stored and stored[0]==events+mid[0]*2:
                            rows.append((mid[0],stored[1]))
            if len(rows)==2 and rows[0][0]==rows[1][0] and rows[0][1]!=rows[1][1]:
                matches.append((ins.address,code[i+1].operands[0].imm-ins.address,rows))
        if len(matches)!=1:raise ValueError('REC dispatcher lacks one checked MENU press/release pair')
        address,size,rows=matches[0];mid=rows[0][0]
        def word(a):return int.from_bytes(corpus.read(a,4),'little')
        count=int.from_bytes(corpus.read(counts+mid*2,2),'little')
        if not 1<=count<=256:raise ValueError('REC state count is unbounded')
        table,handlers=word(transitions+mid*4),word(actions+mid*4)
        accepted=[];press_only=[];proofs=[];maximum=0
        for event in (row[1]for row in rows):
            data=corpus.read(table+event*count*4,count*4)
            proofs.append(dict(address=table+event*count*4,size=len(data),sha256=sha256(data).hexdigest()))
        for state in range(count):
            indices=[int.from_bytes(corpus.read(table+(event*count+state)*4,2),'little')for _,event in rows]
            if any(index>=4096 for index in indices):raise ValueError('REC action index is unbounded')
            maximum=max(maximum,*indices)
            callbacks=[word(handlers+index*4)for index in indices]
            # A shared fallback is not the ordinary press/release workflow.
            if all(callbacks) and callbacks[0]!=callbacks[1]:accepted.append(state)
            elif callbacks[0] and not callbacks[1]:press_only.append(state)
        data=corpus.read(handlers,(maximum+1)*4)
        proofs.append(dict(address=handlers,size=len(data),sha256=sha256(data).hexdigest()))
        edges='press_release'
        if not accepted and idle_state is not None:
            if idle_state not in press_only:
                raise ValueError(f'REC state {idle_state} does not act on MENU press only')
            accepted=[idle_state];edges='press'
        if not accepted:raise ValueError('REC has no state accepting both MENU edges')
        if idle_state is not None and accepted!=[idle_state]:
            raise ValueError(f'REC idle states {accepted} differ from the declared {idle_state}')
        return dict(state_address=states+mid*2,state_width=2,states=accepted,edges=edges,
            machine=mid,menu_events=[event for _,event in rows],proofs=proofs,
            dispatcher=entry,branch=dict(address=address,size=size,
                sha256=sha256(corpus.read(address,size)).hexdigest())),{}
    return corpus.verified('ui_c_record_event_dispatch',probe)[0]
