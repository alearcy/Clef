#!/usr/bin/env python3
"""Builds the D149 mockup boards (*.dc.html, canvas.json) from icons.json."""
import json, os
from html import escape
here = os.path.dirname(os.path.abspath(__file__)); I = json.load(open(here + '/icons.json')); BY = {i['id']: i for i in I}
IT = dict(violin='violino violini', viola='viole', cello='violoncello violoncelli celli cellos', doubleBass='contrabbasso contrabbassi basses', harp='arpa arpe', strings='archi', piccolo='ottavino', flute='flauto flauti', recorder='flauto dolce', oboe='oboi', englishHorn='corno inglese cor anglais', clarinet='clarinetto clarinetti', bassClarinet='clarinetto basso', bassoon='fagotto fagotti', contrabassoon='controfagotto', saxophone='sassofono sax', horn='corno corni', trumpet='tromba trombe', flugelhorn='flicorno', trombone='tromboni', bassTrombone='trombone basso', euphonium='eufonio', tuba='tube', timpani='timpano', snare='rullante', bassDrum='grancassa', cymbals='piatti', gong='tam', triangle='triangolo', tambourine='tamburello', drumKit='batteria', mallets='percussioni', grandPiano='pianoforte coda', uprightPiano='pianoforte verticale', electricPiano='piano elettrico rhodes', harpsichord='clavicembalo', pipeOrgan='organo canne', hammondOrgan='organo hammond', classicalGuitar='chitarra classica', acousticGuitar='chitarra acustica', electricGuitar='chitarra elettrica', bassGuitar='basso elettrico', analogSynth='sintetizzatore analogico', modularSynth='sintetizzatore modulare', voice='voce voci', choir='coro', accordion='fisarmonica', bagpipes='cornamusa', dialogue='dialogo', drone='bordone', microphone='microfono', headphones='cuffie', speaker='altoparlante')
HEAD = '''<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>%s</title>
<script src="./support.js"></script>
</head>
<body>
<x-dc>
<helmet>
<style>
body{margin:0}
a{color:#78B5AA}a:hover{color:#A5D2CA}
</style>
</helmet>
'''
ROOT = "box-sizing:border-box;padding:32px;background:#101A1C;color:#E3E8E5;font-family:-apple-system,'SF Pro Text',system-ui,sans-serif;font-size:13px;"
def tail(w, h, js='class Component extends DCLogic { renderVals() { return {}; } }'):
    return '\n</x-dc>\n<script type="text/x-dc" data-dc-script data-props=\'{"$preview":{"width":%d,"height":%d}}\'>\n%s\n</script>\n</body>\n</html>\n' % (w, h, js)
FB = lambda i: ('translate(3.6 3.6) scale(.82)', 'translate(0 0) scale(.82)') if i['ensemble'] == 'side' else ('translate(0 3.6) scale(.82)', 'translate(3.6 0) scale(.82)')
def g(i, extra=''): return f'<g {extra}><path d="{i["s"]}" fill="none" stroke="currentColor" stroke-width="1.25" stroke-linecap="round" stroke-linejoin="round"></path><path d="{i["f"]}" fill="currentColor"></path></g>'
count = [0]
def svg(id, px, ens=False, style=''):
    i = BY[id]; o = f'<svg aria-hidden="true" width="{px}" height="{px}" viewBox="0 0 20 20" style="flex:none;{style}">'
    if not ens: return o + g(i) + '</svg>'
    count[0] += 1; m = f'm{count[0]}'; F, B = FB(i)
    return (o + f'<mask id="{m}" maskUnits="userSpaceOnUse" x="0" y="0" width="20" height="20"><rect width="20" height="20" fill="#fff"></rect><g transform="{F}"><path d="{i["s"]}" fill="#000" stroke="#000" stroke-width="{i["halo"] + 1.2}"></path><path d="{i["f"]}" stroke="#000" stroke-width="{i["halo"]}"></path></g></mask>'
            + f'<g mask="url(#{m})" opacity=".62">' + g(i, f'transform="{B}"') + '</g>' + g(i, f'transform="{F}"') + '</svg>')
KIND = {'midi': '<rect x="2.1" y="3.6" width="15.8" height="12.8" rx="1.4" fill="none" stroke="currentColor" stroke-width="1.5"></rect><path d="M6.3 3.6h2.2v7.1h-2.2zM11.5 3.6h2.2v7.1h-2.2z" fill="currentColor"></path>',
        'audio': ''.join(f'<rect x="{x-1.2}" y="{10-h/2}" width="2.4" height="{h}" rx="1.2" fill="currentColor"></rect>' for x, h in ((2, 6), (6, 14), (10, 20), (14, 10), (18, 6)))}
