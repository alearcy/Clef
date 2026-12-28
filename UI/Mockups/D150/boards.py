#!/usr/bin/env python3
"""Builds the D150 mockup boards (*.dc.html, canvas.json)."""
import json, os
here = os.path.dirname(os.path.abspath(__file__))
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
FONT = "-apple-system,'SF Pro Text',system-ui,sans-serif"
def page(file, title, w, h, body, js='class Component extends DCLogic { renderVals() { return {}; } }'):
    root = f'<div style="width:{w}px;height:{h}px;box-sizing:border-box;padding:32px;background:#101A1C;color:#E3E8E5;font-family:{FONT};font-size:13px;display:flex;flex-direction:column;gap:20px">'
    tail = '\n</x-dc>\n<script type="text/x-dc" data-dc-script data-props=\'{"$preview":{"width":%d,"height":%d}}\'>\n%s\n</script>\n</body>\n</html>\n' % (w, h, js)
    open(f'{here}/{file}', 'w', encoding='utf-8').write(HEAD % title + root + body + '</div>' + tail)
def head(t, c, tag='h1'):
    return f'<div style="display:flex;flex-direction:column;gap:6px"><{tag} style="margin:0;font-size:18px">{t}</{tag}><div style="font-size:12px;line-height:18px;color:#A4B5AE;max-width:900px">{c}</div></div>'

# ---- glyphs
def svg(p, px=16, col='currentColor', w=1.6): return f'<svg aria-hidden="true" width="{px}" height="{px}" viewBox="0 0 20 20" style="flex:none" fill="none" stroke="{col}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round">{p}</svg>'
FREEZE = '<path d="M10 2V18M3.1 6L16.9 14M16.9 6L3.1 14M7.8 3.4L10 5.4L12.2 3.4M7.8 16.6L10 14.6L12.2 16.6"></path>'
WARN = '<path d="M10 2.5L18.5 17.5H1.5ZM10 8V12.5M10 14.9V15.1"></path>'
POWER = '<path d="M10 2.5V9M6 5.2A6.5 6.5 0 1 0 14 5.2"></path>'
DOWN = '<path d="M3 7L10 14L17 7"></path>'; RIGHT = '<path d="M7 3L14 10L7 17"></path>'
SEARCH = '<circle cx="8.5" cy="8.5" r="5"></circle><path d="M12.5 12.5L17 17"></path>'
MIDI = '<rect x="2.1" y="3.6" width="15.8" height="12.8" rx="1.4"></rect><path d="M6.3 3.6h2.2v7.1h-2.2zM11.5 3.6h2.2v7.1h-2.2z" fill="currentColor" stroke="none"></path>'
OUT = '<path d="M11 3.5H4.5C3.7 3.5 3 4.2 3 5V15C3 15.8 3.7 16.5 4.5 16.5H11M8 10H17.5M14 6.5L17.5 10L14 13.5"></path>'
ARM = '<circle cx="10" cy="10" r="7.5"></circle><circle cx="10" cy="10" r="3"></circle>'
MON = '<path d="M2 7.5H5L10 3V17L5 12.5H2Z" fill="currentColor" stroke="none"></path><path d="M13 14L15.5 7L18 14M13.8 12H17.2"></path>'

# ---- mixer strip (snapshots/track-icons-mixer.png)
TEAL = '#2E7D6E'
def btn(x, on=None, off=False):
    b, c = {'freeze': ('#78B5AA', '#101A1C'), 'solo': ('#D8B23C', '#101A1C'), 'mute': ('#882820', '#E3E8E5')}.get(on, ('#1F2F32', '#E3E8E5'))
    if off: b, c = '#172326', '#74847D'
    return f'<span style="flex:1;height:20px;display:flex;align-items:center;justify-content:center;border-radius:4px;background:{b};color:{c};font-size:11px;font-weight:700;{"box-shadow:inset 0 0 0 1px #2B3B3D;" if off else ""}">{x}</span>'
