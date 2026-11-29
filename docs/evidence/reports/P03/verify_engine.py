"""Prove that the approved multitrack test moves preserve all definitions."""
from verify_moves import inventory
from pathlib import Path
from collections import Counter
import subprocess,json
out=Path(__file__).resolve().parent;root=out.parents[3]
rev=json.loads((out/'baseline.json').read_text())['revision']
path='crates/engine/src/multitrack.rs'
original=subprocess.check_output(['rtk','proxy','git','show',rev+':'+path],cwd=root)
before=Counter(inventory([(path,original)]))
paths=[root/path,*sorted((root/'crates/engine/src/multitrack').glob('*.rs'))]
after=Counter(inventory([(str(p),p.read_bytes()) for p in paths]))
result={'before':sum(before.values()),'after':sum(after.values()),'removed':list((before-after).elements()),'added':list((after-before).elements())}
(out/'engine-definitions-comparison.json').write_text(json.dumps(result,indent=2)+'\n')
assert before==after,result
print('Preserved all',sum(before.values()),'multitrack definitions, including callback and tests.')