def kind(k, px=16): return f'<svg aria-hidden="true" width="{px}" height="{px}" viewBox="0 0 20 20" style="flex:none">{KIND[k]}</svg>'
def cap(t): return f'<div style="font-size:12px;color:#A4B5AE">{t}</div>'

# ------------------------------------------------------------- 1 picker
data = [dict(id=i['id'], n=i['name'], g=i['family'], s=i['s'], f=i['f'], e=i['ensemble'], h=i['halo'], w=IT.get(i['id'], '')) for i in I]
W, H = 940, 640
main = HEAD % 'Track icon picker' + f'''<div style="width:{W}px;height:{H}px;{ROOT}display:flex;gap:28px">
<div style="width:320px;display:flex;flex-direction:column;gap:14px">
<h1 style="margin:0;font-size:18px">Choose Track Icon</h1>
<div style="color:#A4B5AE;line-height:19px">Opens on the track's icon (double-click), from its context menu or from the command. A click applies the icon to every selected track and closes the picker. Try it here.</div>
<div style="background:#172326;border:1px solid #2B3B3D">
<sc-for list="{{{{ rows }}}}" as="r" hint-placeholder-count="3"><button onClick="{{{{ r.pick }}}}" style="width:100%;height:40px;display:flex;align-items:center;gap:6px;border:0;border-bottom:1px solid #2B3B3D;box-shadow:{{{{ r.edge }}}};background:{{{{ r.back }}}};color:#E3E8E5;padding:0 8px 0 0;font:700 13px -apple-system,system-ui,sans-serif;text-align:left"><span style="width:4px;height:39px;background:{{{{ r.colour }}}};margin-right:4px"></span><span style="color:#A4B5AE;display:flex"><svg aria-hidden="true" width="16" height="16" viewBox="0 0 20 20"><g opacity="{{{{ r.i.o }}}}" transform="{{{{ r.i.B }}}}"><path d="{{{{ r.i.s }}}}" fill="none" stroke="currentColor" stroke-width="1.25" stroke-linecap="round" stroke-linejoin="round"></path><path d="{{{{ r.i.f }}}}" fill="currentColor"></path></g><g transform="{{{{ r.i.F }}}}"><path d="{{{{ r.i.s }}}}" fill="{{{{ r.i.hole }}}}" stroke="{{{{ r.i.hole }}}}" stroke-width="{{{{ r.i.sw }}}}"></path><path d="{{{{ r.i.f }}}}" stroke="{{{{ r.i.hole }}}}" fill="none" stroke-width="{{{{ r.i.fw }}}}"></path><path d="{{{{ r.i.s }}}}" fill="none" stroke="currentColor" stroke-width="1.25" stroke-linecap="round" stroke-linejoin="round"></path><path d="{{{{ r.i.f }}}}" fill="currentColor"></path></g></svg></span><span style="flex:1">{{{{ r.name }}}}</span></button></sc-for></div>
<div style="color:#A4B5AE;line-height:19px">Each instrument is followed by its ensemble. Search works in English and Italian: try <b style="color:#E3E8E5">viole</b> or <b style="color:#E3E8E5">chitarra</b>.</div>
</div>
<div style="width:528px;height:576px;box-sizing:border-box;background:#172326;border:1.25px solid #48565A;border-radius:8px;box-shadow:0 10px 30px #0008;padding:14px;display:flex;flex-direction:column;gap:10px">
<div style="display:flex;align-items:center;gap:10px"><b style="flex:1;font-size:14px">{{{{ heading }}}}</b><button onClick="{{{{ byName }}}}" style="height:26px;border:0;border-radius:4px;background:#1F2F32;color:#E3E8E5;padding:0 12px;font:12px -apple-system,system-ui,sans-serif">From Name</button><button onClick="{{{{ clear }}}}" style="height:26px;border:0;border-radius:4px;background:#1F2F32;color:#E3E8E5;padding:0 12px;font:12px -apple-system,system-ui,sans-serif">No Icon</button></div>
<input id="q" aria-label="Search icons" placeholder="Search icons" value="{{{{ q }}}}" onInput="{{{{ setQ }}}}" style="height:28px;box-sizing:border-box;border:1px solid #3A4D50;border-radius:4px;background:#1F2F32;color:#E3E8E5;padding:0 10px;font:13px -apple-system,system-ui,sans-serif">
<div style="flex:1;min-height:0;display:flex;gap:12px">
<div style="width:148px;display:flex;flex-direction:column;gap:1px"><sc-for list="{{{{ fams }}}}" as="f" hint-placeholder-count="13"><button onClick="{{{{ f.pick }}}}" style="height:28px;border:0;border-radius:4px;background:{{{{ f.back }}}};color:#E3E8E5;text-align:left;padding:0 8px;font:12px -apple-system,system-ui,sans-serif;font-weight:{{{{ f.weight }}}}">{{{{ f.n }}}}</button></sc-for></div>
<div style="flex:1;overflow-y:auto;color-scheme:dark;scrollbar-width:thin;display:flex;flex-direction:column;gap:10px"><sc-for list="{{{{ groups }}}}" as="gr" hint-placeholder-count="2"><div><div style="font-size:11px;color:#A4B5AE;padding:0 0 4px 4px">{{{{ gr.n }}}}</div><div style="display:grid;grid-template-columns:repeat(8,minmax(0,1fr));gap:2px"><sc-for list="{{{{ gr.items }}}}" as="i" hint-placeholder-count="16"><button title="{{{{ i.n }}}}" aria-label="{{{{ i.n }}}}" onClick="{{{{ i.pick }}}}" onMouseEnter="{{{{ i.over }}}}" style="height:40px;border:0;border-radius:4px;background:{{{{ i.back }}}};color:#E3E8E5;display:flex;align-items:center;justify-content:center;padding:0"><svg aria-hidden="true" width="26" height="26" viewBox="0 0 20 20"><g opacity="{{{{ i.o }}}}" transform="{{{{ i.B }}}}"><path d="{{{{ i.s }}}}" fill="none" stroke="currentColor" stroke-width="1.25" stroke-linecap="round" stroke-linejoin="round"></path><path d="{{{{ i.f }}}}" fill="currentColor"></path></g><g transform="{{{{ i.F }}}}"><path d="{{{{ i.s }}}}" fill="{{{{ i.hole }}}}" stroke="{{{{ i.hole }}}}" stroke-width="{{{{ i.sw }}}}"></path><path d="{{{{ i.f }}}}" fill="none" stroke="{{{{ i.hole }}}}" stroke-width="{{{{ i.fw }}}}"></path><path d="{{{{ i.s }}}}" fill="none" stroke="currentColor" stroke-width="1.25" stroke-linecap="round" stroke-linejoin="round"></path><path d="{{{{ i.f }}}}" fill="currentColor"></path></g></svg></button></sc-for></div></div></sc-for><sc-if value="{{{{ none }}}}" hint-placeholder-val="{{{{ false }}}}"><div style="color:#74847D;padding:8px 4px">No icon matches this search.</div></sc-if></div></div>
<div style="height:18px;font-size:12px;color:#A4B5AE">{{{{ hint }}}}</div>
</div></div>'''
js = 'const DATA=' + json.dumps(data, ensure_ascii=False).replace('</', '<\\/') + r''';
const ALL=[]; for(const d of DATA){ ALL.push({key:d.id,d,ens:false,n:d.n}); if(d.e) ALL.push({key:d.id+'.ensemble',d,ens:true,n:d.n+' Ensemble'}); }
const FAMS=['All',...new Set(DATA.map((d)=>d.g))];
const KM={g:'Track',s:'M3.5 3.6L16.5 3.6C17.3 3.6 17.9 4.2 17.9 5L17.9 15C17.9 15.8 17.3 16.4 16.5 16.4L3.5 16.4C2.7 16.4 2.1 15.8 2.1 15L2.1 5C2.1 4.2 2.7 3.6 3.5 3.6Z',f:'M6.3 3.6L8.5 3.6L8.5 10.7L6.3 10.7ZM11.5 3.6L13.7 3.6L13.7 10.7L11.5 10.7Z',e:''};
function art(d,ens,hole){ const side=d.e==='side'; return {s:d.s,f:d.f,hole:ens?hole:'none',sw:ens?d.h+1.2:0,fw:ens?d.h:0,o:ens?.62:0,
  F:ens?(side?'translate(3.6 3.6) scale(.82)':'translate(0 3.6) scale(.82)'):'', B:ens?(side?'translate(0 0) scale(.82)':'translate(3.6 0) scale(.82)'):''}; }
const find=(k)=>ALL.find((a)=>a.key===k);
const NAMES={0:'violin.ensemble',1:'cello',2:'horn.ensemble'};
class Component extends DCLogic {
  state={q:'',fam:'All',row:0,hover:'',icons:['violin.ensemble',null,null]};
  put(k){ this.setState((s)=>({icons:s.icons.map((x,n)=>n===s.row?k:x)})); }
  renderVals(){
    const s=this.state,q=s.q.trim().toLowerCase();
    const hit=ALL.filter((a)=>q?(a.n+' '+a.d.w+' '+a.d.g).toLowerCase().includes(q):s.fam==='All'||a.d.g===s.fam);
    const groups=FAMS.slice(1).map((n)=>({n,items:hit.filter((a)=>a.d.g===n).map((a)=>{const back=s.icons[s.row]===a.key?'#336A64':'#172326';return {...art(a.d,a.ens,back),n:a.n,back,pick:()=>this.put(a.key),over:()=>this.setState({hover:a.n})};})})).filter((x)=>x.items.length);
    const T=[['Violins I Legato','#78B5AA'],['Solo Cello','#B79A5B'],['Horns 1-4 Sustain','#B8776A']];
    return {q:s.q,setQ:(e)=>this.setState({q:e.target.value}),groups,none:!groups.length,hint:s.hover||(q?hit.length+' icons':'137 drawings, 80 more as ensembles'),
      heading:'Icon for '+T[s.row][0],byName:()=>this.put(NAMES[s.row]),clear:()=>this.put(null),
      fams:FAMS.map((n)=>({n,weight:!q&&n===s.fam?700:400,back:!q&&n===s.fam?'#1F2F32':'transparent',pick:()=>this.setState({fam:n,q:''})})),
      rows:T.map(([name,colour],n)=>{const a=s.icons[n]&&find(s.icons[n]);const back=n===s.row?'#1B3032':'#172326';return {name,colour,back,edge:n===s.row?'inset 0 0 0 1.5px #78B5AA':'none',i:art(a?a.d:KM,a?a.ens:false,back),pick:()=>this.setState({row:n})};})};
  }
}'''
js = js.replace('80 more', f"{sum(bool(i['ensemble']) for i in I)} more").replace('137 drawings', f'{len(I)} drawings')
open(here + '/Main.dc.html', 'w').write(main + tail(W, H, js))