SCALE = ((6, 0), (0, 20), (-6, 38), (-12, 55), (-24, 82), (-36, 103), (-48, 118))
def strip(name, out=False, lines=None, sel=False, frozen=False, missing=False, meter=0, muted=False, dim=False, kids=0, col=TEAL, fader=20, db='0.0'):
    glyph = svg(WARN, 18, '#C7847C') if missing else svg(OUT if out else MIDI, 18, '#A4B5AE')
    b = ('' if out else btn(svg(POWER, 12))) + btn(svg(FREEZE, 13), 'freeze' if frozen else None) + btn('M', 'mute' if muted else None) + btn('S')
    ticks = ''.join(f'<span style="position:absolute;right:35px;top:{y}px;font-size:11px;line-height:12px;color:#A4B5AE">{v}</span>' for v, y in SCALE)
    lv = '' if missing or not meter else ''.join(f'<span style="position:absolute;left:{x}px;bottom:1px;width:6px;height:{m}px;background:#78B5AA"></span>' for x, m in ((1, meter), (8, meter - 7)))
    nm = ''.join(f'<span>{x}</span>' for x in (lines or [name]))
    fade = 'opacity:.45;' if missing or dim else ''
    return f'''<div style="position:relative;width:91px;height:390px;flex:none;box-sizing:border-box;padding:8px 5px 6px;background:#172326;display:flex;flex-direction:column;gap:8px;{"box-shadow:inset 0 0 0 1.5px #78B5AA;" if sel else ""}">
<div style="height:20px;border-radius:4px;background:#1F2F32;color:#A4B5AE;font-size:11px;display:flex;align-items:center;justify-content:center;gap:6px">Read {svg(DOWN, 10)}</div>
<div style="display:flex;justify-content:space-around;font-size:11px;color:#A4B5AE;text-align:center;{fade}"><span><span style="display:block;width:26px;height:26px;box-sizing:border-box;border-radius:13px;background:#1F2F32;border:1px solid #2B3B3D;margin-bottom:4px;padding-left:11px"><span style="display:block;width:2px;height:10px;background:#E3E8E5;margin-top:3px"></span></span>C</span><span><span style="display:flex;align-items:center;justify-content:center;width:26px;height:26px;box-sizing:border-box;border-radius:13px;background:#1F2F32;border:1px solid #2B3B3D;margin:0 auto 4px">{svg('<path d="M4 5L10 15L16 5" fill="#336A64"></path>', 16, "#78B5AA")}</span>100%</span></div>
<div style="position:relative;height:138px;margin-top:4px"><span style="position:absolute;left:16px;top:0;bottom:0;width:5px;border-radius:3px;background:#1F2F32"></span><span style="position:absolute;left:8px;top:{fader - 14}px;width:21px;height:38px;border-radius:4px;background:#336A64;{fade}"><span style="position:absolute;left:3px;right:3px;top:18px;height:1.5px;background:#E3E8E5"></span></span>{ticks}<span style="position:absolute;right:8px;top:0;bottom:0;width:15px;background:#101A1C;box-shadow:inset 0 0 0 1px #2B3B3D">{lv}</span><span style="position:absolute;right:1px;top:0;bottom:0;width:5px;background:#101A1C;box-shadow:inset 0 0 0 1px #2B3B3D"></span></div>
<div style="text-align:center;font-size:12px;font-weight:600;line-height:14px;{fade}">{db} dB</div>
<div style="display:flex;gap:2px">{b}</div>
<div style="height:20px;border-radius:4px;background:#1F2F32;font-size:12px;display:flex;align-items:center;justify-content:center">Master</div>
<div style="height:20px;display:flex;align-items:center;justify-content:center">{glyph}</div>
<b style="height:36px;box-sizing:border-box;border:1px solid {col};background:{col}66;border-radius:4px;display:flex;flex-direction:column;align-items:center;justify-content:center;font-size:12px;line-height:15px;text-align:center;white-space:nowrap">{nm}</b></div>'''
def bar(text, n, open_=True, count=''):
    return f'<div style="width:{n * 92 - 1}px;height:18px;box-sizing:border-box;padding:0 6px;background:#3A4848;display:flex;align-items:center;gap:6px;font-size:11px;font-weight:600;white-space:nowrap">{svg(DOWN if open_ else RIGHT, 10, w=2)}<span style="flex:1">{text}</span><span style="font-weight:400;color:#C4CECA">{count}</span></div>'
