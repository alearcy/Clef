#!/usr/bin/env python3
"""Builds the D154 mockup boards (*.dc.html, canvas.json): the Orchestra view, opened on an audio part and on a MIDI part, and how voices are found.
The three first proposals (A chosen 2026-12-29) are in first-round/."""
import json, os
here = os.path.dirname(os.path.abspath(__file__))
icons = {i['id']: i for i in json.load(open(f'{here}/../D149/icons.json'))}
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

# ---------------------------------------------------------------- the view
ICON = {k: [icons[k]['f'], icons[k]['s']] for k in ('flute', 'oboe', 'clarinet', 'bassoon', 'horn', 'violin', 'viola', 'cello', 'doubleBass')}
COL = ['#DB8A72', '#D9AE52', '#86B878', '#5FB4BC', '#8FA5DE', '#C48BC4']
W, H = 1440, 990
PX, LO, HI = 346, 26, 100
def keys():
    black = {1, 3, 6, 8, 10}; k = PX / (HI - LO); out = ''
    for p in range(LO, HI):
        out += f'<span style="position:absolute;left:{(p-LO)*k:.1f}px;top:0;width:{k-0.6:.1f}px;height:{11 if p%12 in black else 18}px;background:{"#26373A" if p%12 in black else "#B9C3BF"}"></span>'
        if p % 12 == 0: out += f'<span style="position:absolute;left:{(p-LO)*k:.1f}px;top:19px;font-size:11px;line-height:12px;color:#A4B5AE">C{p//12-2}</span>'
    return out
def section(n, t, right=''): return f'<div style="display:flex;align-items:center;height:24px;flex:none;gap:8px"><b style="flex:1;font-size:11px;letter-spacing:.6px;color:#78B5AA;white-space:nowrap">{n} · {t}</b>{right}</div>'
def tick(o): return f'<button onClick="{{{{ {o}.pick }}}}" role="checkbox" aria-checked="{{{{ {o}.on }}}}" style="width:100%;min-height:28px;border:0;border-radius:4px;background:#1F2F32;color:{{{{ {o}.ink }}}};font-size:12px;display:flex;align-items:center;gap:8px;padding:0 8px;text-align:left"><span style="flex:1">{{{{ {o}.t }}}}</span><span style="color:#A4B5AE;font-size:11px">{{{{ {o}.v }}}}</span><span style="width:14px;height:14px;box-sizing:border-box;border:1px solid #48565A;border-radius:3px;background:#101A1C;flex:none;display:flex"><svg aria-hidden="true" width="12" height="12" viewBox="0 0 20 20" fill="none" stroke="{{{{ {o}.tick }}}}" stroke-width="3"><path d="M4 10L8 15L16 5"></path></svg></span></button>'
def seg(lst): return f'<div style="display:flex;gap:2px"><sc-for list="{{{{ {lst} }}}}" as="o" hint-placeholder-count="4"><button onClick="{{{{ o.pick }}}}" aria-pressed="{{{{ o.on }}}}" style="height:24px;flex:1 1 auto;border:0;border-radius:4px;background:{{{{ o.bg }}}};color:#E3E8E5;font-size:12px;padding:0 7px;white-space:nowrap">{{{{ o.t }}}}</button></sc-for></div>'
def small(t, col='#A4B5AE'): return f'<div style="font-size:11px;line-height:15px;color:{col}">{t}</div>'
PANEL = 'flex:none;background:#172326;border-radius:6px;box-sizing:border-box;padding:8px 12px 12px;display:flex;flex-direction:column;gap:7px'

source = f"""<div style="width:264px;{PANEL}">
{section(1, 'SOURCE &amp; CLEAN-UP', '<span style="background:#1F2F32;border-radius:4px;padding:3px 7px;font-size:11px;color:#A4B5AE;white-space:nowrap">{{ src.state }}</span>')}
<div style="background:#1F2F32;border-radius:6px;padding:9px;display:flex;flex-direction:column;gap:5px"><b style="white-space:nowrap">{{{{ src.name }}}}</b>{small('{{ src.info }}')}{small('{{ src.from }}')}</div>
<sc-if value="{{{{ src.audio }}}}" hint-placeholder-val="{{{{ true }}}}"><div style="display:flex;flex-direction:column;gap:6px">{cap('DETTATO, LIVE')}
<sc-for list="{{{{ sliders }}}}" as="s" hint-placeholder-count="3"><div style="position:relative;height:26px;border-radius:4px;background:#1F2F32;overflow:hidden"><span style="position:absolute;left:0;top:0;bottom:0;width:{{{{ s.w }}}}%;background:#336A64"></span><span style="position:absolute;left:8px;top:5px">{{{{ s.t }}}}</span><span style="position:absolute;right:8px;top:5px;font-variant-numeric:tabular-nums">{{{{ s.v }}}}</span><sc-for list="{{{{ s.steps }}}}" as="p" hint-placeholder-count="20"><button onClick="{{{{ p.go }}}}" aria-label="{{{{ p.t }}}}" title="{{{{ p.t }}}}" style="position:absolute;top:0;height:26px;left:{{{{ p.x }}}}%;width:5%;border:0;background:transparent;padding:0"></button></sc-for></div></sc-for>
<div style="color:#A4B5AE;margin-top:3px">Clean-up</div>{seg('cleans')}
<div style="display:flex;gap:6px;margin-top:2px">{btn('Advanced…', 'nop')}{btn('Reset', 'reset')}</div></div></sc-if>
<sc-if value="{{{{ src.midi }}}}" hint-placeholder-val="{{{{ false }}}}"><div style="display:flex;flex-direction:column;gap:6px">{cap('MIDI CLEAN-UP')}
<sc-for list="{{{{ ticks }}}}" as="k" hint-placeholder-count="3">{tick('k')}</sc-for></div></sc-if>
<div style="height:1px;background:#2B3B3D;margin:4px 0"></div>
<b style="font-size:13px">{{{{ src.count }}}}</b>{small('{{ src.diff }}')}
{tick('ghost')}
<span style="flex:1"></span>{small('{{ src.note }}')}</div>"""