# ------------------------------------------------------------- 2 in place
T = [('Strings', '#78B5AA', 'strings', 0, 'folder'), ('Violins I Legato', '#78B5AA', 'violin', 1, 1), ('Violins II Legato', '#6F9FC4', 'violin', 1, 1), ('Violas Legato', '#B79A5B', 'viola', 1, 1), ('Solo Cello', '#B8776A', 'cello', 0, 1), ('Basses', '#9A86BD', 'doubleBass', 1, 1),
     ('Flutes 1-2', '#8FB77E', 'flute', 1, 0), ('Horns 1-4', '#C08A4E', 'horn', 1, 0), ('Timpani', '#B06A7C', 'timpani', 0, 0), ('Modular Drone', '#8B6FA8', 'modularSynth', 0, 0), ('Dialogue', '#6E9AB8', None, 0, 0)]
def hdr(t):
    name, col, ic, ens, nest = t; fold = nest == 'folder'
    glyph = svg(ic, 16, ens) if ic else kind('audio')
    chev = '<svg aria-hidden="true" width="12" height="12" viewBox="0 0 20 20" style="flex:none"><path d="M3 7l7 7 7-7" fill="none" stroke="#E3E8E5" stroke-width="2"></path></svg>' if fold else ''
    b = ''.join(f'<span style="width:22px;height:20px;line-height:20px;text-align:center;border-radius:4px;background:#1F2F32;font-size:11px">{x}</span>' for x in 'MS')
    return f'<div style="height:36px;box-sizing:border-box;display:flex;align-items:center;gap:6px;border-bottom:1px solid #2B3B3D;padding:0 19px 0 {14 if nest == 1 else 0}px;background:{"#1C2C2F" if fold else "#172326"}"><span style="width:4px;height:35px;background:{col}"></span>{chev}<span style="display:flex;color:{col if fold else "#A4B5AE"}">{glyph}</span><b style="flex:1;white-space:nowrap">{name}</b><span style="display:flex;gap:2px">{b}</span></div>'
