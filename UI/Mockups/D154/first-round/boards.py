#!/usr/bin/env python3
"""Builds the D154 mockup boards (*.dc.html, canvas.json): three proposals for orchestrating a MIDI or audio part."""
import json, os
here = os.path.dirname(os.path.abspath(__file__))
icons = {i['id']: i for i in json.load(open(f'{here}/../../D149/icons.json'))}
F = "-apple-system,'SF Pro Text',system-ui,sans-serif"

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
button{font-family:inherit;cursor:pointer}
button:focus-visible{outline:1.5px solid #78B5AA;outline-offset:1px}
</style>
</helmet>
'''

def page(file, title, w, h, body, js):
    root = f'<div style="width:{w}px;height:{h}px;box-sizing:border-box;padding:24px;background:#0B1213;color:#E3E8E5;font-family:{F};font-size:12px;display:flex;flex-direction:column;gap:14px">'
    tail = '</div>\n</x-dc>\n<script type="text/x-dc" data-dc-script data-props=\'{"$preview":{"width":%d,"height":%d}}\'>\n%s\n</script>\n</body>\n</html>\n' % (w, h, js)
    open(f'{here}/{file}', 'w', encoding='utf-8').write(HEAD % title + root + body + tail)

def head(t, c): return f'<div style="display:flex;flex-direction:column;gap:4px;flex:none"><h1 style="margin:0;font-size:18px;line-height:22px">{t}</h1><div style="font-size:13px;line-height:18px;color:#A4B5AE;max-width:1240px">{c}</div></div>'
def svg(p, px=16, col='currentColor', w=1.6): return f'<svg aria-hidden="true" width="{px}" height="{px}" viewBox="0 0 20 20" style="flex:none" fill="none" stroke="{col}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round">{p}</svg>'
PLAY = '<path d="M5 3L16 10L5 17Z" fill="currentColor"></path>'; STOP = '<path d="M4 4H16V16H4Z" fill="currentColor"></path>'
START = '<path d="M4 4V16M16 4L7 10L16 16Z" fill="currentColor"></path>'; REC = '<circle cx="10" cy="10" r="6" fill="currentColor"></circle>'
DOWN = '<path d="M4 7L10 13L16 7"></path>'; LINK = '<path d="M8 12L12 8M9 6L11 4A3.6 3.6 0 0 1 16 9L14 11M11 14L9 16A3.6 3.6 0 0 1 4 11L6 9"></path>'
PLUS = '<path d="M10 4V16M4 10H16"></path>'; SEARCH = '<circle cx="8.5" cy="8.5" r="5"></circle><path d="M12.5 12.5L17 17"></path>'
WAVE = '<path d="M2 10H4M6 7V13M9 3V17M12 6V14M15 8V12M17 10H18.500"></path>'
MIDI = '<rect x="2.1" y="3.6" width="15.8" height="12.8" rx="1.4"></rect><path d="M6.3 3.6h2.2v7.1h-2.2zM11.500 3.6h2.2v7.1h-2.2z" fill="currentColor" stroke="none"></path>'

def transport(active):
    t = ''.join(f'<span style="display:flex;width:26px;justify-content:center">{svg(p, 15)}</span>' for p in (START, PLAY, STOP, REC))
    v = ''.join(f'<span style="font-size:11px;letter-spacing:.3px;color:{"#78B5AA" if x == active else "#A4B5AE"}">{x}</span>' for x in active_views(active))
    return f'''<div style="height:46px;flex:none;background:#172326;border-radius:6px 6px 0 0;display:flex;align-items:center;gap:14px;padding:0 14px"><span style="display:flex">{t}</span>
<span style="font-size:11px;color:#A4B5AE">BPM</span><span style="background:#1F2F32;border-radius:4px;padding:4px 14px 4px 8px">80.00</span>
<span style="background:#0C1416;border-radius:4px;padding:4px 10px;font-variant-numeric:tabular-nums;letter-spacing:1px">9.1.000</span><span style="flex:1"></span><span style="display:flex;gap:22px">{v}</span></div>'''
def active_views(a): return ['SEQUENCER', 'EDITOR'] + (['ORCHESTRA'] if a == 'ORCHESTRA' else []) + ['FX RACKS', 'MIXER']
def window(tr, body, status): return f'<div style="flex:1;min-height:0;display:flex;flex-direction:column;background:#101A1C;border-radius:8px;overflow:hidden;box-shadow:0 0 0 1px #2B3B3D">{tr}{body}<div style="height:26px;flex:none;display:flex;align-items:center;padding:0 14px;font-size:11px;color:#A4B5AE"><span style="flex:1">{status}</span><span style="display:flex;gap:20px"><span>VISIBILITY</span><span>ASSISTANT</span><span>BROWSER</span></span></div></div>'
def cap(t): return f'<div style="font-size:11px;font-weight:700;color:#A4B5AE">{t}</div>'
def btn(label, click, bg='#1F2F32', extra='', attr=''): return f'<button onClick="{{{{ {click} }}}}" {attr} style="height:24px;border:0;border-radius:4px;background:{bg};color:#E3E8E5;font-size:12px;padding:0 10px;white-space:nowrap;{extra}">{label}</button>'
def lamp(x): return f'<span style="width:20px;height:18px;line-height:18px;text-align:center;border-radius:4px;background:#1F2F32;font-size:11px;font-weight:700">{x}</span>'
MS = f'<span style="display:flex;gap:2px;flex:none">{lamp("M")}{lamp("S")}</span>'

# ---------------------------------------------------------------- shared data and logic of the boards
ICON = {k: [icons[k]['f'], icons[k]['s']] for k in ('flute', 'oboe', 'clarinet', 'bassoon', 'horn', 'violin', 'viola', 'cello', 'doubleBass')}
VOICES = [
    [(0,3,81),(3,1,79),(4,4,77),(8,2,76),(10,2,77),(12,4,74),(16,3,79),(19,1,81),(20,4,81),(24,2,81),(26,2,79),(28,4,77)],
    [(0,4,74),(4,4,74),(8,4,72),(12,4,69),(16,4,74),(20,4,74),(24,4,73),(28,4,74)],
    [(0,4,69),(4,4,70),(8,4,67),(12,4,65),(16,4,70),(20,4,69),(24,2,69),(26,2,67),(28,4,69)],
    [(0,4,62),(4,2,62),(6,2,65),(8,4,64),(12,4,57),(16,4,62),(20,4,65),(24,4,64),(28,4,62)],
    [(0,4,50),(4,4,46),(8,4,48),(12,4,50),(16,4,43),(20,4,41),(24,4,45),(28,4,38)]]
NOTES = [[s, l, p, v] for v, line in enumerate(VOICES) for s, l, p in line]
COL = ['#DB8A72', '#D9AE52', '#86B878', '#5FB4BC', '#8FA5DE']
SHARED = 'const IC=' + json.dumps(ICON) + ';\nconst NOTES=' + json.dumps(NOTES) + ';\nconst COL=' + json.dumps(COL) + r''';
const VN=['Melody','Second','Middle','Tenor','Bass'];
const NN=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];
const nm=(p)=>NN[p%12]+(Math.floor(p/12)-2);
const R={flute:[60,96],oboe:[58,91],clarinet:[50,94],bassoon:[34,75],horn:[34,77],violin:[55,103],viola:[48,91],cello:[36,76],doubleBass:[28,67]};
const P=(id,name,ic,v,o)=>({id,name,ic,v,oct:0,rh:'Held',art:'From the notes',...(o||{})});
const fold=(p,r)=>{while(p<r[0])p+=12;while(p>r[1])p-=12;return p;};
const RH={Held:'M1 7H43',Pattern:'M2 11V3M8 11V8M14 11V8M20 11V3M26 11V8M32 11V8M38 11V3M43 11V8',Arpeggio:'M1 11H8M10 8H17M19 5H26M28 2H35M37 5H43'};
const octs=(n)=>n>0?'+'+n:n<0?'\u2212'+(-n):'0';
'''

# ================================================================ A  Orchestra view
W, H = 1440, 975
PX, LO, HI = 560, 26, 100
def keys():
    black = {1, 3, 6, 8, 10}; k = PX / (HI - LO); out = ''
    for p in range(LO, HI):
        out += f'<span style="position:absolute;left:{(p-LO)*k:.1f}px;top:0;width:{k-0.8:.1f}px;height:{13 if p%12 in black else 22}px;background:{"#26373A" if p%12 in black else "#B9C3BF"}"></span>'
        if p % 12 == 0: out += f'<span style="position:absolute;left:{(p-LO)*k+k+1:.1f}px;top:23px;font-size:11px;line-height:12px;color:#A4B5AE">C{p//12-2}</span>'
    return out
toolrow = f'''<div style="height:38px;flex:none;display:flex;align-items:center;gap:9px;padding:0 2px;white-space:nowrap">
<span style="display:flex;align-items:center;gap:6px;background:#1F2F32;border-radius:4px;height:24px;padding:0 8px">{svg(WAVE, 14, "#A4B5AE")}<b>Suno Strings</b><span style="color:#A4B5AE">bars 9–16 · {len(NOTES)} notes, from audio</span>{svg(DOWN, 11, w=2)}</span>
{btn("Adjust Transcription…", "nop")}
<span style="color:#A4B5AE;margin-left:6px">Voices</span><span style="display:flex;gap:2px">{btn("Auto · 5", "nop", "#336A64")}</span>
<span style="color:#A4B5AE">Lines</span><span style="display:flex;gap:2px">{btn("Follow", "nop", "#336A64", attr='title="Each voice keeps the smallest steps"')}{btn("Top down", "nop")}</span>
<span style="flex:1"></span>
<span style="display:flex;align-items:center;gap:6px;color:{{{{ stCol }}}}">{svg(LINK, 14)}{{{{ stText }}}}</span>
<button onClick="{{{{ write }}}}" style="height:24px;border:0;border-radius:4px;background:#336A64;color:#E3E8E5;font-size:12px;padding:0 14px">{{{{ stBtn }}}}</button></div>'''
palette = f'''<div style="width:300px;flex:none;background:#172326;border-radius:6px 0 0 6px;box-sizing:border-box;padding:8px 10px;display:flex;flex-direction:column;gap:3px">
<div style="display:flex;height:18px;align-items:center">{cap("VOICES")}<span style="flex:1;text-align:right;font-size:11px;color:#A4B5AE">{{{{ hint }}}}</span></div>
<sc-for list="{{{{ voices }}}}" as="v" hint-placeholder-count="5"><button onClick="{{{{ v.pick }}}}" aria-pressed="{{{{ v.on }}}}" style="height:28px;border:0;border-radius:4px;background:{{{{ v.bg }}}};color:#E3E8E5;display:flex;align-items:center;gap:8px;padding:0 6px;text-align:left;font-size:12px"><span style="width:20px;height:18px;line-height:18px;border-radius:4px;background:{{{{ v.col }}}};color:#101A1C;font-weight:700;font-size:11px;text-align:center;flex:none">{{{{ v.n }}}}</span><span style="width:54px;flex:none">{{{{ v.name }}}}</span><span style="flex:1;min-width:0;font-size:11px;color:{{{{ v.ink }}}};white-space:nowrap;overflow:hidden;text-overflow:ellipsis">{{{{ v.to }}}}</span></button></sc-for></div>'''
RW, RH = 760, 190
roll = f'''<div style="position:relative;flex:1;min-width:0;height:{RH}px;border-radius:0 6px 6px 0;overflow:hidden;background-color:#111C1F;background-image:repeating-linear-gradient(90deg,#3A4D50 0 1px,transparent 1px 12.5%)">
<sc-for list="{{{{ bars }}}}" as="b" hint-placeholder-count="8"><button onClick="{{{{ b.go }}}}" aria-label="{{{{ b.tip }}}}" title="{{{{ b.tip }}}}" style="position:absolute;left:{{{{ b.x }}}}%;top:0;width:12.5%;height:100%;border:0;background:{{{{ b.bg }}}};color:#A4B5AE;font-size:11px;text-align:left;vertical-align:top;padding:0"><span style="position:absolute;left:5px;top:3px">{{{{ b.n }}}}</span></button></sc-for>
<sc-for list="{{{{ notes }}}}" as="n" hint-placeholder-count="40"><button onClick="{{{{ n.pick }}}}" aria-label="{{{{ n.tip }}}}" title="{{{{ n.tip }}}}" style="position:absolute;left:{{{{ n.x }}}}%;top:{{{{ n.y }}}}px;width:{{{{ n.w }}}}%;height:9px;border:0;padding:0;border-radius:3px;background:{{{{ n.col }}}};opacity:{{{{ n.op }}}};box-shadow:{{{{ n.ring }}}}"></button></sc-for></div>'''
rows = f'''<sc-for list="{{{{ rows }}}}" as="r" hint-placeholder-count="14"><sc-if value="{{{{ r.folder }}}}" hint-placeholder-val="{{{{ false }}}}"><div style="height:22px;display:flex;align-items:center;gap:6px;padding:0 10px;font-size:11px;font-weight:700;color:#A4B5AE">{svg(DOWN, 10, w=2.4)}{{{{ r.folder }}}}</div></sc-if>
<sc-if value="{{{{ r.id }}}}" hint-placeholder-val="{{{{ true }}}}"><div style="height:31px;display:flex;align-items:center;background:{{{{ r.bg }}}};box-shadow:{{{{ r.ring }}}};border-radius:4px"><button onClick="{{{{ r.pick }}}}" aria-pressed="{{{{ r.sel }}}}" style="width:236px;height:100%;border:0;background:transparent;color:{{{{ r.ink }}}};display:flex;align-items:center;gap:8px;padding:0;text-align:left;font-size:12px;font-weight:600;flex:none"><span style="width:4px;height:100%;background:{{{{ r.stripe }}}};flex:none"></span><svg aria-hidden="true" width="17" height="17" viewBox="0 0 20 20" style="flex:none;margin-left:12px"><path d="{{{{ r.f }}}}" fill="#A4B5AE" fill-rule="evenodd"></path><path d="{{{{ r.s }}}}" fill="none" stroke="#A4B5AE" stroke-width="1.4"></path></svg><span style="white-space:nowrap">{{{{ r.name }}}}</span><span style="font-size:11px;font-weight:400;color:#E0A05A">{{{{ r.tag }}}}</span></button><span style="width:64px;flex:none">{MS}</span>
<div style="position:relative;width:{PX}px;height:100%;flex:none"><button onClick="{{{{ r.drop }}}}" aria-label="{{{{ r.dropTip }}}}" title="{{{{ r.dropTip }}}}" style="position:absolute;left:{{{{ r.rx }}}}px;width:{{{{ r.rw }}}}px;top:6px;height:19px;border:0;padding:0 0 0 8px;border-radius:4px;background:{{{{ r.barBg }}}};color:#8A9A93;font-size:11px;text-align:left">{{{{ r.rest }}}}</button>
<sc-for list="{{{{ r.chips }}}}" as="c" hint-placeholder-count="1"><span title="{{{{ c.tip }}}}" style="position:absolute;left:{{{{ c.x }}}}px;top:6px;min-width:20px;height:19px;line-height:19px;text-align:center;border-radius:4px;background:{{{{ c.col }}}};color:#101A1C;font-weight:700;font-size:11px;box-shadow:{{{{ c.edge }}}}">{{{{ c.n }}}}</span></sc-for></div>
<span style="width:62px;flex:none;padding-left:14px"><svg aria-hidden="true" width="44" height="14" viewBox="0 0 44 14" fill="none" stroke="{{{{ r.rhCol }}}}" stroke-width="2.4"><path d="{{{{ r.rhd }}}}"></path></svg></span><span style="flex:1;min-width:0;font-size:11px;color:#A4B5AE;white-space:nowrap;overflow:hidden;text-overflow:ellipsis">{{{{ r.art }}}}</span></div></sc-if></sc-for>'''
def field(l, v): return f'<div style="display:flex;align-items:center;min-height:26px;gap:8px"><span style="width:78px;color:#A4B5AE;flex:none">{l}</span>{v}</div>'
seg = lambda lst, grow='flex:1;': f'<div style="display:flex;gap:3px;{grow}flex-wrap:wrap"><sc-for list="{{{{ {lst} }}}}" as="o" hint-placeholder-count="3"><button onClick="{{{{ o.pick }}}}" aria-pressed="{{{{ o.on }}}}" style="height:24px;flex:1 1 auto;border:0;border-radius:4px;background:{{{{ o.bg }}}};color:#E3E8E5;font-size:12px;padding:0 8px;white-space:nowrap">{{{{ o.t }}}}</button></sc-for></div>'
card = f'''<div style="width:290px;flex:none;background:#172326;border-radius:6px;box-sizing:border-box;padding:14px;display:flex;flex-direction:column;gap:9px">
<div style="display:flex;align-items:baseline;gap:8px"><b style="font-size:13px">{{{{ p.name }}}}</b><span style="font-size:11px;color:#A4B5AE">{{{{ p.sub }}}}</span></div>
{cap("PLAYS")}
<div style="display:flex;gap:4px"><sc-for list="{{{{ p.vs }}}}" as="v" hint-placeholder-count="5"><button onClick="{{{{ v.pick }}}}" aria-pressed="{{{{ v.on }}}}" aria-label="{{{{ v.tip }}}}" title="{{{{ v.tip }}}}" style="flex:1;height:26px;border-radius:4px;border:1.5px solid {{{{ v.col }}}};background:{{{{ v.bg }}}};color:{{{{ v.ink }}}};font-weight:700;font-size:12px">{{{{ v.n }}}}</button></sc-for></div>
{field("Octave", seg("p.octs"))}
{field("Double", seg("p.dbls"))}
{field("Range", '<span>{{ p.range }}</span>')}
<div style="font-size:11px;line-height:15px;color:{{{{ p.rangeInk }}}};min-height:30px">{{{{ p.rangeText }}}}</div>
{cap("ARTICULATION")}
{seg("p.arts", "flex:none;")}
<div style="font-size:11px;line-height:15px;color:#A4B5AE;min-height:30px">{{{{ p.artText }}}}</div>
{cap("RHYTHM")}
{seg("p.rhs", "flex:none;")}
<div style="height:64px;background:#111C1F;border-radius:4px;display:flex;align-items:flex-end;gap:3px;padding:6px;box-sizing:border-box"><sc-for list="{{{{ p.steps }}}}" as="s" hint-placeholder-count="16"><span style="flex:1;height:{{{{ s.h }}}}%;margin-bottom:{{{{ s.b }}}}px;border-radius:2px;background:{{{{ s.c }}}}"></span></sc-for></div>
<div style="font-size:11px;line-height:15px;color:#A4B5AE;min-height:30px">{{{{ p.rhText }}}}</div>
<span style="flex:1"></span>
{btn("Rest in this part", "p.clear", attr='')}</div>'''
body = head('A · Orchestra view', "A fourth view beside Sequencer, Editor and FX Racks. The rows are the tracks you already have, with the range each one can play. Try it: pick a voice and click a player's range to add it, click a bar to see its chord, click a note and then a voice to correct it.") + window(transport('ORCHESTRA'), f'''
<div style="flex:1;min-height:0;display:flex;gap:12px;padding:8px 12px 0">
<div style="flex:1;min-width:0;display:flex;flex-direction:column;gap:0">{toolrow}
<div style="display:flex;height:{RH}px;flex:none">{palette}{roll}</div>
<div style="display:flex;height:38px;flex:none;margin-top:10px"><div style="width:300px;flex:none;box-sizing:border-box;padding:4px 10px;display:flex;gap:8px;align-items:flex-start">{cap("PLAYERS")}<span style="font-size:11px;color:#A4B5AE">{{{{ chord }}}}</span></div><div style="position:relative;width:{PX}px;flex:none">{keys()}<sc-for list="{{{{ marks }}}}" as="m" hint-placeholder-count="5"><span style="position:absolute;left:{{{{ m.x }}}}px;top:0;width:8px;height:22px;border-radius:2px;background:{{{{ m.col }}}}"></span></sc-for></div><span style="width:62px;padding:4px 0 0 14px;box-sizing:border-box;font-size:11px;color:#A4B5AE">Rhythm</span><span style="font-size:11px;color:#A4B5AE;padding-top:4px">Articulation</span></div>
<div style="background:#172326;border-radius:6px;padding:2px 0 6px">{rows}
<div style="display:flex;gap:6px;padding:8px 10px 2px">{btn("+ Add Player ▾", "addPlayer", "transparent", "color:#E0913A;padding:0 4px")}<span style="font-size:11px;color:#A4B5AE;align-self:center">a track of the project, a new track, or an ensemble</span></div></div></div>{card}</div>''', '{{ status }}')
js = SHARED + r'''
class Component extends DCLogic {
  state={vo:NOTES.map(n=>n[3]),beat:0,hot:0,note:-1,sel:'fl',written:false,extra:0,pl:[
    P('fl','Flute','flute',[0],{oct:1,fam:'Woodwinds'}),P('ob','Oboe','oboe',[]),P('cl','Clarinet','clarinet',[2]),P('bn','Bassoon','bassoon',[]),
    P('hn','Horns','horn',[3],{fam:'Brass'}),
    P('sv','Solo Violin','violin',[],{fam:'Strings',isNew:true}),P('v1','Violins I','violin',[0]),P('v2','Violins II','violin',[1]),P('va','Violas','viola',[2],{rh:'Pattern',art:'Spiccato'}),P('vc','Cellos','cello',[3]),P('cb','Basses','doubleBass',[4],{oct:-1})]};
  up(id,f){this.setState({written:false,pl:this.state.pl.map(p=>p.id===id?{...p,...f(p)}:p)});}
  tog(id,v){this.up(id,p=>({v:p.v.includes(v)?p.v.filter(x=>x!==v):[...p.v,v].sort()}));}
  renderVals(){
    const s=this.state,k=560/74,at=(v)=>{const i=NOTES.findIndex((n,i)=>s.vo[i]===v&&n[0]<=s.beat&&n[0]+n[1]>s.beat);return i<0?null:NOTES[i][2];};
    const voices=VN.map((name,i)=>{const to=s.pl.filter(p=>p.v.includes(i)).map(p=>p.name+(p.oct?' '+octs(p.oct):''));return {n:i+1,name,col:COL[i],on:s.hot===i,bg:s.hot===i?'#2A4144':'transparent',to:to.length?to.join(', '):'no player yet',ink:to.length?'#A4B5AE':'#D48E86',
      pick:()=>s.note>=0?this.setState({vo:s.vo.map((x,j)=>j===s.note?i:x),note:-1,hot:i,written:false}):this.setState({hot:i})};});
    const notes=NOTES.map((n,i)=>({x:n[0]/32*100,w:n[1]/32*100-.25,y:176-(n[2]-36)*3.35,col:COL[s.vo[i]],op:s.hot===s.vo[i]||s.note===i?1:.55,ring:s.note===i?'0 0 0 1.5px #EDF1EF':'none',tip:nm(n[2])+', voice '+(s.vo[i]+1),pick:()=>this.setState({note:s.note===i?-1:i,beat:n[0]})}));
    const b0=Math.floor(s.beat/4),bars=Array.from({length:8},(_,i)=>({n:9+i,x:i*12.5,bg:i===b0?'rgba(120,181,170,.10)':'transparent',tip:'Show the chord of bar '+(9+i),go:()=>this.setState({beat:i*4,note:-1})}));
    const rows=[];
    for(const p of s.pl){const r=R[p.ic],act=p.v.length>0;if(p.fam)rows.push({folder:p.fam});
      const chips=[];p.v.forEach(v=>{const q=at(v);if(q===null)return;const w=q+12*p.oct,f=fold(w,r);const add=(x,small)=>chips.push({n:v+1,x:(x-26)*k-6,col:COL[v],edge:f!==w?'0 0 0 1.5px #101A1C,0 0 0 3px #D48E86':'none',tip:'Voice '+(v+1)+' sounds '+nm(x)});add(f);if(p.dbl){const d=f+12*p.dbl;if(d>=r[0]&&d<=r[1])add(d);}});
      rows.push({id:p.id,name:p.name,tag:p.isNew?'new track':'',f:IC[p.ic][0],s:IC[p.ic][1],sel:s.sel===p.id,ink:act?'#E3E8E5':'#8A9A93',stripe:p.isNew?'#E0913A':p.ic==='horn'?'#A8703A':['flute','oboe','clarinet','bassoon'].includes(p.ic)?'#5E8F62':'#4A6BA8',bg:s.sel===p.id?'#1F2F32':'transparent',ring:s.sel===p.id?'inset 0 0 0 1.5px #78B5AA':'none',
        rx:(r[0]-26)*k,rw:(Math.min(r[1],100)-r[0])*k,barBg:act?'#2C4246':'#1C2A2D',rest:act?'':'Rests',dropTip:(p.v.includes(s.hot)?'Take voice ':'Give voice ')+(s.hot+1)+(p.v.includes(s.hot)?' from ':' to ')+p.name,drop:()=>{this.setState({sel:p.id});this.tog(p.id,s.hot);},
        pick:()=>this.setState({sel:p.id}),chips,rhd:act?RH[p.rh]:'M1 7H12',rhCol:act?(p.rh==='Held'?'#A4B5AE':'#78B5AA'):'#3A4D50',art:act?p.art:''});}
    const q=s.pl.find(p=>p.id===s.sel),r=R[q.ic];let tot=0,out=0;NOTES.forEach((n,i)=>{if(q.v.includes(s.vo[i])){tot++;const w=n[2]+12*q.oct;if(w<r[0]||w>r[1])out++;}});
    const op=(t,on,pick)=>({t,on,bg:on?'#336A64':'#1F2F32',pick});
    const acc=[90,30,30,90,30,30,90,30,90,30,30,90,30,30,90,30];
    const steps=Array.from({length:16},(_,i)=>q.rh==='Held'?{h:12,b:20,c:'#78B5AA'}:q.rh==='Pattern'?{h:acc[i],b:0,c:'#78B5AA'}:{h:14,b:[0,12,24,36,24,12][i%6],c:'#78B5AA'});
    const p={name:q.name,sub:q.isNew?'New track, made when you write':'Track in the project',
      vs:VN.map((n,i)=>({n:i+1,on:q.v.includes(i),col:COL[i],bg:q.v.includes(i)?COL[i]:'transparent',ink:q.v.includes(i)?'#101A1C':COL[i],tip:'Voice '+(i+1)+', '+n,pick:()=>this.tog(q.id,i)})),
      octs:[-1,0,1,2].map(o=>op(octs(o),q.oct===o,()=>this.up(q.id,()=>({oct:o})))),
      dbls:[['Below',-1],['Off',0],['Above',1]].map(d=>op(d[0],(q.dbl||0)===d[1],()=>this.up(q.id,()=>({dbl:d[1]})))),
      range:nm(r[0])+' to '+nm(r[1]),rangeInk:out?'#D48E86':'#A4B5AE',rangeText:!tot?'No voice yet: this player rests.':out?out+' of '+tot+' notes are out of range. They move to the nearest octave.':'All '+tot+' notes are in range.',
      arts:['From the notes','Legato','Spiccato','Pizzicato'].map(a=>op(a,q.art===a,()=>this.up(q.id,()=>({art:a})))),
      artText:q.art==='From the notes'?'Clef reads overlaps and note lengths and picks legato, sustain, staccato or spiccato.':'The whole line is '+q.art.toLowerCase()+', if the library of the track has it.',
      rhs:['Held','Pattern','Arpeggio'].map(a=>op(a,q.rh===a,()=>this.up(q.id,()=>({rh:a})))),steps,
      rhText:q.rh==='Held'?'Notes last as long as in the source.':q.rh==='Pattern'?'Each held note repeats in sixteenths. Drag the bars to change the accents.':q.v.length<2?'Give this player two voices or more to hear an arpeggio.':'The voices of this player are played one after the other.',
      clear:()=>this.up(q.id,()=>({v:[]}))};
    const names=[0,1,2,3,4].map(at).filter(x=>x!==null).map(nm);const act=s.pl.filter(p=>p.v.length).length;
    const marks=[0,1,2,3,4].map(v=>[at(v),v]).filter(m=>m[0]!==null).map(m=>({x:(m[0]-26)*k,col:COL[m[1]]}));
    return {voices,notes,bars,rows,p,marks,nop:()=>{},hint:s.note>=0?'Choose its voice':'Voice '+(s.hot+1)+' in hand',chord:'at bar '+(b0+9)+': '+names.join(' '),
      write:()=>this.setState({written:!s.written}),stText:s.written?'Written as MIDI':'Linked to the source',stCol:s.written?'#A4B5AE':'#78B5AA',stBtn:s.written?'Link Again':'Write to Tracks',
      addPlayer:()=>{const n=s.extra+1;if(n<2)this.setState({extra:n,sel:'x1',pl:[...s.pl,P('x1','Solo Cello','cello',[],{isNew:true})]});},
      status:s.written?act+' parts written. They are ordinary MIDI parts now.':act+' players follow Suno Strings. The source part is muted while they do.'};
  }
}'''
page('Main.dc.html', 'Orchestra view', W, H, body, js)

# ================================================================ B  Voices in the piano roll
W2, H2 = 1440, 900
KH = 13; TOP = 86
def bed():
    out = ''
    for p in range(38, TOP + 1):
        y = (TOP - p) * KH; b = p % 12 in (1, 3, 6, 8, 10)
        out += f'<span style="position:absolute;left:0;top:{y}px;width:{34 if b else 52}px;height:{KH-1}px;background:{"#1A2426" if b else "#D5DBD8"};color:#26373A;font-size:11px;line-height:12px;text-align:right">{f"C{p//12-2}&nbsp;" if p%12==0 else ""}</span>'
    return out
def lanes(): return ''.join(f'<span style="position:absolute;left:0;right:0;top:{(TOP-p)*KH}px;height:{KH}px;background:#0D1618"></span>' for p in range(38, TOP + 1) if p % 12 in (1, 3, 6, 8, 10))
drawer = f'''<div style="width:356px;flex:none;background:#172326;border-radius:6px;box-sizing:border-box;padding:12px;display:flex;flex-direction:column;gap:8px;position:relative">
<div style="display:flex;align-items:baseline;gap:8px"><b style="font-size:13px">Voices</b><span style="font-size:11px;color:#78B5AA">{{{{ target }}}}</span></div>
<div style="display:flex;align-items:center;gap:6px"><span style="color:#A4B5AE">Split into</span>{btn("Auto · 5", "nop", "#336A64")}{btn("Follow lines ▾", "nop")}{btn("Split Again", "again")}</div>
<sc-for list="{{{{ voices }}}}" as="v" hint-placeholder-count="5"><div style="background:{{{{ v.bg }}}};border-radius:6px;padding:7px 8px;display:flex;flex-direction:column;gap:5px"><button onClick="{{{{ v.pick }}}}" aria-pressed="{{{{ v.on }}}}" style="border:0;background:transparent;color:#E3E8E5;padding:0;display:flex;align-items:center;gap:8px;font-size:12px;height:20px;text-align:left"><span style="width:20px;height:18px;line-height:18px;border-radius:4px;background:{{{{ v.col }}}};color:#101A1C;font-weight:700;font-size:11px;text-align:center">{{{{ v.n }}}}</span><b>{{{{ v.name }}}}</b><span style="flex:1;font-size:11px;color:#A4B5AE">{{{{ v.info }}}}</span></button>
<div style="display:flex;flex-wrap:wrap;gap:4px"><sc-for list="{{{{ v.to }}}}" as="t" hint-placeholder-count="2"><button onClick="{{{{ t.cut }}}}" title="{{{{ t.tip }}}}" style="height:22px;border:0;border-radius:4px;background:#2A4144;color:#E3E8E5;font-size:11px;padding:0 7px">{{{{ t.t }}}}</button></sc-for><button onClick="{{{{ v.add }}}}" aria-label="{{{{ v.addTip }}}}" title="{{{{ v.addTip }}}}" style="height:22px;width:26px;border:0;border-radius:4px;background:#1F2F32;color:#E0913A;font-size:14px;line-height:20px;padding:0">+</button></div></div></sc-for>
<span style="flex:1"></span>
<div style="font-size:11px;line-height:15px;color:#A4B5AE">Select notes, then press 1 to 5 to move them to another voice.</div>
<div style="display:flex;align-items:center;gap:8px"><span style="display:flex;align-items:center;gap:6px;color:#78B5AA;flex:1">{svg(LINK, 14)}{{{{ st }}}}</span><button onClick="{{{{ write }}}}" style="height:24px;border:0;border-radius:4px;background:#336A64;color:#E3E8E5;font-size:12px;padding:0 12px">{{{{ stBtn }}}}</button></div>
<sc-if value="{{{{ open }}}}" hint-placeholder-val="{{{{ true }}}}"><div style="position:absolute;right:366px;top:{{{{ co.y }}}}px;width:330px;background:#172326;border:1.25px solid #48565A;border-radius:8px;box-shadow:0 10px 30px #000A;padding:12px;display:flex;flex-direction:column;gap:7px;z-index:5"><div style="display:flex;align-items:center;gap:8px"><span style="width:20px;height:18px;line-height:18px;border-radius:4px;background:{{{{ co.col }}}};color:#101A1C;font-weight:700;font-size:11px;text-align:center">{{{{ co.n }}}}</span><b style="flex:1">Send {{{{ co.name }}}} to</b>{btn("Done", "close")}</div>
<div style="height:26px;border-radius:4px;background:#1F2F32;display:flex;align-items:center;gap:6px;padding:0 8px;color:#A4B5AE">{svg(SEARCH, 13)}Find track or instrument</div>
<sc-for list="{{{{ co.rows }}}}" as="r" hint-placeholder-count="6"><div style="display:flex;align-items:center;gap:6px;height:26px"><button onClick="{{{{ r.pick }}}}" aria-pressed="{{{{ r.on }}}}" style="flex:1;height:26px;border:0;border-radius:4px;background:{{{{ r.bg }}}};color:#E3E8E5;font-size:12px;display:flex;align-items:center;gap:8px;padding:0 8px;text-align:left"><svg aria-hidden="true" width="13" height="13" viewBox="0 0 20 20" fill="none" stroke="{{{{ r.tick }}}}" stroke-width="2.6"><path d="M3 10L8 15L17 5"></path></svg><span style="flex:1;white-space:nowrap">{{{{ r.name }}}}</span><span style="font-size:11px;color:{{{{ r.ink }}}};white-space:nowrap">{{{{ r.fit }}}}</span></button><button onClick="{{{{ r.oct }}}}" title="Octave: click to change" aria-label="Octave" style="width:34px;height:24px;border:0;border-radius:4px;background:#1F2F32;color:#E3E8E5;font-size:11px;padding:0">{{{{ r.o }}}}</button></div></sc-for>
<div style="display:flex;gap:6px;padding-top:2px">{btn("New Track…", "nop", "transparent", "color:#E0913A;padding:0 4px")}{btn("Rhythm: Held ▾", "nop", extra="margin-left:auto")}{btn("Articulation: Auto ▾", "nop")}</div></div></sc-if></div>'''
rollB = f'''<div style="flex:1;min-width:0;position:relative;display:flex;border-radius:6px;overflow:hidden;background:#111C1F"><div style="position:relative;width:52px;flex:none">{bed()}</div><div style="position:relative;flex:1;overflow:hidden">{lanes()}<div style="position:absolute;inset:0;background-image:repeating-linear-gradient(90deg,#33464999 0 1px,transparent 1px 12.5%)"></div>
<sc-for list="{{{{ notes }}}}" as="n" hint-placeholder-count="40"><button onClick="{{{{ n.pick }}}}" title="{{{{ n.tip }}}}" aria-label="{{{{ n.tip }}}}" style="position:absolute;left:{{{{ n.x }}}}%;width:{{{{ n.w }}}}%;top:{{{{ n.y }}}}px;height:{KH-1}px;border:0;border-radius:3px;background:{{{{ n.col }}}};opacity:{{{{ n.op }}}};box-shadow:{{{{ n.ring }}}};color:#101A1C;font-size:11px;line-height:12px;font-weight:600;text-align:left;padding:0 4px">{{{{ n.t }}}}</button></sc-for></div></div>'''
ruler = '<div style="display:flex;height:24px;flex:none;margin-left:52px;margin-right:368px;color:#A4B5AE;font-size:11px">' + ''.join(f'<span style="flex:1;padding-left:4px">{b}</span>' for b in range(9, 17)) + '</div>'
toolB = f'''<div style="height:36px;flex:none;display:flex;align-items:center;gap:8px;padding:0 2px"><b style="font-size:13px">Suno Strings</b><span style="color:#A4B5AE;margin-right:10px">bars 9–16</span>{btn("SCALE", "nop", "#336A64")}{btn("Fold: Off ▾", "nop")}{btn("Snap 1/16 ▾", "nop")}<button onClick="{{{{ tint }}}}" aria-pressed="{{{{ tinted }}}}" style="height:24px;border:0;border-radius:4px;background:{{{{ tintBg }}}};color:#E3E8E5;font-size:12px;padding:0 10px">VOICES</button></div>'''
body = head('B · Voices in the piano roll', 'The Editor stays as it is and gains a VOICES button. Notes take the colour of their voice and a drawer lists where each voice goes. Try it: use + to choose tracks, click a destination to remove it, click a note and then a voice to move it.') + window(transport('EDITOR'), f'<div style="flex:1;min-height:0;display:flex;flex-direction:column;padding:6px 12px 0">{toolB}{ruler}<div style="flex:1;min-height:0;display:flex;gap:12px">{rollB}{drawer}</div></div>', '{{ status }}')
js = SHARED + r'''
const TR=[['Violins I','violin'],['Violins II','violin'],['Violas','viola'],['Cellos','cello'],['Basses','doubleBass'],['Flute','flute'],['Clarinet','clarinet'],['Horns','horn']];
class Component extends DCLogic {
  state={vo:NOTES.map(n=>n[3]),hot:0,note:-1,open:true,color:true,written:false,to:[{0:0,5:1},{1:0},{2:0,6:0},{3:0,7:0},{4:-1}]};
  set(v,f){this.setState({written:false,to:this.state.to.map((x,i)=>{if(i!==v)return x;const c={...x};f(c);return c;})});}
  renderVals(){
    const s=this.state,cnt=(v)=>s.vo.filter(x=>x===v).length;
    const voices=VN.map((name,i)=>({n:i+1,name,col:COL[i],on:s.hot===i,bg:s.hot===i?'#1F2F32':'transparent',info:cnt(i)+' notes',addTip:'Choose where '+name+' goes',
      to:Object.keys(s.to[i]).map(k=>({t:TR[k][0]+(s.to[i][k]?' '+octs(s.to[i][k]):''),tip:'Remove '+TR[k][0]+' from '+name,cut:()=>this.set(i,c=>{delete c[k];})})),
      pick:()=>s.note>=0?this.setState({vo:s.vo.map((x,j)=>j===s.note?i:x),note:-1,hot:i,written:false}):this.setState({hot:i}),add:()=>this.setState({hot:i,open:true,note:-1})}));
    const notes=NOTES.map((n,i)=>({x:n[0]/32*100,w:n[1]/32*100-.2,y:(86-n[2])*13,t:nm(n[2]),tip:nm(n[2])+', voice '+(s.vo[i]+1),col:s.color?COL[s.vo[i]]:'#6E9AB8',op:!s.color||s.hot===s.vo[i]||s.note===i?1:.72,ring:s.note===i?'0 0 0 1.5px #EDF1EF':'none',pick:()=>this.setState({note:s.note===i?-1:i,open:false})}));
    const h=s.hot,line=NOTES.filter((n,i)=>s.vo[i]===h).map(n=>n[2]);
    const rows=TR.map((t,k)=>{const on=k in s.to[h],o=on?s.to[h][k]:0,r=R[t[1]],out=line.filter(p=>p+12*o<r[0]||p+12*o>r[1]).length;return {name:t[0],on,bg:on?'#1F2F32':'transparent',tick:on?'#78B5AA':'none',o:octs(o),ink:out?'#D48E86':'#A4B5AE',fit:out?out+' out of range':'in range',
      pick:()=>this.set(h,c=>{if(k in c)delete c[k];else c[k]=0;}),oct:()=>this.set(h,c=>{c[k]=o>=1?-1:o+1;})};});
    const used=new Set(s.to.flatMap(x=>Object.keys(x)));
    return {voices,notes,nop:()=>{},open:s.open,close:()=>this.setState({open:false}),co:{y:[72,84,96,108,120][h]+h*50,n:h+1,name:VN[h],col:COL[h],rows},target:s.note>=0?'1 note: choose its voice':'All '+NOTES.length+' notes',again:()=>this.setState({vo:NOTES.map(n=>n[3]),note:-1,written:false}),
      tint:()=>this.setState({color:!s.color}),tinted:s.color,tintBg:s.color?'#336A64':'#1F2F32',st:s.written?'Written as MIDI':'Linked to the source',stBtn:s.written?'Link Again':'Write to Tracks',write:()=>this.setState({written:!s.written}),
      status:used.size+(s.written?' parts written as ordinary MIDI.':' tracks follow this part. Its own sound is muted while they do.')};
  }
}'''
page('Roll.dc.html', 'Voices in the piano roll', W2, H2, body, js)

# ================================================================ C  Voice lanes in the arrangement
W3, H3 = 1440, 930
LANE = 'background-color:#111C1F;background-image:repeating-linear-gradient(90deg,#33464999 0 1px,transparent 1px 12.5%)'
wave = ''.join(f'<span style="position:absolute;left:{i*0.5:.1f}%;top:{50-h/2:.0f}%;width:0.3%;height:{h}%;background:#DCE4F2;opacity:.75"></span>' for i, h in enumerate((14 + (i * 37 % 23) + (18 if i % 50 < 30 else 4)) for i in range(200)))
def trow(name, ic, right, col, h=40, sub=''): return f'<div style="display:flex;height:{h}px"><div style="width:330px;flex:none;box-sizing:border-box;background:#172326;border-bottom:1px solid #101A1C;display:flex;align-items:center;gap:8px;padding-right:8px"><span style="width:4px;height:100%;background:{col}"></span>{ic}<b>{name}</b><span style="flex:1;font-size:11px;color:#A4B5AE">{sub}</span>{MS}</div><div style="position:relative;flex:1;{LANE};border-bottom:1px solid #1B282B">{right}</div></div>'
src = trow('Suno Strings', svg(WAVE, 16, '#A4B5AE'), f'<div style="position:absolute;inset:2px 1px;border-radius:4px;background:#4A5F92;overflow:hidden"><span style="position:absolute;left:0;right:0;top:16px;bottom:2px">{wave}</span><span style="position:absolute;left:6px;top:3px;font-size:11px;font-weight:600">Suno Strings.wav · muted while linked</span></div>', '#4A6BA8', 52, '5 voices')
bar = f'''<div style="display:flex;height:34px;background:#070D0F;align-items:center;gap:8px;padding:0 10px 0 26px"><b style="font-size:11px;color:#A4B5AE">VOICES</b>{btn("Auto · 5", "nop", "#336A64")}{btn("Follow lines ▾", "nop")}{btn("Adjust Transcription…", "nop")}<span style="flex:1;font-size:11px;color:#A4B5AE">{{{{ hint }}}}</span><span style="display:flex;align-items:center;gap:6px;color:#78B5AA">{svg(LINK, 14)}{{{{ st }}}}</span><button onClick="{{{{ write }}}}" style="height:24px;border:0;border-radius:4px;background:#336A64;color:#E3E8E5;font-size:12px;padding:0 14px">{{{{ stBtn }}}}</button></div>'''
vl = f'''<sc-for list="{{{{ voices }}}}" as="v" hint-placeholder-count="5"><div style="display:flex;height:38px"><button onClick="{{{{ v.pick }}}}" aria-pressed="{{{{ v.on }}}}" style="width:330px;flex:none;box-sizing:border-box;border:0;background:{{{{ v.bg }}}};box-shadow:{{{{ v.ring }}}};color:#E3E8E5;display:flex;align-items:center;gap:8px;padding:0 8px 0 26px;font-size:12px;text-align:left"><span style="width:20px;height:18px;line-height:18px;border-radius:4px;background:{{{{ v.col }}}};color:#101A1C;font-weight:700;font-size:11px;text-align:center;flex:none">{{{{ v.n }}}}</span><span style="width:52px;flex:none">{{{{ v.name }}}}</span><span style="flex:1;min-width:0;font-size:11px;color:{{{{ v.ink }}}};white-space:nowrap;overflow:hidden;text-overflow:ellipsis">{{{{ v.to }}}}</span></button><div style="position:relative;flex:1;background-color:#0C1416;background-image:repeating-linear-gradient(90deg,#24323599 0 1px,transparent 1px 12.5%);border-bottom:1px solid #070D0F"><sc-for list="{{{{ v.notes }}}}" as="n" hint-placeholder-count="8"><span style="position:absolute;left:{{{{ n.x }}}}%;width:{{{{ n.w }}}}%;top:{{{{ n.y }}}}px;height:5px;border-radius:2px;background:{{{{ v.col }}}}"></span></sc-for></div></div></sc-for>'''
tr = f'''<sc-for list="{{{{ tracks }}}}" as="t" hint-placeholder-count="8"><div style="display:flex;height:42px"><button onClick="{{{{ t.pick }}}}" title="{{{{ t.tip }}}}" aria-label="{{{{ t.tip }}}}" style="width:330px;flex:none;box-sizing:border-box;border:0;border-bottom:1px solid #101A1C;background:#172326;color:#E3E8E5;display:flex;align-items:center;gap:8px;padding:0 8px 0 0;font-size:12px;text-align:left;box-shadow:{{{{ t.ring }}}}"><span style="width:4px;height:100%;background:{{{{ t.stripe }}}}"></span><svg aria-hidden="true" width="17" height="17" viewBox="0 0 20 20" style="flex:none;margin-left:4px"><path d="{{{{ t.f }}}}" fill="#A4B5AE" fill-rule="evenodd"></path><path d="{{{{ t.s }}}}" fill="none" stroke="#A4B5AE" stroke-width="1.4"></path></svg><b>{{{{ t.name }}}}</b><span style="flex:1;font-size:11px;color:#E0A05A">{{{{ t.tag }}}}</span>{MS}</button>
<div style="position:relative;flex:1;{LANE};border-bottom:1px solid #1B282B"><sc-for list="{{{{ t.parts }}}}" as="p" hint-placeholder-count="1"><button onClick="{{{{ p.open }}}}" aria-label="{{{{ p.label }}}}" style="position:absolute;inset:2px 1px;border-radius:4px;border:{{{{ p.edge }}}};background:{{{{ p.bg }}}};padding:0;color:#E3E8E5"><span style="position:absolute;left:6px;top:1px;display:flex;align-items:center;gap:5px;font-size:11px;font-weight:600">{{{{ p.label }}}}</span><sc-for list="{{{{ p.notes }}}}" as="n" hint-placeholder-count="8"><span style="position:absolute;left:{{{{ n.x }}}}%;width:{{{{ n.w }}}}%;top:{{{{ n.y }}}}px;height:3px;border-radius:1px;background:{{{{ n.c }}}}"></span></sc-for></button></sc-for></div></div></sc-for>'''
co = f'''<sc-if value="{{{{ open }}}}" hint-placeholder-val="{{{{ true }}}}"><div style="position:absolute;left:760px;top:{{{{ co.y }}}}px;width:400px;box-sizing:border-box;background:#172326;border:1.25px solid #48565A;border-radius:8px;box-shadow:0 10px 30px #000A;padding:12px;display:flex;flex-direction:column;gap:8px"><div style="display:flex;align-items:center;gap:8px"><b style="flex:1">{{{{ co.name }}}}</b>{btn("Done", "close")}</div>{field("Octave", seg("co.octs"))}{field("Rhythm", seg("co.rhs"))}{field("Articulation", seg("co.arts"))}<div style="font-size:11px;line-height:15px;color:{{{{ co.ink }}}}">{{{{ co.text }}}}</div></div></sc-if>'''
rul = '<div style="display:flex;height:24px;flex:none;margin-left:330px;color:#A4B5AE;font-size:11px;align-items:center">' + ''.join(f'<span style="flex:1;padding-left:4px">{b}</span>' for b in range(9, 17)) + '</div>'
body = head('C · Voice lanes in the arrangement', 'The source unfolds into one lane per voice, as takes do. You send a lane to the tracks below and the linked parts appear there at once, in place. Try it: pick a voice, then click track names to link or unlink them; click a linked part for its octave, rhythm and articulation.') + window(transport('SEQUENCER'), f'<div style="flex:1;min-height:0;position:relative;padding:4px 12px 0">{rul}<div style="border-radius:6px;overflow:hidden">{src}{bar}{vl}<div style="height:8px;background:#101A1C"></div>{tr}</div><div style="padding:8px 4px;display:flex;gap:8px;align-items:center">{btn("+ New Track for This Voice", "nop", "transparent", "color:#E0913A;padding:0 4px")}</div>{co}</div>', '{{ status }}')
js = SHARED + r'''
const S='#4A6BA8',G='#5E8F62';
class Component extends DCLogic {
  state={hot:0,sel:'fl',open:true,written:false,pl:[P('v1','Violins I','violin',[0],{c:S}),P('v2','Violins II','violin',[1],{c:S}),P('va','Violas','viola',[2],{c:S}),P('vc','Cellos','cello',[3],{c:S}),P('cb','Basses','doubleBass',[4],{c:S,oct:-1}),P('fl','Flute','flute',[0],{c:G,oct:1}),P('cl','Clarinet','clarinet',[],{c:G}),P('sc','Solo Cello','cello',[],{c:'#E0913A',isNew:true})]};
  up(id,f){this.setState({written:false,pl:this.state.pl.map(p=>p.id===id?{...p,...f(p)}:p)});}
  renderVals(){
    const s=this.state,h=s.hot;
    const voices=VN.map((name,i)=>{const L=NOTES.filter(n=>n[3]===i),lo=Math.min(...L.map(n=>n[2])),hi=Math.max(...L.map(n=>n[2])),to=s.pl.filter(p=>p.v.includes(i)).map(p=>p.name+(p.oct?' '+octs(p.oct):''));
      return {n:i+1,name,col:COL[i],on:h===i,bg:h===i?'#1F2F32':'#070D0F',ring:h===i?'inset 0 0 0 1.5px #78B5AA':'none',to:to.length?'\u2192 '+to.join(', '):'\u2192 no track yet',ink:to.length?'#A4B5AE':'#D48E86',notes:L.map(n=>({x:n[0]/32*100,w:n[1]/32*100-.25,y:28-(n[2]-lo)/(hi-lo)*22})),pick:()=>this.setState({hot:i})};});
    const tracks=s.pl.map(p=>{const has=p.v.includes(h),parts=[];
      if(p.v.length){const r=R[p.ic],L=NOTES.filter(n=>p.v.includes(n[3])).map(n=>[n[0],n[1],fold(n[2]+12*p.oct,r),n[3]]),lo=Math.min(...L.map(n=>n[2])),hi=Math.max(...L.map(n=>n[2]))+1;const N=[];
        L.forEach(n=>{const c=s.written?'#EDF1EF':COL[n[3]],y=33-(n[2]-lo)/(hi-lo)*14;if(p.rh==='Pattern'){for(let b=0;b<n[1]*2;b++)N.push({x:(n[0]+b/2)/32*100+.1,w:.9,y,c});}else N.push({x:n[0]/32*100+.1,w:n[1]/32*100-.3,y,c});});
        parts.push({label:(s.written?'':'Linked · ')+p.v.map(v=>(v+1)+' '+VN[v]).join(' + ')+(p.rh==='Held'?'':' · '+p.rh.toLowerCase()),notes:N,bg:s.written?p.c:'#16262A',edge:s.written?'0':'1.5px dashed '+COL[p.v[0]],open:()=>this.setState({sel:p.id,open:true})});}
      return {name:p.name,tag:p.isNew?'new track':'',f:IC[p.ic][0],s:IC[p.ic][1],stripe:p.c,ring:has?'inset 0 0 0 1.5px '+COL[h]:'none',tip:(has?'Unlink ':'Link ')+p.name+(has?' from ':' to ')+VN[h],parts,pick:()=>{this.setState({sel:p.id,open:false});this.up(p.id,q=>({v:has?q.v.filter(x=>x!==h):[...q.v,h].sort()}));}};});
    const i=s.pl.findIndex(p=>p.id===s.sel),q=s.pl[i],r=R[q.ic],line=NOTES.filter(n=>q.v.includes(n[3])),out=line.filter(n=>n[2]+12*q.oct<r[0]||n[2]+12*q.oct>r[1]).length,op=(t,on,pick)=>({t,on,bg:on?'#336A64':'#1F2F32',pick});
    return {voices,tracks,nop:()=>{},open:s.open&&q.v.length>0,close:()=>this.setState({open:false}),hint:'Click a track to link '+VN[h],
      co:{y:i<4?365+42*(i+1):365+42*i-172,name:q.name+' · '+q.v.map(v=>VN[v]).join(' + '),octs:[-1,0,1,2].map(o=>op(octs(o),q.oct===o,()=>this.up(q.id,()=>({oct:o})))),rhs:['Held','Pattern','Arpeggio'].map(a=>op(a,q.rh===a,()=>this.up(q.id,()=>({rh:a})))),arts:['From the notes','Legato','Spiccato'].map(a=>op(a,q.art===a,()=>this.up(q.id,()=>({art:a})))),ink:out?'#D48E86':'#A4B5AE',text:out?out+' of '+line.length+' notes are out of range. They move to the nearest octave.':'All '+line.length+' notes are in range.'},
      st:s.written?'Written as MIDI':'Linked to the source',stBtn:s.written?'Link Again':'Write to Tracks',write:()=>this.setState({written:!s.written,open:false}),status:s.written?'The linked parts are ordinary MIDI parts now.':'Linked parts follow every change of the voices. Write to Tracks makes them editable.'};
  }
}'''
page('Lanes.dc.html', 'Voice lanes in the arrangement', W3, H3, body, js)

# ================================================================ D  How the voices are found (both results are computed here)
from itertools import permutations
# A held chord under a legato melody that overlaps by a hair and rests for a bar, as a transcription writes it.
FRAG = [(0,1.55,79),(1.5,1.55,77),(3,1.05,76),(4,2.05,77),(6,2.05,74),(12,2.05,79),(14,2,81)]
FRAG += [(0,4,70),(4,4,70),(8,4,69),(12,4,70)] + [(0,4,65),(4,4,67),(8,4,67),(12,4,65)] + [(0,8,46),(8,4,48),(12,4,46)]
EPS = 1e-6
def today(ns):  # port of composer::chord::splitVoices (Source/ChordNotes.h, D68)
    order = sorted(range(len(ns)), key=lambda i: (ns[i][0], -ns[i][2])); pos = {i: k for k, i in enumerate(order)}
    at = lambda j, b: ns[j][0] <= b + EPS and ns[j][0] + ns[j][1] > b + EPS
    count = max(1 + sum(at(j, ns[i][0]) for j in range(len(ns)) if j != i) for i in range(len(ns)))
    busy = [-1e9] * count; out = [0] * len(ns)
    for i in order:
        s, l, p = ns[i]
        rank = sum(1 for j in range(len(ns)) if j != i and at(j, s) and (ns[j][2] > p or (ns[j][2] == p and pos[j] < pos[i])))
        v = next(v for v in [rank, *range(rank + 1, count), *range(rank - 1, -1, -1)] if busy[v] <= s + EPS)
        out[i] = v; busy[v] = max(busy[v], s + l)
    return out, count
def follow(ns, overlap=0.125):  # proposal: ignore short legato overlaps, then the smallest total step from each line's last note
    cut = [(s, min([l] + [t - s for t, _, _ in ns if s < t < s + l and s + l - t <= overlap]), p) for s, l, p in ns]
    count = max(sum(1 for s, l, _ in cut if s <= b + EPS < s + l - EPS) for b, _, _ in cut)
    last = [None] * count; busy = [-1e9] * count; out = [0] * len(ns)
    for b in sorted({n[0] for n in cut}):
        new = sorted((i for i, n in enumerate(cut) if n[0] == b), key=lambda i: -cut[i][2])
        free = [v for v in range(count) if busy[v] <= b + EPS]
        best = min(permutations(free, len(new)), key=lambda c: (sum(abs(cut[i][2] - last[v]) if last[v] is not None else 0 for i, v in zip(new, c)), c))
        for i, v in zip(new, best): out[i] = v; last[v] = cut[i][2]; busy[v] = b + cut[i][1]
    return out, count
def fragment(voice):
    lab = ''.join(f'<span style="position:absolute;left:{s/16*100:.3f}%;width:calc({l/16*100:.3f}% - 2px);top:{(82-p)*6.4:.1f}px;height:15px;border-radius:3px;background:{COL[v]};color:#101A1C;font-size:11px;font-weight:700;line-height:15px;text-indent:5px;{"box-shadow:0 0 0 1px #111C1F" }">{v+1}</span>' for (s, l, p), v in zip(FRAG, voice))
    return f'<div style="position:relative;height:262px;border-radius:6px;overflow:hidden;background-color:#111C1F;background-image:repeating-linear-gradient(90deg,#3A4D50 0 1px,transparent 1px 25%)">{lab}</div>'
a, na = today(FRAG); b, nb = follow(FRAG)
mel = lambda v: len({v[i] + 1 for i in range(7)})
print('today', na, a, '| follow', nb, b)
def side(t, c, v): return f'<div style="flex:1;min-width:0;display:flex;flex-direction:column;gap:10px"><b style="font-size:15px">{t}</b>{fragment(v)}<div style="font-size:13px;line-height:19px;color:#A4B5AE">{c}</div></div>'
def few(n): return {1: 'one voice', 2: 'two voices', 3: 'three voices', 4: 'four voices', 5: 'five voices'}[n]
body = head('In all three · Finding the voices', "The same four bars, written as a transcription writes them: a legato melody whose notes overlap slightly and which rests in bar 3, over a held chord. Colour and number are the voice each note gets.") + f'<div style="display:flex;gap:24px">{side("Split chord into tracks, today", f"{few(na).capitalize()} from a four-part texture. Each note takes its rank in the chord at that moment, so the melody is spread over {few(mel(a))} and changes track when it overlaps or rests.", a)}{side("Follow lines, proposed", f"{few(nb).capitalize()}. Short legato overlaps are ignored and each voice continues from its own last note, so the melody stays in {few(mel(b))} and leaves a rest in bar 3.", b)}</div>'
page('Lines.dc.html', 'Finding the voices', 1180, 460, body, 'class Component extends DCLogic { renderVals() { return {}; } }')

json.dump({"v": 3, "createdOnFiles": {"v": 1, "at": "2026-12-29T18:00:00Z"}, "title": "Orchestrate from MIDI: three proposals (D154)", "launch": {"view": "canvas"}, "pages": [],
  "boards": {"Main.dc.html": {"x": 0, "y": 0, "w": W, "h": H, "title": "A · Orchestra view", "is_interactive": True},
             "Roll.dc.html": {"x": W + 80, "y": 0, "w": W2, "h": H2, "title": "B · Voices in the piano roll", "is_interactive": True},
             "Lanes.dc.html": {"x": 0, "y": H + 120, "w": W3, "h": H3, "title": "C · Voice lanes in the arrangement", "is_interactive": True},
             "Lines.dc.html": {"x": W + 80, "y": H + 120, "w": 1180, "h": 460, "title": "In all three · Finding the voices"}},
  "order": ["Main.dc.html", "Roll.dc.html", "Lanes.dc.html", "Lines.dc.html"], "notes": {}, "designSystems": []}, open(f'{here}/canvas.json', 'w'), ensure_ascii=False)