roll = """<div style="position:relative;flex:1;min-width:0;height:196px;border-radius:0 6px 6px 0;overflow:hidden;background-color:#111C1F;background-image:repeating-linear-gradient(90deg,#3A4D50 0 1px,transparent 1px 12.5%)">
<sc-for list="{{ bars }}" as="b" hint-placeholder-count="8"><button onClick="{{ b.go }}" aria-label="{{ b.tip }}" title="{{ b.tip }}" style="position:absolute;left:{{ b.x }}%;top:0;width:12.5%;height:100%;border:0;background:{{ b.bg }};color:#A4B5AE;font-size:11px;padding:0"><span style="position:absolute;left:5px;top:3px">{{ b.n }}</span></button></sc-for>
<sc-for list="{{ notes }}" as="n" hint-placeholder-count="40"><button onClick="{{ n.pick }}" aria-label="{{ n.tip }}" title="{{ n.tip }}" style="position:absolute;left:{{ n.x }}%;top:{{ n.y }}px;width:{{ n.w }}%;min-width:3px;height:8px;border:{{ n.edge }};box-sizing:border-box;padding:0;border-radius:2px;background:{{ n.col }};opacity:{{ n.op }};box-shadow:{{ n.ring }}"></button></sc-for></div>"""
palette = """<div style="width:182px;flex:none;background:#172326;border-radius:6px 0 0 6px;box-sizing:border-box;padding:6px 8px;display:flex;flex-direction:column;gap:2px">
<sc-for list="{{ voices }}" as="v" hint-placeholder-count="5"><button onClick="{{ v.pick }}" aria-pressed="{{ v.on }}" style="height:28px;border:0;border-radius:4px;background:{{ v.bg }};color:#E3E8E5;display:flex;align-items:center;gap:8px;padding:0 6px;text-align:left;font-size:12px"><span style="width:20px;height:18px;line-height:18px;border-radius:4px;background:{{ v.col }};color:#101A1C;font-weight:700;font-size:11px;text-align:center;flex:none">{{ v.n }}</span><span style="flex:1">{{ v.name }}</span><span style="font-size:11px;color:{{ v.ink }}">{{ v.to }}</span></button></sc-for></div>"""
step = lambda k, tip: f'<button onClick="{{{{ r.{k} }}}}" aria-label="{tip}" title="{tip}" style="width:20px;height:22px;border:0;border-radius:4px;background:#1F2F32;color:#E3E8E5;font-size:13px;line-height:18px;padding:0">{"−" if k == "dn" else "+"}</button>'
rows = f"""<sc-for list="{{{{ rows }}}}" as="r" hint-placeholder-count="14"><sc-if value="{{{{ r.folder }}}}" hint-placeholder-val="{{{{ false }}}}"><div style="height:21px;display:flex;align-items:center;gap:6px;padding:0 10px;font-size:11px;font-weight:700;color:#A4B5AE">{svg(DOWN, 10, w=2.4)}{{{{ r.folder }}}}</div></sc-if>
<sc-if value="{{{{ r.id }}}}" hint-placeholder-val="{{{{ true }}}}"><div style="height:31px;display:flex;align-items:center;background:{{{{ r.bg }}}};box-shadow:{{{{ r.ring }}}};border-radius:4px"><button onClick="{{{{ r.pick }}}}" aria-pressed="{{{{ r.sel }}}}" style="width:172px;height:100%;border:0;background:transparent;color:{{{{ r.ink }}}};display:flex;align-items:center;gap:7px;padding:0;text-align:left;font-size:12px;font-weight:600;flex:none"><span style="width:4px;height:100%;background:{{{{ r.stripe }}}};flex:none"></span><svg aria-hidden="true" width="17" height="17" viewBox="0 0 20 20" style="flex:none;margin-left:6px"><path d="{{{{ r.f }}}}" fill="#A4B5AE" fill-rule="evenodd"></path><path d="{{{{ r.s }}}}" fill="none" stroke="#A4B5AE" stroke-width="1.4"></path></svg><span style="white-space:nowrap">{{{{ r.name }}}}</span><span style="font-size:11px;font-weight:400;color:#E0A05A">{{{{ r.tag }}}}</span></button><span style="width:54px;flex:none">{MS}</span>
<div style="position:relative;width:{PX}px;height:100%;flex:none"><button onClick="{{{{ r.drop }}}}" aria-label="{{{{ r.dropTip }}}}" title="{{{{ r.dropTip }}}}" style="position:absolute;left:{{{{ r.rx }}}}px;width:{{{{ r.rw }}}}px;top:6px;height:19px;border:0;padding:0 0 0 8px;border-radius:4px;background:{{{{ r.barBg }}}};color:#8A9A93;font-size:11px;text-align:left">{{{{ r.rest }}}}</button>
<sc-for list="{{{{ r.chips }}}}" as="c" hint-placeholder-count="1"><span title="{{{{ c.tip }}}}" style="position:absolute;left:{{{{ c.x }}}}px;top:6px;width:16px;height:19px;line-height:19px;text-align:center;border-radius:4px;background:{{{{ c.col }}}};color:#101A1C;font-weight:700;font-size:11px;box-shadow:{{{{ c.edge }}}}">{{{{ c.n }}}}</span></sc-for></div>
<sc-if value="{{{{ r.act }}}}" hint-placeholder-val="{{{{ true }}}}"><span style="display:flex;align-items:center;gap:2px;margin-left:10px;width:74px;flex:none">{step('dn', 'Octave down')}<span style="width:24px;text-align:center">{{{{ r.oct }}}}</span>{step('up', 'Octave up')}</span><button onClick="{{{{ r.dbl }}}}" title="Double this player at the octave: off, above, below" style="width:58px;height:22px;border:0;border-radius:4px;background:{{{{ r.dblBg }}}};color:#E3E8E5;font-size:11px;padding:0;flex:none">{{{{ r.dblT }}}}</button><span title="{{{{ r.outTip }}}}" style="flex:1;font-size:11px;color:{{{{ r.outCol }}}};text-align:right;padding-right:8px;white-space:nowrap">{{{{ r.out }}}}</span></sc-if></div></sc-if></sc-for>"""
middle = f"""<div style="flex:1;min-width:0;display:flex;flex-direction:column">
<div style="display:flex;align-items:center;gap:8px;height:32px;flex:none;padding:0 2px"><b style="font-size:11px;letter-spacing:.6px;color:#78B5AA;white-space:nowrap">2 · VOICES &amp; PLAYERS</b><span style="flex:1;font-size:11px;color:#A4B5AE;text-align:right;white-space:nowrap">{{{{ hint }}}}</span>{seg('counts')}{seg('modes')}</div>
<div style="display:flex;height:196px;flex:none">{palette}{roll}</div>
<div style="display:flex;height:34px;flex:none;margin-top:10px"><div style="width:226px;flex:none;box-sizing:border-box;padding:2px 10px 0;font-size:11px;color:#A4B5AE;white-space:nowrap">{{{{ chord }}}}</div><div style="position:relative;width:{PX}px;flex:none">{keys()}<sc-for list="{{{{ marks }}}}" as="m" hint-placeholder-count="5"><span style="position:absolute;left:{{{{ m.x }}}}px;top:0;width:5px;height:18px;background:{{{{ m.col }}}}"></span></sc-for></div><span style="margin-left:10px;width:74px;font-size:11px;color:#A4B5AE;padding-top:2px;text-align:center">Octave</span><span style="width:58px;font-size:11px;color:#A4B5AE;padding-top:2px;text-align:center">Double</span><span style="flex:1;font-size:11px;color:#A4B5AE;padding:2px 8px 0 0;text-align:right">Range</span></div>
<div style="background:#172326;border-radius:6px;padding:2px 0 6px">{rows}
<div style="display:flex;gap:8px;padding:6px 10px 0;align-items:center">{btn('+ New Track ▾', 'addPlayer', 'transparent', 'color:#E0913A;padding:0 4px')}{btn('+ Ensemble ▾', 'nop', 'transparent', 'color:#E0913A;padding:0 4px')}<span style="flex:1"></span>{seg('shows')}</div></div></div>"""