def strip(t, icons=True):
    name, col, ic, ens, _ = t; ws = name.split(' '); lines = [name] if len(name) < 12 else [' '.join(ws[:-1]), ws[-1]]
    glyph = svg(ic, 20, ens) if ic else kind('audio', 18)
    ms = ''.join(f'<span style="flex:1;height:20px;line-height:20px;text-align:center;border-radius:4px;background:#1F2F32;font-size:11px">{x}</span>' for x in 'MS')
    row = f'<div style="height:22px;display:flex;align-items:center;justify-content:center;color:#A4B5AE">{glyph}</div>' if icons else ''
    return f'<div style="width:92px;height:236px;box-sizing:border-box;padding:8px 5px 6px;background:#172326;border-right:1px solid #101A1C;display:flex;flex-direction:column;gap:6px"><div style="flex:1;position:relative"><span style="position:absolute;left:18px;top:0;bottom:0;width:4px;border-radius:2px;background:#101A1C"></span><span style="position:absolute;left:9px;top:18px;width:22px;height:34px;border-radius:3px;background:#C9D0CD"></span><span style="position:absolute;right:4px;top:0;bottom:0;width:14px;background:#101A1C"></span></div><div style="display:flex;gap:4px">{ms}</div><div style="height:20px;line-height:20px;text-align:center;border-radius:4px;background:#1F2F32;font-size:12px">Master</div>{row}<b style="height:36px;box-sizing:border-box;border:1px solid {col};background:{col}40;border-radius:4px;display:flex;flex-direction:column;align-items:center;justify-content:center;line-height:15px;white-space:nowrap">{"".join(f"<span>{x}</span>" for x in lines)}</b></div>'
