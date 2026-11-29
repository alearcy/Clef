"""Compare discovered tests and source ignore annotations across the P03 moves."""
from pathlib import Path
from collections import Counter
import subprocess,json,re,sys
import tree_sitter,tree_sitter_rust
parser=tree_sitter.Parser(tree_sitter.Language(tree_sitter_rust.language()))
out=Path(__file__).resolve().parent;root=out.parents[3]
rev=json.loads((out/'baseline.json').read_text())['revision']

def annotations(src):
    entries=[]
    def visit(n):
        if n.type=='function_item':
            attrs=[];prev=n.prev_named_sibling
            while prev is not None and prev.type in ('attribute_item','line_comment','block_comment'):
                if prev.type=='attribute_item':attrs.append(prev.text.decode())
                prev=prev.prev_named_sibling
            if '#[test]' in attrs:
                entries.append((n.child_by_field_name('name').text.decode(),tuple(sorted(a for a in attrs if a.startswith('#[ignore')))))
        for c in n.named_children:visit(c)
    visit(parser.parse(src).root_node)
    return entries
names=subprocess.check_output(['rtk','proxy','git','ls-tree','-r','--name-only',rev,'src','crates','tests'],cwd=root,text=True).splitlines()
before=Counter()
for p in names:
    if p.endswith('.rs'):
        before.update((p.split('/')[1] if p.startswith('crates/') else p.split('/')[0],nm,ignore) for nm,ignore in annotations(subprocess.check_output(['rtk','proxy','git','show',rev+':'+p],cwd=root)))
after=Counter()
for directory in ['src','crates','tests']:
    for p in (root/directory).rglob('*.rs'):
        rel=str(p.relative_to(root));package=rel.split('/')[1] if rel.startswith('crates/') else directory
        after.update((package,nm,ignore) for nm,ignore in annotations(p.read_bytes()))
assert before==after,{'removed':list((before-after).elements()),'added':list((after-before).elements())}
raw_before=(out/'baseline-tests-list.log').read_text();raw_after=(out/'final-tests-list.log').read_text()
find=lambda text:re.findall(r'^([^\s]+): test$',text,re.M)
old=find(raw_before);new=find(raw_after)
mapping=json.loads((out/'test-path-map.json').read_text());reverse={v:k for k,v in mapping.items()}
normalized=[reverse.get(n,n) for n in new]
assert Counter(old)==Counter(normalized),{'removed':list((Counter(old)-Counter(normalized)).elements()),'added':list((Counter(normalized)-Counter(old)).elements())}
result={'before_discovered':len(old),'after_discovered':len(new),'renamed':sum(n in reverse for n in new),'ignore_annotations_preserved':True,'annotated_tests':sum(before.values()),'annotated_ignored':sum(count for (package,nm,ignore),count in before.items() if ignore),'removed':[],'added':[]}
(out/'test-comparison.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))