output = f"""<div style="width:286px;{PANEL}">
{section(3, 'EXPRESSION &amp; OUTPUT')}
{cap('ARTICULATION LIBRARIES')}
<div style="background:#1F2F32;border-radius:6px;padding:4px 0"><sc-for list="{{{{ libs }}}}" as="l" hint-placeholder-count="3"><button onClick="{{{{ l.pick }}}}" title="{{{{ l.tip }}}}" style="width:100%;height:26px;border:0;background:transparent;color:#E3E8E5;font-size:12px;display:flex;align-items:center;gap:8px;padding:0 9px;text-align:left"><span style="flex:1;white-space:nowrap">{{{{ l.t }}}}</span><span style="color:{{{{ l.ink }}}};white-space:nowrap">{{{{ l.lib }}}}</span></button></sc-for></div>
<div style="margin-top:4px">{cap('PERFORMANCE')}</div>
{tick('perf.art')}
<div style="background:#101A1C;border-radius:4px;padding:8px;display:flex;flex-direction:column;gap:6px"><div style="display:flex;font-size:11px"><b style="flex:1">{{{{ perf.who }}}}</b><span style="color:#A4B5AE">{{{{ perf.lib }}}}</span></div><div style="display:flex;height:8px;gap:1px;border-radius:2px;overflow:hidden;background:#1F2F32"><sc-for list="{{{{ perf.parts }}}}" as="a" hint-placeholder-count="3"><span style="width:{{{{ a.w }}}}%;background:{{{{ a.col }}}}"></span></sc-for></div><div style="display:flex;flex-wrap:wrap;gap:2px 10px;min-height:30px;font-size:11px;line-height:15px"><sc-for list="{{{{ perf.parts }}}}" as="a" hint-placeholder-count="3"><span style="white-space:nowrap"><span style="display:inline-block;width:7px;height:7px;border-radius:2px;background:{{{{ a.col }}}};margin-right:5px"></span>{{{{ a.t }}}}</span></sc-for><span style="color:#A4B5AE">{{{{ perf.none }}}}</span></div></div>
{tick('perf.dyn')}{small('{{ perf.dynText }}')}
{tick('perf.lev')}{small('{{ perf.levText }}')}
<div style="margin-top:4px">{cap('OUTPUT')}</div>
<div style="display:flex;align-items:center;gap:8px"><span style="flex:1;color:#A4B5AE">Source part</span>{seg('mutes')}</div>
<span style="flex:1"></span>
<b style="font-size:13px">{{{{ out.sum }}}}</b>{small('{{ out.text }}')}
<div style="display:flex;align-items:center;gap:6px;color:{{{{ out.col }}}};height:20px">{svg(LINK, 14)}{{{{ out.link }}}}</div>
<button onClick="{{{{ write }}}}" style="height:30px;border:0;border-radius:4px;background:#336A64;color:#E3E8E5;font-size:13px;font-weight:600">{{{{ out.btn }}}}</button></div>"""