W2, H2 = 1140, 540
sel = T[1]
chan = f'<div style="width:208px;background:#172326;border-radius:6px;padding:10px 8px;box-sizing:border-box;display:flex;flex-direction:column;gap:10px"><div style="display:flex;align-items:center;gap:6px"><span style="display:flex;color:#A4B5AE">{svg("violin", 20, True)}</span><b style="flex:1">{sel[0]}</b></div><div style="display:flex;font-size:12px"><span style="width:62px;color:#A4B5AE">Record</span><span>Global (Merge) ▾</span></div><div style="display:flex;font-size:12px"><span style="width:62px;color:#A4B5AE">Delay</span><span>0.0 ms</span></div></div>'
use = HEAD % 'Icons in place' + f'''<div style="width:{W2}px;height:{H2}px;{ROOT}display:flex;gap:40px">
<div style="width:320px;display:flex;flex-direction:column;gap:10px"><h1 style="margin:0;font-size:18px">Track headers</h1>{cap("16 px, in the place of the MIDI or audio glyph. Dialogue has no icon and keeps the audio glyph. A folder's icon replaces the folder glyph.")}<div style="border:1px solid #2B3B3D">{"".join(map(hdr, T))}</div></div>
<div style="display:flex;flex-direction:column;gap:28px"><div style="display:flex;flex-direction:column;gap:10px"><h2 style="margin:0;font-size:18px">Mixer</h2>{cap("20 px above the name box; the fader gives up 28 px while Mixer icons are on.")}<div style="display:flex">{"".join(strip(t) for t in (T[1], T[3], T[4], T[6], T[7], T[9], T[10]))}</div></div>
<div style="display:flex;flex-direction:column;gap:10px"><h2 style="margin:0;font-size:18px">Channel strip</h2>{cap("20 px before the name in the strip's header.")}{chan}</div></div>
</div>'''
open(here + '/InPlace.dc.html', 'w').write(use + tail(W2, H2))

# ------------------------------------------------------------- 3 settings and menu
def check(on, t): 
    m = '<path d="M4 8.5l3 3 6-7" fill="none" stroke="#E3E8E5" stroke-width="2"></path>' if on else ''
    return f'<label style="display:flex;align-items:center;gap:8px;height:24px"><svg aria-hidden="true" width="16" height="16" viewBox="0 0 17 17"><rect x=".5" y=".5" width="16" height="16" rx="3" fill="{"#336A64" if on else "#1F2F32"}" stroke="#3A4D50"></rect>{m}</svg>{t}</label>'
