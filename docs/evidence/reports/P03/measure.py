"""Physical source and crate-root reading measurements for P03."""
from pathlib import Path
import json,subprocess
out=Path(__file__).resolve().parent;root=out.parents[3]
baseline=json.loads((out/'baseline.json').read_text());before=baseline['lines']
paths=sorted([*(root/'src').rglob('*.rs'),*(root/'crates').rglob('*.rs')])
after={str(p.relative_to(root)):len(p.read_text().splitlines()) for p in paths}
changed=[p for p in sorted(set(before)|set(after)) if before.get(p)!=after.get(p)]
words={}
for crate in ['session','ui']:
    original=(out/(crate+'-lib.before.rs.txt')).read_text()
    current=(root/'crates'/crate/'src/lib.rs').read_text()
    words[crate]={'before':len(original.split()),'after':len(current.split())}
data={'scope':'Physical lines in first-party src/ and crates/ Rust files; whitespace-separated words in the two crate roots only. No session-wide tokenizer or tool-token savings claim.', 'before_revision':baseline['revision'],'before_files_above_2500':sum(n>2500 for n in before.values()),'after_files_above_2500':sum(n>2500 for n in after.values()),'root_words':words,'files':{p:{'before':before.get(p,0),'after':after.get(p,0)} for p in changed},'all_after_lines':after}
(out/'after.json').write_text(json.dumps(data,indent=2)+'\n')
text='## Before/After Measurements\n\nPhysical lines, first-party `src/` and `crates/` Rust files (vendor excluded).\n\n| File | Before | After |\n| --- | ---: | ---: |\n'
for p in changed:text+='| `'+p+'` | '+str(before.get(p,0))+' | '+str(after.get(p,0))+' |\n'
text+='\nFiles above 2,500 lines: **'+str(data['before_files_above_2500'])+' → '+str(data['after_files_above_2500'])+'**.\n\n'
text+='Crate-root reading footprint (whitespace-separated source words, not measured model tokens):\n\n| Root | Before words | After words |\n| --- | ---: | ---: |\n'
for c,v in words.items():text+='| `'+c+'/src/lib.rs` | '+str(v['before'])+' | '+str(v['after'])+' |\n'
text+='\nThis measures opening the two crate roots; it does not claim an equivalent reduction in all task context, total code, or model usage. The implementation now lives in the responsibility modules listed above.\n'
(out/'measurements.md').write_text(text)
print(json.dumps({k:v for k,v in data.items() if k not in ('files','all_after_lines')},indent=2))