def group(b, strips): return f'<div style="display:flex;flex-direction:column;gap:2px">{b}<div style="display:flex;gap:1px">{"".join(strips)}</div></div>'

# =============================================================== 1 choose
W1, H1 = 1140, 640
row = '''<sc-for list="{{ rows }}" as="r" hint-placeholder-count="7"><button onClick="{{ r.pick }}" title="{{ r.tip }}" aria-pressed="{{ r.on }}" style="height:28px;border:0;border-radius:4px;background:transparent;padding:0 8px;display:flex;align-items:center;gap:10px;text-align:left;color:{{ r.ink }};font:13px ''' + FONT.replace("'", '') + '''"><svg aria-hidden="true" width="16" height="16" viewBox="0 0 17 17" style="flex:none"><rect x=".5" y=".5" width="16" height="16" rx="3" fill="#1F2F32" stroke="{{ r.edge }}"></rect><path d="M4 8.5l3 3 6-7" fill="none" stroke="{{ r.tick }}" stroke-width="2"></path></svg><span style="flex:1">{{ r.n }}</span><span style="font-size:11px;color:{{ r.sub }}">{{ r.w }}</span></button></sc-for>'''
sname = strip('{{ s.n }}', out=True, meter=58)
body = head('Choose the outputs', 'Instrument Outputs opens from the instrument slot, the track menu or the command. Tick an output to give it a channel, untick it to remove the channel. Try it: the strips on the left follow. In Clef, closing the list applies the change as one undo step.') + f'''
<div style="display:flex;gap:40px;align-items:flex-start"><div style="width:643px;flex:none"><div style="display:flex;flex-direction:column;gap:2px"><div style="width:{{{{ barW }}}};height:18px;box-sizing:border-box;padding:0 6px;background:#3A4848;display:flex;align-items:center;gap:6px;font-size:11px;font-weight:600;white-space:nowrap">{svg(DOWN, 10, w=2)}<span style="flex:1;overflow:hidden">Strings</span><span style="font-weight:400;color:#C4CECA">{{{{ count }}}}</span></div><div style="display:flex;gap:1px">{strip('Strings', sel=True, meter=74)}<sc-for list="{{{{ strips }}}}" as="s" hint-placeholder-count="3">{sname}</sc-for></div></div></div>
<div style="width:380px;box-sizing:border-box;background:#172326;border:1.25px solid #48565A;border-radius:8px;box-shadow:0 10px 30px #0008;padding:14px;display:flex;flex-direction:column;gap:10px">
<div style="display:flex;align-items:baseline;gap:6px"><b style="font-size:13px">Instrument Outputs</b><span style="font-size:11px;color:#A4B5AE">· Kontakt 8 on Strings</span></div>
<div style="position:relative"><span style="position:absolute;left:8px;top:7px;color:#A4B5AE">{svg(SEARCH, 14)}</span><input aria-label="Find output" placeholder="Find output" value="{{{{ q }}}}" onInput="{{{{ setQ }}}}" style="width:100%;height:28px;box-sizing:border-box;border:1px solid #3A4D50;border-radius:4px;background:#1F2F32;color:#E3E8E5;padding:0 10px 0 28px;font:13px {FONT.replace("'", '')}"></div>
<div style="display:flex;flex-direction:column;gap:2px;height:252px"><div style="display:flex;padding:2px 8px 4px;font-size:11px;font-weight:700;color:#A4B5AE"><span style="flex:1">KONTAKT 8</span><span>WIDTH</span></div>{row}<sc-if value="{{{{ none }}}}" hint-placeholder-val="{{{{ false }}}}"><div style="padding:8px;color:#A4B5AE">No output matches this search.</div></sc-if></div>
<div style="border-top:1px solid #2B3B3D;padding-top:10px;font-size:11px;line-height:16px;color:#A4B5AE">{{{{ hint }}}}</div>
</div></div>'''
js = r'''const O=[['Main','Stereo',1],['Close','Stereo'],['Tree','Stereo'],['Outriggers','Stereo'],['Ambient','Stereo'],['Spot','Mono'],['Aux 1','Stereo'],['Aux 2','Used in the rack',2]];
class Component extends DCLogic {
  state={q:'',on:['Close','Tree','Ambient']};
  renderVals(){
    const s=this.state,q=s.q.trim().toLowerCase();
    const rows=O.filter((o)=>o[0].toLowerCase().includes(q)).map(([n,w,k])=>{const lock=k===1,dead=k===2,on=lock||s.on.includes(n);return {n:lock?'Main (this track)':n,w,on,
      ink:dead||lock?'#8A9A93':'#E3E8E5',sub:dead?'#C7847C':'#A4B5AE',edge:dead||lock?'#2B3B3D':'#3A4D50',tick:on?(lock?'#74847D':'#78B5AA'):'none',
      tip:lock?'The main output is always the instrument track':dead?'Aux 2 is cabled to other nodes in the rack. Remove those cables to give it a channel.':n,
      pick:()=>{ if(k) return; this.setState((t)=>({on:t.on.includes(n)?t.on.filter((x)=>x!==n):[...t.on,n]})); }};});
    const strips=O.filter((o)=>s.on.includes(o[0])).map((o)=>({n:o[0]}));
    const c=strips.length;
    return {q:s.q,setQ:(e)=>this.setState({q:e.target.value}),rows,none:!rows.length,strips,barW:((c+1)*92-1)+'px',count:c?c+(c===1?' output':' outputs'):'',
      hint:c+' of 7 extra outputs have a channel. An output without a channel is silent.'};
  }
}'''
page('Main.dc.html', 'Choose instrument outputs', W1, H1, body, js)