def item(t, dim=False, k=''): return f'<div style="height:24px;display:flex;align-items:center;padding:0 12px;color:{"#74847D" if dim else "#E3E8E5"}"><span style="flex:1">{t}</span>{k}</div>'
line = '<div style="height:1px;background:#2B3B3D;margin:4px 0"></div>'
W3, H3 = 860, 360
st = HEAD % 'Settings and menu' + f'''<div style="width:{W3}px;height:{H3}px;{ROOT}display:flex;gap:40px">
<div style="flex:1;display:flex;flex-direction:column;gap:12px"><h1 style="margin:0;font-size:18px">Settings, Appearance page</h1>
<div style="background:#101A1C;border:1px solid #2B3B3D;border-radius:6px;padding:18px;display:flex;flex-direction:column;gap:14px"><b>Appearance</b>
<div style="display:flex"><span style="width:160px;color:#A4B5AE">Interface scale</span><span style="display:flex;gap:2px;font-size:12px">{"".join(f'<span style="padding:4px 12px;border-radius:4px;background:{"#336A64" if x == "100 %" else "#1F2F32"}">{x}</span>' for x in ("100 %", "110 %", "125 %", "150 %"))}</span></div>
<div style="display:flex"><span style="width:160px;color:#A4B5AE;line-height:24px">Track icons</span><div>{check(1, "Track headers")}{check(1, "Folders")}{check(1, "Mixer")}{check(1, "Channel strip")}<div style="font-size:11px;color:#A4B5AE;margin-top:4px;line-height:15px">Where a chosen icon is shown. Without it, headers show the MIDI, audio or folder glyph.</div></div></div></div></div>
<div style="width:260px;display:flex;flex-direction:column;gap:12px"><h2 style="margin:0;font-size:18px">Track context menu</h2>
<div style="background:#172326;border:1px solid #3A4D50;border-radius:6px;padding:6px 0">{item("Rename...")}{item("Track Height", k="▸")}{line}{item("Track Colours...")}{item("Reset Track Colours")}{item("Random Track Colours")}{line}{item("<b>Track Icons...</b>")}{item("<b>Track Icons from Names</b>")}{item("<b>Remove Track Icons</b>")}</div>{cap("Three tracks selected. With one: Track Icon..., Track Icon from Name, Remove Track Icon.")}</div>
</div>'''
open(here + '/Settings.dc.html', 'w').write(st + tail(W3, H3))

# ------------------------------------------------------------- 4 whole set
W4 = 1320
secs = ''
for f in dict.fromkeys(i['family'] for i in I):
    c = ''.join(f'<div style="display:flex;flex-direction:column;gap:6px"><div style="display:flex;align-items:flex-end;gap:6px;height:44px">{svg(i["id"], 44)}{svg(i["id"], 44, True) if i["ensemble"] else ""}{svg(i["id"], 16, False, "color:#A4B5AE")}{svg(i["id"], 16, True, "color:#A4B5AE") if i["ensemble"] else ""}</div><span style="font-size:12px;color:#A4B5AE">{escape(i["name"])}</span></div>' for i in I if i['family'] == f)
    secs += f'<section><h2 style="margin:0 0 12px;font-size:15px">{f}</h2><div style="display:grid;grid-template-columns:repeat(8,minmax(0,1fr));gap:16px 12px">{c}</div></section>'
rows = sum(-(-sum(i['family'] == f for i in I) // 8) for f in dict.fromkeys(i['family'] for i in I)); H4 = 64 + 50 + rows * 81 + 12 * 43
allb = HEAD % 'The whole set' + f'<div style="width:{W4}px;height:{H4}px;{ROOT}display:flex;flex-direction:column;gap:28px"><div style="display:flex;flex-direction:column;gap:6px"><h1 style="margin:0;font-size:18px">The whole set</h1>{cap("Large to judge the drawing, small at the 16 px of a track header. The second drawing is the ensemble.")}</div>{secs}</div>'
open(here + '/Set.dc.html', 'w').write(allb + tail(W4, H4))

boards = {'Main.dc.html': dict(x=0, y=0, w=W, h=H, title='1 · Icon picker', is_interactive=True), 'InPlace.dc.html': dict(x=W + 80, y=0, w=W2, h=H2, title='2 · Headers, mixer, channel strip'),
          'Settings.dc.html': dict(x=W + W2 + 160, y=0, w=W3, h=H3, title='3 · Settings and menu'), 'Set.dc.html': dict(x=0, y=H + 120, w=W4, h=H4, title='4 · The whole set')}
json.dump(dict(v=3, createdOnFiles=dict(v=1, at='2026-12-25T15:00:00Z'), title='Track icons (D149)', launch=dict(view='canvas'), pages=[], boards=boards, order=list(boards), notes={}, designSystems=[]), open(here + '/canvas.json', 'w'), ensure_ascii=False)