LOGIC = 'const IC=' + json.dumps(ICON) + ';\nconst COL=' + json.dumps(COL) + r""";
const NAMES={1:['Melody'],2:['Melody','Bass'],3:['Melody','Middle','Bass'],4:['Melody','Second','Tenor','Bass'],5:['Melody','Second','Middle','Tenor','Bass'],6:['Melody','Second','Third','Middle','Tenor','Bass']};
const NN=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];
const nm=(p)=>NN[p%12]+(Math.floor(p/12)-2);
const R={flute:[60,96],oboe:[58,91],clarinet:[50,94],bassoon:[34,75],horn:[34,77],violin:[55,103],viola:[48,91],cello:[36,76],doubleBass:[28,67]};
const fold=(p,r)=>{while(p<r[0])p+=12;while(p>r[1])p-=12;return p;};
const octs=(n)=>n>0?'+'+n:n<0?'\u2212'+(-n):'0';
const MS=750; // one beat at 80 BPM, in milliseconds
// [start beat, length, pitch, sensitivity it needs]: an invented example, eight bars of 4/4.
const BASE=[[0,3,81,5],[3,1,79,5],[4,4,77,5],[8,2,76,5],[10,2,77,5],[12,4,74,5],[16,3,79,5],[19,1,81,5],[20,4,84,5],[24,.25,81,30],[24.25,.25,79,30],[24.5,.25,77,30],[24.75,.25,79,30],[25,1,81,5],[26,2,79,5],[28,4,77,5],
 [0,4,74,15],[4,4,74,15],[8,4,72,15],[12,4,69,20],[16,4,74,15],[20,4,74,15],[24,4,73,25],[28,4,74,15],
 [0,4,69,35],[4,4,70,35],[8,4,67,40],[12,4,65,35],[16,4,70,35],[20,4,69,40],[24,2,69,35],[26,2,67,35],[28,4,69,35],
 [0,4,62,20],[4,2,62,20],[6,2,65,20],[8,4,64,20],[12,4,57,20],[16,4,62,20],[20,4,65,20],[24,4,64,20],[28,4,62,20],
 [0,4,50,5],[4,4,46,5],[8,4,48,5],[12,4,50,5],[16,.45,43,5],[17,.45,43,5],[18,.45,43,5],[19,.45,43,5],[20,.45,41,5],[21,.45,41,5],[22,.45,41,5],[23,.45,41,5],[24,4,45,5],[28,4,38,5]].map((n,i)=>({k:'n'+i,s:n[0],l:n[1],p:n[2],need:n[3],clean:9}));
// What a transcription adds: harmonics and specks, with the clean-up level (1 to 3) that removes each.
const EXTRA=[[2,.08,93,40,9],[7.5,.09,88,40,9],[13.5,.1,81,45,9],[9,1.5,88,45,1],[5,2,82,50,2],[17,2,91,50,2],[21,1.5,77,60,3],[29,2,89,55,2],[14,1,62,75,9],[30,1.5,81,80,9]].map((n,i)=>({k:'x'+i,s:n[0],l:n[1],p:n[2],need:n[3],clean:n[4]}));
const JIT=[.02,-.015,.03,0,-.02,.012,-.03,.025];
const TINY=[[1.5,.06,70],[6.9,.05,63],[11,.07,71],[18.4,.06,75],[27.2,.05,66]];
function audioNotes(s){const all=[...BASE,...EXTRA],keep=[],gone=[];
  for(const n of all){let l=n.l;if(l>=.9)l+=(s.length-50)/50*.35;const next=BASE.filter(m=>m.p===n.p&&m.s>n.s).map(m=>m.s);if(next.length)l=Math.min(l,Math.min(...next)-n.s-.02);
    (s.sens<n.need||s.clean>=n.clean||l*MS<s.short?gone:keep).push({...n,l});}
  return {keep,gone,raw:all.length};}
function midiNotes(s){let raw=BASE.map((n,i)=>({...n,s:Math.max(0,n.s+JIT[i%8]),l:n.l>=.9?n.l+(BASE.some(m=>m.p===n.p&&Math.abs(m.s-n.s-n.l)<.01)?-.06:.05):n.l}));
  raw=raw.flatMap((n,i)=>[17,29,35,40].includes(i)?[{...n,l:2.3},{...n,k:n.k+'b',s:n.s+2,l:n.l-2}]:[n]);TINY.forEach((n,i)=>raw.push({k:'t'+i,s:n[0],l:n[1],p:n[2]}));
  const total=raw.length;let gone=[];
  if(s.tiny){gone=raw.filter(n=>n.l*MS<60);raw=raw.filter(n=>n.l*MS>=60);}
  if(s.merge){raw.sort((a,b)=>a.s-b.s);const o=[];for(const n of raw){const m=o.find(m=>m.p===n.p&&m.s+m.l>n.s+.06);if(m){m.l=Math.max(m.s+m.l,n.s+n.l)-m.s;gone.push(n);}else o.push({...n});}raw=o;}
  if(s.align){raw.sort((a,b)=>a.s-b.s);let g=[];const put=()=>{if(g.length){const at=g.reduce((a,n)=>a+n.s,0)/g.length;g.forEach(n=>{n.l+=n.s-at;n.s=at;});}};for(const n of raw){if(g.length&&n.s-g[0].s>.0667){put();g=[];}g.push(n);}put();}
  return {keep:raw,gone,raw:total};}
const perms=(a,n)=>n?a.flatMap((x,i)=>perms([...a.slice(0,i),...a.slice(i+1)],n-1).map(r=>[x,...r])):[[]];
// Follow lines: overlaps up to a third of the note (half a beat at most) are legato, then every voice goes on from its own last note.
// A second pass starts each voice from the mean pitch the first one gave it, so a bass that enters alone is still the bass.
function find(ns,want,mode,start){const on=ns.map(n=>n.s);
  const cut=ns.map(n=>{const o=on.filter(t=>t>n.s+.07&&t<n.s+n.l&&n.s+n.l-t<=Math.min(.5,n.l/3));return {...n,e:o.length?Math.min(...o):n.s+n.l};}).sort((a,b)=>a.s-b.s||b.p-a.p);
  const poly=Math.max(1,...cut.map(n=>cut.filter(m=>m.s<=n.s+.07&&m.e>n.s+.07).length)),count=want||Math.min(6,poly),last=start||Array(count).fill(null),busy=Array(count).fill(-9),held=Array(count).fill(0),out={};
  for(let i=0;i<cut.length;){const g=[];const t=cut[i].s;while(i<cut.length&&cut[i].s-t<=.07)g.push(cut[i++]);g.sort((a,b)=>b.p-a.p);
    const free=[...Array(count).keys()].filter(v=>busy[v]<=t+.07),extra=[];
    while(g.length>free.length){let b=g.length>2?1:g.length-1;for(let j=1;j<g.length-1;j++)if(g[j-1].p-g[j].p<g[b-1].p-g[b].p)b=j;extra.push(...g.splice(b,1));}
    let best=null,low=1e9;for(const c of perms(free,g.length)){let cost=0;const row=[...Array(count).keys()].filter(v=>busy[v]>t+.07&&!c.includes(v)).map(v=>[v,held[v]]);g.forEach((n,j)=>{cost+=mode==='Top down'?c[j]*.5:last[c[j]]===null?0:Math.abs(n.p-last[c[j]]);row.push([c[j],n.p]);});
      row.sort((a,b)=>a[0]-b[0]);for(let a=0;a<row.length;a++)for(let b=a+1;b<row.length;b++)if(row[a][1]<row[b][1])cost+=5;if(cost<low-1e-9){low=cost;best=c;}}
    g.forEach((n,j)=>{const v=best[j];out[n.k]=v;last[v]=held[v]=n.p;busy[v]=n.e;});
    extra.forEach(n=>{let b=0;for(let v=1;v<count;v++)if(last[v]!==null&&(last[b]===null||Math.abs(last[v]-n.p)<Math.abs(last[b]-n.p)))b=v;out[n.k]=b;});}
  const mean=Array.from({length:count},(_,v)=>{const q=ns.filter(n=>out[n.k]===v);return q.length?q.reduce((a,n)=>a+n.p,0)/q.length:0;}),rank=[...mean.keys()].sort((a,b)=>mean[b]-mean[a]);
  if(!start&&mode!=='Top down')return find(ns,want,mode,rank.map(v=>mean[v]));
  for(const k in out)out[k]=rank.indexOf(out[k]);return {out,count,poly};}
// The D132 rules on the highest line of a player.
function classify(ns){const top=ns.filter(n=>!ns.some(m=>m!==n&&m.p>n.p&&m.s<=n.s+.07&&m.s+m.l>n.s+.3)).sort((a,b)=>a.s-b.s),r={Legato:0,Sustain:0,Staccato:0,Spiccato:0};
  const tiny=top.map(n=>n.l<=.27);top.forEach((n,i)=>{const nx=top[i+1],pv=top[i-1];let a=i,b=i;while(a>0&&tiny[a-1])a--;while(b<top.length-1&&tiny[b+1])b++;
    const w=(nx&&n.s+n.l>nx.s+.01)||(pv&&pv.s+pv.l>n.s+.01)?'Legato':tiny[i]&&b-a>=3?'Spiccato':n.l<=.5&&(!nx||nx.s-n.s-n.l>.1)?'Staccato':'Sustain';r[w]++;});return {r,n:top.length};}
const ACOL={Legato:'#78B5AA',Sustain:'#8FA5DE',Staccato:'#D9AE52',Spiccato:'#DB8A72'};
const P=(id,name,ic,v,o)=>({id,name,ic,v,oct:0,dbl:0,...(o||{})});
class Component extends DCLogic {
  state={audio:__AUDIO__,sens:55,length:65,short:80,clean:2,tiny:true,align:true,merge:true,ghost:true,want:0,mode:'Follow lines',fix:{},beat:0,hot:0,note:null,sel:'__SEL__',used:false,written:false,art:true,dyn:__AUDIO__,lev:true,mute:true,lib:{Strings:1,Woodwinds:1,Brass:0,sv:0,x1:0},pl:[
    P('fl','Flute','flute',__FL__,{oct:1,fam:'Woodwinds'}),P('ob','Oboe','oboe',[],{fam:'Woodwinds'}),P('cl','Clarinet','clarinet',[],{fam:'Woodwinds'}),P('bn','Bassoon','bassoon',[],{fam:'Woodwinds'}),
    P('hn','Horns','horn',[],{fam:'Brass'}),
    P('v1','Violins I','violin',['Melody'],{fam:'Strings'}),P('v2','Violins II','violin',['Second'],{fam:'Strings'}),P('va','Violas','viola',['Middle'],{fam:'Strings'}),P('vc','Cellos','cello',['Tenor'],{fam:'Strings'}),P('cb','Basses','doubleBass',['Bass'],{fam:'Strings'}),
    P('sv','Solo Violin','violin',__SV__,{fam:'New tracks',isNew:true})]};
  put(o){this.setState({...o,written:false});}
  up(id,f){this.put({pl:this.state.pl.map(p=>p.id===id?{...p,...f(p)}:p)});}
  renderVals(){
    const s=this.state,k=346/74,got=s.audio?audioNotes(s):midiNotes(s),f=find(got.keep,s.want,s.mode),vo=n=>Math.min(f.count-1,s.fix[n.k]??f.out[n.k]),VN=NAMES[f.count];
    const op=(t,on,pick)=>({t,on,bg:on?'#336A64':'#1F2F32',pick}),box=(t,v,on,pick,ok=true)=>({t,v,on,pick,tick:on&&ok?'#78B5AA':'none',ink:ok?'#E3E8E5':'#8A9A93'});
    // a track keeps its voice by role, so the bass stays with the basses when the number of voices changes
    const pl=s.pl.map(p=>({...p,v:p.v.map(n=>VN.indexOf(n)).filter(v=>v>=0).sort()})),playing=pl.filter(p=>p.v.length),at=v=>{const n=got.keep.find(n=>vo(n)===v&&n.s<=s.beat+.08&&n.s+n.l>s.beat+.08);return n?n.p:null;};
    const voices=VN.map((name,i)=>{const c=pl.filter(p=>p.v.includes(i)).length;return {n:i+1,name,col:COL[i],on:s.hot===i,bg:s.hot===i?'#2A4144':'transparent',to:c?c+(c>1?' tracks':' track'):'no track',ink:c?'#A4B5AE':'#D48E86',pick:()=>s.note?this.put({fix:{...s.fix,[s.note]:i},note:null,hot:i}):this.setState({hot:i})};});
    const y=p=>182-(p-36)*2.9,draw=(n,g)=>({x:n.s/32*100,w:Math.min(n.l,32-n.s)/32*100-.2,y:y(n.p),edge:g?'1px solid #7C8C86':'0',col:g?'transparent':COL[vo(n)],op:g?.75:s.hot===vo(n)||s.note===n.k?1:.6,ring:!g&&s.note===n.k?'0 0 0 1.5px #EDF1EF':'none',tip:g?nm(n.p)+', removed by the clean-up':nm(n.p)+', voice '+(vo(n)+1)+(n.k in s.fix?', corrected by hand':''),pick:()=>g?0:this.setState({note:s.note===n.k?null:n.k,beat:n.s})});
    const notes=[...(s.ghost?got.gone.map(n=>draw(n,true)):[]),...got.keep.map(n=>draw(n,false))];
    const b0=Math.floor((s.beat+.05)/4),bars=Array.from({length:8},(_,i)=>({n:9+i,x:i*12.5,bg:i===b0?'rgba(120,181,170,.10)':'transparent',tip:'Show the chord of bar '+(9+i),go:()=>this.setState({beat:i*4,note:null})}));
    const rows=[];let fam='';
    for(const p of pl){const r=R[p.ic],v=p.v,act=v.length>0,has=p.v.includes(s.hot);if(s.used&&!act)continue;if(p.fam!==fam){fam=p.fam;rows.push({folder:fam});}
      const chips=[],mine=got.keep.filter(n=>v.includes(vo(n))),out=mine.filter(n=>n.p+12*p.oct<r[0]||n.p+12*p.oct>r[1]).length;
      v.forEach(x=>{const q=at(x);if(q===null)return;const w=q+12*p.oct,g=fold(w,r),add=z=>chips.push({n:x+1,x:(z-26)*k-6,col:COL[x],edge:g!==w?'0 0 0 1.5px #101A1C,0 0 0 3px #D48E86':'none',tip:'Voice '+(x+1)+' sounds '+nm(z)});add(g);if(p.dbl){const d=g+12*p.dbl;if(d>=r[0]&&d<=r[1])add(d);}});
      const wood=p.fam==='Woodwinds';
      rows.push({id:p.id,name:p.name,tag:p.isNew?'new':'',f:IC[p.ic][0],s:IC[p.ic][1],sel:s.sel===p.id,act,ink:act?'#E3E8E5':'#8A9A93',stripe:p.isNew?'#E0913A':p.ic==='horn'?'#A8703A':wood?'#5E8F62':'#4A6BA8',bg:s.sel===p.id?'#1F2F32':'transparent',ring:s.sel===p.id?'inset 0 0 0 1.5px #78B5AA':'none',
        rx:(r[0]-26)*k,rw:(Math.min(r[1],100)-r[0])*k,barBg:act?'#2C4246':'#1C2A2D',rest:act?'':'Rests',dropTip:(has?'Take voice ':'Give voice ')+(s.hot+1)+(has?' from ':' to ')+p.name,drop:()=>{this.setState({sel:p.id});this.up(p.id,q=>({v:has?q.v.filter(x=>x!==VN[s.hot]):[...q.v,VN[s.hot]]}));},
        pick:()=>this.setState({sel:p.id}),chips,oct:octs(p.oct),dn:()=>this.up(p.id,q=>({oct:Math.max(-3,q.oct-1)})),up:()=>this.up(p.id,q=>({oct:Math.min(3,q.oct+1)})),dbl:()=>this.up(p.id,q=>({dbl:q.dbl===0?1:q.dbl===1?-1:0})),dblT:p.dbl===1?'Above':p.dbl===-1?'Below':'Off',dblBg:p.dbl?'#336A64':'#1F2F32',
        out:out?out+' out':'OK',outCol:out?'#D48E86':'#A4B5AE',outTip:out?out+' of '+mine.length+' notes are out of range and move to the nearest octave':'Every note is in range'});}
    const q=pl.find(p=>p.id===s.sel),key=q.isNew?q.id:q.fam,qv=q.v,L=['No map \u00b7 Pick \u25be',{Strings:'CSS Strings',Woodwinds:'CSW Woodwinds',Brass:'CSB Brass'}];
    const libOf=(id,f)=>s.lib[id]?(L[1][f]||'CSS Strings'):'';const groups=[];
    for(const p of playing){const id=p.isNew?p.id:p.fam;const g=groups.find(g=>g.id===id);if(g)g.c++;else groups.push({id,t:p.isNew?p.name:p.fam,c:1,fam:p.fam});}
    const libs=groups.map(g=>({t:g.t+(s.pl.find(p=>p.id===g.id)?'':' ('+g.c+(g.c>1?' tracks)':' track)')),lib:s.lib[g.id]?libOf(g.id,g.fam)+' \u2713':L[0],ink:s.lib[g.id]?'#78B5AA':'#D48E86',tip:'Choose the articulation library',pick:()=>this.put({lib:{...s.lib,[g.id]:s.lib[g.id]?0:1}})}));
    const cl=classify(got.keep.filter(n=>qv.includes(vo(n)))),has=!!s.lib[key],noLib=groups.filter(g=>!s.lib[g.id]).length;
    const parts=s.art&&has&&cl.n?Object.keys(cl.r).filter(a=>cl.r[a]).map(a=>({w:cl.r[a]/cl.n*100,t:a+' '+Math.round(cl.r[a]/cl.n*100)+'%',col:ACOL[a]})):[];
    const perf={who:q.name,lib:has?libOf(key,q.fam):'no library',parts,none:!qv.length?'Rests: no voice yet.':!s.art?'Notes only, no articulations.':!has?'Pick a library to classify this track.':'',
      art:box('Classify articulations','',s.art,()=>this.put({art:!s.art})),
      dyn:box('Dynamics \u2192 CC1 / velocity','',s.dyn&&s.audio,()=>s.audio&&this.put({dyn:!s.dyn}),s.audio),dynText:s.audio?'Read from the audio level: mp to f, 4 marks.':'The MIDI has no dynamics marks: its velocities are kept.',
      lev:box('Level match (CC7)','',s.lev&&s.dyn&&s.audio,()=>s.audio&&s.dyn&&this.put({lev:!s.lev}),s.audio&&s.dyn),levText:s.audio&&s.dyn?'Evens out the articulations with the levels of each library.':'Works together with Dynamics.'};
    const fixes=Object.keys(s.fix).filter(x=>got.keep.some(n=>n.k===x)).length,news=playing.filter(p=>p.isNew).length;
    const src=s.audio?{name:'Suno_Other_Strings.wav',info:'bars 9\u201316 \u00b7 48 kHz \u00b7 80 BPM, warped',from:'Stem: Other \u00b7 Dettato: Strings',state:'Analysis kept',note:'The audio is not changed. These controls work on the kept analysis, without a new transcription.'}
      :{name:'Piano_Sketch_Strings.mid',info:'Track: Sketch Piano \u00b7 bars 9\u201316',from:got.raw+' notes \u00b7 up to '+f.poly+' at once',state:'MIDI ready',note:'The source part is not changed. Edit it in the piano roll and this view follows.'};
    Object.assign(src,{audio:s.audio,midi:!s.audio,count:got.keep.length+' notes in '+f.count+' voices',diff:got.gone.length+(got.gone.length===1?' note':' notes')+(s.audio?' left out':' removed or merged')+(fixes?' \u00b7 '+fixes+' corrected by hand':'')});
    const bar=(t,key,lo,hi,unit)=>({t,w:(s[key]-lo)/(hi-lo)*100,v:key==='short'&&!s[key]?'Off':s[key]+' '+unit,steps:Array.from({length:20},(_,i)=>{const v=Math.round((lo+(hi-lo)*(i+1)/20)/5)*5;return {x:i*5,t:t+' '+v+' '+unit,go:()=>this.put({[key]:i===0?lo:v})};})});
    const marks=VN.map((_,v)=>[at(v),v]).filter(m=>m[0]!==null).map(m=>({x:(m[0]-26)*k,col:COL[m[1]]})),sound=VN.map((_,v)=>at(v)).filter(x=>x!==null).map(nm);
    return {nop:()=>{},src,voices,notes,bars,rows,marks,libs,perf,
      sliders:[bar('Sensitivity','sens',0,100,'%'),bar('Note length','length',0,100,'%'),bar('Shortest note','short',0,250,'ms')],cleans:['Off','Gentle','Std','Strong'].map((t,i)=>op(t,s.clean===i,()=>this.put({clean:i}))),reset:()=>this.put({sens:50,length:50,short:0,clean:2}),
      ticks:[box('Remove short notes','< 60 ms',s.tiny,()=>this.put({tiny:!s.tiny})),box('Align chord onsets','\u00b1 25 ms',s.align,()=>this.put({align:!s.align})),box('Merge same-pitch overlaps','',s.merge,()=>this.put({merge:!s.merge}))],
      ghost:box('Show removed notes','',s.ghost,()=>this.setState({ghost:!s.ghost})),
      counts:[op('Auto \u00b7 '+Math.min(6,f.poly),!s.want,()=>this.put({want:0,hot:0})),...[3,4,5,6].map(n=>op(''+n,s.want===n,()=>this.put({want:n,hot:0})))],modes:['Follow lines','Top down'].map(m=>op(m,s.mode===m,()=>this.put({mode:m}))),shows:[op('All tracks',!s.used,()=>this.setState({used:false})),op('In use',s.used,()=>this.setState({used:true}))],
      mutes:[op('Muted',s.mute,()=>this.setState({mute:true})),op('Plays',!s.mute,()=>this.setState({mute:false}))],
      hint:s.note?'Choose the voice of this note':'',chord:'Bar '+(b0+9)+': '+sound.join(' '),
      addPlayer:()=>{if(!s.pl.some(p=>p.id==='x1'))this.put({sel:'x1',pl:[...s.pl,P('x1','Solo Cello','cello',[],{fam:'New tracks',isNew:true})]});},
      out:{sum:playing.length+' tracks'+(news?', '+news+' new':''),text:s.written?'Ordinary MIDI parts now. Edit them in the piano roll.':noLib&&s.art?noLib+(noLib>1?' tracks or families have':' track or family has')+' no library: notes only.':'Every track has its library.',link:s.written?'Written as MIDI':'Linked: tracks follow every change',col:s.written?'#A4B5AE':'#78B5AA',btn:s.written?'Link Again':'Write to Tracks'},
      write:()=>this.setState({written:!s.written}),status:s.written?playing.length+' parts written.':playing.length+' tracks follow '+src.name+'.'};
  }
}"""
def view(file, title, text, audio):
    js = LOGIC
    for a, b in {'__AUDIO__': 'true' if audio else 'false', '__SEL__': 'v1' if audio else 'cb', '__FL__': "['Melody']" if audio else '[]', '__SV__': "['Melody']" if audio else '[]'}.items(): js = js.replace(a, b)
    page(file, title, W, H, head(title, text) + window(transport('ORCHESTRA'), f'<div style="flex:1;min-height:0;display:flex;gap:12px;padding:8px 12px 0">{source}{middle}{output}</div>', '{{ status }}'), js)