# =============================================================== 2 mixer
W2, H2 = 1192, 650
A = [strip('Strings', sel=True, meter=74), strip('Close', True, meter=66), strip('Tree', True, meter=58, fader=32, db='-4.0'), strip('Ambient', True, meter=40, fader=50, db='-10.0')]
body = head('Mixer', 'Output channels stand to the right of their instrument, under one bar, in output order. The bar opens and closes them. Their glyph is new; they have no arm, monitor, instrument slot or power button.') + f'''
<div style="display:flex;gap:40px">
<div style="display:flex;flex-direction:column;gap:12px">{group(bar("Strings", 4, count="3 outputs"), A)}<div style="font-size:12px;color:#A4B5AE">Open</div></div>
<div style="display:flex;flex-direction:column;gap:12px">{group(bar("3 outputs", 1, False), [strip("Strings", sel=True, meter=74)])}<div style="font-size:12px;color:#A4B5AE">Closed</div></div>
<div style="display:flex;flex-direction:column;gap:12px">{group(bar("Strings", 3, count="2 outputs"), [strip("Strings", meter=74), strip("Close", True, meter=66), strip("Ambient", True, missing=True)])}<div style="width:275px;font-size:12px;line-height:18px;color:#A4B5AE">After replacing the instrument with one that has fewer outputs. The tooltip on Ambient says: "This instrument has no output 5. The channel is silent."</div></div>
<div style="display:flex;flex-direction:column;gap:12px">{group(bar("Strings", 3, count="2 outputs"), [strip("Strings", frozen=True, meter=74), strip("Close", True, frozen=True, meter=66), strip("Tree", True, frozen=True, meter=58)])}<div style="width:275px;font-size:12px;line-height:18px;color:#A4B5AE">Frozen. The button on any of the three freezes or unfreezes the whole group.</div></div>
</div>'''
page('Mixer.dc.html', 'Output channels in the mixer', W2, H2, body)

