# Dump every Kismet action, variable and link of a workshop map as text. usage: python kismet_dump.py map.upk > dump.txt
import sys; sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from upk_read import *
u=U(sys.argv[1]); u.tables()
P={}
for i,e in enumerate(u.exps,1):
    c=u.cls(e)
    if c.startswith('Seq') or 'Trigger' in c or c=='InterpActor': P[i]=obj(u,i)[0]
def short(i):
    if i<=0: return u.ref(i)
    e=u.exps[i-1]; c=u.cls(e); p=P.get(i,{})
    if c.startswith('SeqVar'):
        t=c[7:]
        v={k:(u.ref(w[1]) if isinstance(w,tuple) and w[0]=='ref' else w) for k,w in p.items() if k in('VarName','FindVarName','IntValue','FloatValue','bValue','StrValue','ObjValue','VectValue','Min','Max','bAllPlayers','PlayerIdx')}
        return f"{t}#{i}{v}"
    return f"{e['name']}#{i}"
seqs=[i for i,e in enumerate(u.exps,1) if u.cls(e)=='Sequence']
for s in seqs:
    print('\n=====',u.path(s),s)
    for i,e in enumerate(u.exps,1):
        if e['outer']!=s: continue
        c=u.cls(e); p=P.get(i)
        if p is None or c.startswith('SeqVar') and 'VarName' not in p or c.startswith('SequenceFrame'):
            if c.startswith('SequenceFrame') and p and 'ObjComment' in p: print('  FRAME',repr(p['ObjComment']))
            continue
        if c.startswith('SeqVar'): 
            if c!='SeqVar_Named': print('  VAR',short(i))
            continue
        ex={k:(u.ref(w[1]) if isinstance(w,tuple) and w[0]=='ref' else w) for k,w in p.items() if k not in('InputLinks','OutputLinks','VariableLinks','EventLinks','ObjPosX','ObjPosY','DrawWidth','DrawHeight','ParentSequence','ObjInstanceVersion','MaxWidth','SequenceObjects','DefaultViewX','DefaultViewY','DefaultViewZoom') and not(isinstance(w,tuple) and w[0]=='LinearColor')}
        print(f"  {e['name']}#{i} {ex}")
        if 'InputLinks' in p and c in('Sequence',): print('     in:',[x.get('LinkDesc') for x in arr_struct(u,p['InputLinks'][1])])
        for v in arr_struct(u,p['VariableLinks'][1]) if 'VariableLinks' in p else []:
            if 'LinkedVariables' in v:
                a=arr_int(v['LinkedVariables'][1])
                if a: print('     var',v.get('LinkDesc'),[short(x) for x in a])
        for v in arr_struct(u,p['OutputLinks'][1]) if 'OutputLinks' in p else []:
            if 'Links' in v:
                a=arr_struct(u,v['Links'][1])
                if a: print('     out',v.get('LinkDesc'),v.get('ActivateDelay',''),v.get('bDisabled',''),[(short(x['LinkedOp'][1]),x.get('InputLinkIdx',0)) for x in a if 'LinkedOp' in x])
