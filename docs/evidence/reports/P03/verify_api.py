"""Compare exported names and public signatures for the two reorganized crates."""
from pathlib import Path
import subprocess,json,sys
import tree_sitter,tree_sitter_rust
parser=tree_sitter.Parser(tree_sitter.Language(tree_sitter_rust.language()))
out=Path(__file__).resolve().parent;root=out.parents[3]

def public(n):return any(c.type=='visibility_modifier' and c.text==b'pub' for c in n.children)
def name(n):
    f=n.child_by_field_name('name');return f.text.decode() if f else None
def tokens(n):
    if n.type in ('line_comment','block_comment'):return []
    if n.type=='visibility_modifier' and n.text!=b'pub':return []
    if not n.children:return [n.text.decode()]
    return [x for c in n.children for x in tokens(c)]
def signature(n):
    body=n.child_by_field_name('body')
    return [x for c in n.children if c!=body for x in tokens(c)] if n.type=='function_item' else tokens(n)
def uses(n,prefix=''):
    if n.type=='scoped_use_list':
        a,b=n.named_children
        return uses(b,prefix+a.text.decode()+'::')
    if n.type=='use_list':return [entry for c in n.named_children for entry in uses(c,prefix)]
    if n.type=='use_as_clause':
        a,b=n.named_children;return [(b.text.decode(),prefix+a.text.decode())]
    path=prefix+n.text.decode();return [(path.split('::')[-1],path)]
def inventory(files,crate):
    base='crates/'+crate+'/src/'
    trees={p:parser.parse(src).root_node for p,src in files.items() if p.startswith(base)}
    definitions={};methods={}
    for tree in trees.values():
        for n in tree.named_children:
            if n.type in ('struct_item','enum_item','function_item','type_item') and public(n):definitions[name(n)]=n
            if n.type=='impl_item' and n.child_by_field_name('trait') is None:
                owner=n.child_by_field_name('type').text.decode()
                for m in n.child_by_field_name('body').named_children:
                    if m.type=='function_item' and public(m):methods.setdefault(owner,{})[name(m)]=signature(m)
    result={}
    for n in trees[base+'lib.rs'].named_children:
        if not public(n):continue
        if n.type=='use_declaration':
            clause=next(c for c in n.named_children if c.type!='visibility_modifier')
            entries=uses(clause)
        elif n.type=='mod_item':
            entries=[(name(n),'module:'+name(n))]
        else:entries=[(name(n),name(n))]
        for alias,target in entries:
            if target.startswith('clef_'):
                result[alias]={'external':target};continue
            if target.startswith('module:'):
                module=target.split(':')[1];t=trees[base+module+'.rs']
                result[alias]={'module':{name(c):signature(c) for c in t.named_children if public(c) and c.type!='mod_item'}};continue
            key=target.split('::')[-1];d=definitions[key]
            if d.type=='struct_item':
                body=d.child_by_field_name('body')
                shape=[signature(c) for c in body.named_children if public(c)] if body else []
            else:shape=signature(d)
            result[alias]={'kind':d.type,'shape':shape,'methods':methods.get(key,{})}
    return result

def main():
    before='--baseline' in sys.argv
    if before:
        rev=json.loads((out/'baseline.json').read_text())['revision']
        names=subprocess.check_output(['rtk','proxy','git','ls-tree','-r','--name-only',rev,'crates/session/src','crates/ui/src'],cwd=root,text=True).splitlines()
        files={p:subprocess.check_output(['rtk','proxy','git','show',rev+':'+p],cwd=root) for p in names if p.endswith('.rs')}
    else:files={str(p.relative_to(root)):p.read_bytes() for c in ['session','ui'] for p in (root/'crates'/c/'src').rglob('*.rs')}
    data={c:inventory(files,c) for c in ['session','ui']}
    (out/('api.before.json' if before else 'api.after.json')).write_text(json.dumps(data,indent=2)+'\n')
    if not before:
        expected=json.loads((out/'api.before.json').read_text());assert expected==data,'Public exports/signatures changed'
    print(('Baseline' if before else 'Preserved')+' public API: '+', '.join(c+' '+str(len(v))+' exports' for c,v in data.items()))
if __name__=='__main__':main()