view('Main.dc.html', 'Orchestra view · from audio', 'Opened with Orchestrate… on an audio part. Left to right: clean the transcription, share the voices, choose the expression and write. Try it: move the Dettato controls and watch the voices change; pick a voice, then click a track’s range; click a note, then a voice, to correct it.', True)
view('Midi.dc.html', 'Orchestra view · from MIDI', 'The same view on a MIDI part. Only the first section changes: switch a clean-up off to see the specks and doubled notes it removes. This part has no dynamics marks, so its velocities are kept.', False)

# ================================================================ How the voices are found (both results are computed here)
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
def follow(ns):  # proposal: ignore short legato overlaps, then the smallest total step from each line's last note
    cut = [(s, min([l] + [t - s for t, _, _ in ns if s < t < s + l and s + l - t <= min(.5, l / 3)]), p) for s, l, p in ns]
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
body = head('Finding the voices', "The same four bars, written as a transcription writes them: a legato melody whose notes overlap slightly and which rests in bar 3, over a held chord. Colour and number are the voice each note gets.") + f'<div style="display:flex;gap:24px">{side("Split chord into tracks, today", f"{few(na).capitalize()} from a four-part texture. Each note takes its rank in the chord at that moment, so the melody is spread over {few(mel(a))} and changes track when it overlaps or rests.", a)}{side("Follow lines, proposed", f"{few(nb).capitalize()}. Short legato overlaps are ignored and each voice continues from its own last note, so the melody stays in {few(mel(b))} and leaves a rest in bar 3.", b)}</div>'
page('Lines.dc.html', 'Finding the voices', 1180, 460, body, 'class Component extends DCLogic { renderVals() { return {}; } }')

json.dump({"v": 3, "createdOnFiles": {"v": 1, "at": "2026-12-29T18:00:00Z"}, "title": "Orchestra view (D154)", "launch": {"view": "canvas"}, "pages": [],
  "boards": {"Main.dc.html": {"x": 0, "y": 0, "w": W, "h": H, "title": "Orchestra view · from audio", "is_interactive": True},
             "Midi.dc.html": {"x": W + 80, "y": 0, "w": W, "h": H, "title": "Orchestra view · from MIDI", "is_interactive": True},
             "Lines.dc.html": {"x": 0, "y": H + 120, "w": 1180, "h": 460, "title": "Finding the voices"}},
  "order": ["Main.dc.html", "Midi.dc.html", "Lines.dc.html"], "notes": {}, "designSystems": []}, open(f'{here}/canvas.json', 'w'), ensure_ascii=False)