# =============================================================== 3 arrangement
W3, H3, LANE = 1240, 640, 856
grid = 'background-color:#111C1F;background-image:repeating-linear-gradient(90deg,#3A4D50 0 1px,transparent 1px 107px)'
def ms(c=''): return ''.join(f'<span style="width:22px;height:20px;line-height:20px;text-align:center;border-radius:4px;background:#1F2F32;font-size:11px;font-weight:700">{x}</span>' for x in 'MS')
def hrow(name, kind, depth=0, h=38, chev=None, sel=False, extra='', a='', lane='', warn=False, note=''):
    io = '' if kind == 'out' else f'<span style="display:flex;gap:8px;color:#E3E8E5;margin-right:4px">{svg(ARM, 16)}<span style="color:#A4B5AE;display:flex">{svg(MON, 18)}</span></span>'
    ch = f'<span style="display:flex;width:14px">{svg(chev, 12, w=2)}</span>' if chev else ('' if kind == 'out' else '<span style="width:14px"></span>')
    av = f'<span style="padding:0 7px;height:20px;line-height:20px;border-radius:4px;background:#336A64;font-size:11px;font-weight:700">{a}</span>' if a else ''
    g = svg(WARN, 16, '#C7847C') if warn else svg(OUT if kind == 'out' else MIDI, 16, '#A4B5AE')
    rail = f'<span style="width:14px;height:100%;background:#1C2C2F;border-left:4px solid {TEAL};box-sizing:border-box"></span>' if depth else ''
    return f'<div style="display:flex;height:{h}px"><div style="width:320px;box-sizing:border-box;display:flex;align-items:center;gap:6px;padding-right:20px;background:{"#1F3B3A" if sel else "#172326"};border-bottom:1px solid #2B3B3D;{"box-shadow:inset 0 0 0 1.5px #78B5AA;" if sel else ""}">{rail}<span style="width:4px;height:100%;background:{TEAL};flex:none"></span>{ch}{g}<b style="white-space:nowrap">{name}</b><span style="flex:1;font-size:11px;color:#A4B5AE;white-space:nowrap">{note}</span>{av}{io}<span style="display:flex;gap:2px">{ms()}</span></div><div style="position:relative;width:{LANE}px;box-sizing:border-box;border-bottom:1px solid #243236;{grid}">{lane}</div></div>'
