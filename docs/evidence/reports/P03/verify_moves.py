"""Compare Rust definitions independent of source location and internal visibility."""
from pathlib import Path
from collections import Counter
import hashlib,json,subprocess,sys
import tree_sitter,tree_sitter_rust
parser=tree_sitter.Parser(tree_sitter.Language(tree_sitter_rust.language()))
root=Path(__file__).resolve().parents[4]
out=Path(__file__).resolve().parent

def tokens(n):
    if n.type in ('line_comment','block_comment','visibility_modifier'):return []
    if n.type=='block' and n.parent.type=='closure_expression' and len(n.named_children)==1 and n.named_children[0].type=='binary_expression':return tokens(n.named_children[0])
    if n.type==',' and n.parent.type in ('parameters','arguments') and n.next_sibling is not None and n.next_sibling.type==')':return []
    if not n.children:return [n.text.decode()]
    return [t for c in n.children for t in tokens(c)]

def inventory(files):
    result=[]
    def visit(n,owner=''):
        if n.type=='impl_item':
            ty=n.child_by_field_name('type');tr=n.child_by_field_name('trait')
            owner=ty.text.decode()+((' as '+tr.text.decode()) if tr else '')
        if n.type in ('function_item','struct_item','enum_item','const_item','static_item','type_item'):
            name=n.child_by_field_name('name')
            if name:
                key=n.type+' '+owner+'::'+name.text.decode()
                digest=hashlib.sha256(json.dumps(tokens(n),ensure_ascii=False).encode()).hexdigest()
                result.append((key,digest))
            if n.type in ('struct_item','enum_item'):return
        for c in n.named_children:visit(c,owner)
    for path,src in files:visit(parser.parse(src).root_node)
    return sorted(result)

def baseline():
    rev=json.loads((out/'baseline.json').read_text())['revision']
    names=subprocess.check_output(['rtk','proxy','git','ls-tree','-r','--name-only',rev,'crates/session/src','crates/ui/src'],cwd=root,text=True).splitlines()
    files=[(p,subprocess.check_output(['rtk','proxy','git','show',rev+':'+p],cwd=root)) for p in names if p.endswith('.rs')]
    data=inventory(files);(out/'definitions.before.json').write_text(json.dumps(data,indent=2)+'\n')
    print('Baseline definitions:',len(data))

def compare():
    before=Counter(tuple(x) for x in json.loads((out/'definitions.before.json').read_text()))
    files=[(str(p),p.read_bytes()) for d in ['session','ui'] for p in (root/'crates'/d/'src').rglob('*.rs')]
    after=Counter(inventory(files));removed=list((before-after).elements());added=list((after-before).elements())
    result={'before':sum(before.values()),'after':sum(after.values()),'removed':removed,'added':added}
    (out/'definitions-comparison.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2) if removed or added else 'All '+str(sum(before.values()))+' definition token fingerprints preserved (comments, whitespace, optional trailing call/parameter commas, single-expression boolean closure braces and internal visibility excluded).')
    return not (removed or added)
if __name__=='__main__':
    if '--baseline' in sys.argv:baseline()
    else:raise SystemExit(0 if compare() else 1)