def part(x, w, t, frozen=False):
    notes = ''.join(f'<span style="position:absolute;left:{12 + i * 34}px;top:{20 + (i * 5) % 11}px;width:26px;height:2.5px;background:#E3E8E5"></span>' for i in range(w // 34 - 1))
    return f'<div style="position:absolute;left:{x}px;top:2px;bottom:2px;width:{w}px;border-radius:4px;background:{TEAL};overflow:hidden;{"opacity:.45;" if frozen else ""}"><span style="position:absolute;left:6px;top:2px;font-size:11px;font-weight:600">{t}</span>{notes}</div>'
auto = f'<div style="display:flex;height:60px"><div style="width:320px;box-sizing:border-box;background:#070D0F;border-left:4px solid {TEAL};margin-left:0;padding:8px 20px 8px 34px;display:flex;flex-direction:column;justify-content:space-between;font-size:12px"><div style="display:flex;justify-content:space-between"><span>Volume {svg(DOWN, 9)}</span><span style="background:#336A64;border-radius:3px;padding:1px 6px;font-weight:700;font-size:11px">R</span></div><div style="display:flex;justify-content:space-between;color:#A4B5AE;font-size:11px"><span>Tree</span><span>-6.2 dB</span></div></div><div style="width:{LANE}px;background:#0C1416"><svg aria-hidden="true" width="{LANE}" height="60" viewBox="0 0 {LANE} 60"><path d="M0 40L214 40L428 18L642 26L{LANE} 26L{LANE} 60L0 60Z" fill="{TEAL}" opacity=".22"></path><path d="M0 40L214 40L428 18L642 26L{LANE} 26" fill="none" stroke="{TEAL}" stroke-width="2"></path><g fill="#0C1416" stroke="#E3E8E5" stroke-width="1.5"><circle cx="214" cy="40" r="4"></circle><circle cx="428" cy="18" r="4"></circle><circle cx="642" cy="26" r="4"></circle></g></svg></div></div>'
P = part(107, 428, 'Theme A') + part(642, 200, 'Theme B')
openr = hrow('Strings', 'midi', chev=DOWN, sel=True, lane=P) + hrow('Close', 'out', 1) + hrow('Tree', 'out', 1, a='A 1') + auto + hrow('Ambient', 'out', 1) + hrow('Harp', 'midi', lane=part(214, 321, 'Arpeggio'))
closed = hrow('Strings', 'midi', chev=RIGHT, note='3 outputs', lane=P) + hrow('Harp', 'midi', lane=part(214, 321, 'Arpeggio'))
body = head('Arrangement', 'The outputs are rows under their instrument, opened and closed by its arrow. They hold no parts: they are there for automation, mute and solo. They move with the track and cannot leave it. This arrow is separate from the one in the mixer.') + f'''
<div style="display:flex;flex-direction:column;gap:8px"><div style="font-size:12px;color:#A4B5AE">Open, with a volume lane on Tree</div><div style="border-radius:6px;overflow:hidden">{openr}</div></div>
<div style="display:flex;flex-direction:column;gap:8px"><div style="font-size:12px;color:#A4B5AE">Closed. The name keeps the number of outputs beside it.</div><div style="border-radius:6px;overflow:hidden">{closed}</div></div>
<div style="display:flex;flex-direction:column;gap:8px"><div style="font-size:12px;color:#A4B5AE">An output the instrument no longer has</div><div style="border-radius:6px;overflow:hidden">{hrow('Ambient', 'out', 1, warn=True, note='No output 5')}</div></div>'''
page('Arrangement.dc.html', 'Output channels in the arrangement', W3, H3, body)

# =============================================================== 4 rack
W4, H4, GW, GH = 1240, 560, 1176, 380
def pin(x, y, c='#78B5AA'): return f'<span style="position:absolute;left:{x - 5}px;top:{y - 5}px;width:10px;height:10px;border-radius:5px;background:{c}"></span>'
def lab(x, y, t, right=False): return f'<span style="position:absolute;{"right" if right else "left"}:{x}px;top:{y - 8}px;font-size:11px;line-height:16px;color:#A4B5AE;white-space:nowrap">{t}</span>'
def cable(x1, y1, x2, y2, c='#78B5AA'):
    m = (x1 + x2) / 2; return f'<path d="M{x1} {y1}C{m} {y1} {m} {y2} {x2} {y2}" stroke="{c}"></path>'
NX, NY, NW = 300, 60, 250; OX = 1060
ys = [130, 160, 190, 220, 250, 280]; names = ['Main', 'Close', 'Tree', 'Outriggers', 'Ambient', 'Spot']
oy = [100, 160, 220, 280]
MO = 70
cab = cable(110, 160, NX, 130, '#C08A4E') + cable(NX + NW, 130, OX, 100) + cable(NX + NW, 160, OX, 160) + cable(NX + NW, 190, 740, 218) + cable(890, 218, OX, 220) + cable(NX + NW, 250, OX, 280)
node = f'<div style="position:absolute;left:{NX}px;top:{NY}px;width:{NW}px;height:245px;box-sizing:border-box;background:#1F2F32;border:1px solid #2B3B3D;border-radius:2px"><div style="height:32px;display:flex;align-items:center;gap:8px;padding:0 10px;border-bottom:1px solid #2B3B3D">{svg(POWER, 14, "#78B5AA")}<b style="flex:1">Kontakt 8</b><span style="font-size:11px;color:#A4B5AE">Instrument</span></div><span style="position:absolute;left:78px;top:118px;font-size:22px;font-weight:700;color:#A4B5AE">VST3</span></div>'
eq = f'<div style="position:absolute;left:740px;top:198px;width:150px;height:40px;box-sizing:border-box;background:#1F2F32;border:1px solid #2B3B3D;border-radius:2px;display:flex;align-items:center;gap:8px;padding:0 12px">{svg(POWER, 14, "#78B5AA")}<b style="flex:1">Tree EQ</b></div>'
pins = pin(110, 160, '#C08A4E') + lab(GW - 100, 160, 'MIDI', True) + pin(NX, 130, '#C08A4E') + lab(NX + 12, 130, 'MIDI') + ''.join(pin(NX + NW, y, '#78B5AA' if n in ('Main', 'Close', 'Tree', 'Ambient') else '#8C9994') + lab(GW - NX - NW + 12, y, n, True) for n, y in zip(names, ys)) + pin(OX, MO, '#C08A4E') + lab(OX + 14, MO, 'MIDI') + pin(740, 218) + pin(890, 218) + ''.join(pin(OX, y) + lab(OX + 14, y, n) for n, y in zip(('Audio (Strings)', 'Close', 'Tree', 'Ambient'), oy))
body = head('FX Racks', 'The instrument is placed in a rack by itself when you choose its first extra output. Rack Out gains one named input for each channel. Cables stay yours: here Tree passes through an EQ before reaching its channel. Outriggers and Spot have no channel, so they are silent.') + f'''
<div style="background:#172326;box-shadow:inset 0 0 0 1.5px #78B5AA;border-radius:4px;padding:2px;width:{GW}px;box-sizing:border-box"><div style="height:36px;display:flex;align-items:center;gap:12px;padding:0 14px">{svg(POWER, 16, "#78B5AA")}<span style="font-size:11px;color:#A4B5AE">PLUGIN</span><b>Kontakt 8 Rack</b></div>
<div style="position:relative;width:{GW - 4}px;height:{GH}px;overflow:hidden;background-color:#111C1F;background-image:radial-gradient(#243236 1px,transparent 1px);background-size:16px 16px"><svg aria-hidden="true" width="{GW}" height="{GH}" viewBox="0 0 {GW} {GH}" style="position:absolute;left:0;top:0"><path d="M110 0V{GH}M{OX} 0V{GH}" stroke="#2B3B3D"></path><g fill="none" stroke-width="2">{cab}</g></svg><span style="position:absolute;left:70px;top:14px;font-size:11px;color:#A4B5AE">IN</span><span style="position:absolute;left:{OX + 14}px;top:14px;font-size:11px;color:#A4B5AE">OUT</span>{node}{eq}{pins}</div></div>'''
page('Rack.dc.html', 'Rack Out with one input per channel', W4, H4, body)

# =============================================================== 5 menus, freeze, bounce
W5, H5 = 1240, 430
def item(t, k='', dim=False, bold=False, red=False): return f'<div style="height:24px;display:flex;align-items:center;padding:0 12px;color:{"#C7847C" if red else "#8A9A93" if dim else "#E3E8E5"};{"font-weight:700;" if bold else ""}"><span style="flex:1">{t}</span>{k}</div>'
line = '<div style="height:1px;background:#2B3B3D;margin:4px 0"></div>'
def menu(rows): return f'<div style="background:#172326;border:1px solid #3A4D50;border-radius:6px;padding:6px 0">{"".join(rows)}</div>'
def prog(n, st, p): return f'<div style="display:flex;align-items:center;gap:12px;height:26px"><span style="width:70px">{n}</span><span style="flex:1;height:6px;border-radius:3px;background:#1F2F32;overflow:hidden"><span style="display:block;height:6px;width:{p}%;background:#78B5AA"></span></span><span style="width:70px;text-align:right;font-size:11px;color:#A4B5AE">{st}</span></div>'
def button(t, main=False): return f'<button style="height:24px;border:0;border-radius:4px;padding:0 14px;background:{"#336A64" if main else "#1F2F32"};color:#E3E8E5;font:12px {FONT.replace(chr(39), "")}">{t}</button>'
def col(w, t, inner, c): return f'<div style="width:{w}px;display:flex;flex-direction:column;gap:12px"><h2 style="margin:0;font-size:15px">{t}</h2>{inner}<div style="font-size:12px;line-height:18px;color:#A4B5AE">{c}</div></div>'
body = head('Menus, freeze and bounce', 'The new commands also appear in Actions and Commands search, and take a keystroke of your choice.') + f'''
<div style="display:flex;gap:36px;align-items:flex-start">
{col(230, "Instrument slot and track menu", menu([item("Open Kontakt 8"), item("Replace..."), line, item("Instrument Outputs...", bold=True), item("Hide Output Channels", bold=True), line, item("Remove Instrument", red=True)]), "With a single output, Instrument Outputs is unavailable and its tooltip says why.")}
{col(230, "Output channel menu", menu([item("Rename..."), item("Track Colour..."), line, item("Instrument Outputs...", bold=True), item("Remove Output Channel", bold=True, red=True)]), "Removing a channel silences its output again. One undo brings back the channel and its settings.")}
{col(360, "Freezing the group", f'<div style="background:#172326;border:1px solid #2B3B3D;border-radius:6px;padding:14px;display:flex;flex-direction:column;gap:6px"><div style="font-size:11px;font-weight:700;color:#A4B5AE">FREEZE · RENDERING</div><b>Freezing Strings and 3 outputs</b>{prog("Strings", "62 %", 62)}{prog("Close", "62 %", 62)}{prog("Tree", "62 %", 62)}{prog("Ambient", "62 %", 62)}<div style="display:flex;justify-content:flex-end;margin-top:6px">{button("Cancel")}</div></div>', "All channels render in one pass, one file each. Cancel leaves the whole group live.")}
{col(248, "Bounce in Place", f'<div style="background:#172326;border:1.25px solid #48565A;border-radius:8px;box-shadow:0 10px 30px #0008;padding:14px;display:flex;flex-direction:column;gap:8px"><div style="display:flex;align-items:center;gap:8px">{svg(WARN, 16, "#C7847C")}<b>Strings has 3 outputs</b></div><div style="line-height:18px;color:#A4B5AE">Bounce would print only the main output. Render stems to keep every output.</div><div style="display:flex;justify-content:flex-end">{button("Render...", True)}</div></div>', "The refusal offers the right command instead.")}
</div>'''
page('Actions.dc.html', 'Menus, freeze and bounce', W5, H5, body)

boards = {'Main.dc.html': dict(x=0, y=0, w=W1, h=H1, title='1 · Choose the outputs', is_interactive=True), 'Mixer.dc.html': dict(x=W1 + 80, y=0, w=W2, h=H2, title='2 · Mixer'),
          'Arrangement.dc.html': dict(x=0, y=H1 + 120, w=W3, h=H3, title='3 · Arrangement'), 'Rack.dc.html': dict(x=W3 + 80, y=H1 + 120, w=W4, h=H4, title='4 · FX Racks'),
          'Actions.dc.html': dict(x=0, y=H1 + H3 + 240, w=W5, h=H5, title='5 · Menus, freeze and bounce')}
json.dump(dict(v=3, createdOnFiles=dict(v=1, at='2026-12-25T18:00:00Z'), title='Instrument output channels (D150)', launch=dict(view='canvas'), pages=[], boards=boards, order=list(boards), notes={}, designSystems=[]), open(here + '/canvas.json', 'w'), ensure_ascii=False)
