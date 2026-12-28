#!/usr/bin/env python3
"""Builds the D151 mockup boards (*.dc.html, canvas.json)."""
import json, os
here = os.path.dirname(os.path.abspath(__file__))
FONT = "-apple-system,'SF Pro Text',system-ui,sans-serif"
F2 = FONT.replace("'", '')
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
def page(file, title, w, h, body, js='class Component extends DCLogic { renderVals() { return {}; } }'):
    root = f'<div style="width:{w}px;height:{h}px;box-sizing:border-box;padding:32px;background:#101A1C;color:#E3E8E5;font-family:{FONT};font-size:13px;display:flex;flex-direction:column;gap:20px">'
    tail = '\n</x-dc>\n<script type="text/x-dc" data-dc-script data-props=\'{"$preview":{"width":%d,"height":%d}}\'>\n%s\n</script>\n</body>\n</html>\n' % (w, h, js)
    open(f'{here}/{file}', 'w', encoding='utf-8').write(HEAD % title + root + body + '</div>' + tail)
def head(t, c): return f'<div style="display:flex;flex-direction:column;gap:6px"><h1 style="margin:0;font-size:18px">{t}</h1><div style="font-size:12px;line-height:18px;color:#A4B5AE;max-width:900px">{c}</div></div>'
def note(t, w=''): return f'<div style="font-size:12px;line-height:18px;color:#A4B5AE;{w}">{t}</div>'

# ---- glyphs
def svg(p, px=16, col='currentColor', w=1.6): return f'<svg aria-hidden="true" width="{px}" height="{px}" viewBox="0 0 20 20" style="flex:none" fill="none" stroke="{col}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round">{p}</svg>'
FREEZE = '<path d="M10 2V18M3.1 6L16.9 14M16.9 6L3.1 14M7.8 3.4L10 5.4L12.2 3.4M7.8 16.6L10 14.6L12.2 16.6"></path>'
WARN = '<path d="M10 2.5L18.5 17.5H1.5ZM10 8V12.5M10 14.9V15.1"></path>'
POWER = '<path d="M10 2.5V9M6 5.2A6.5 6.5 0 1 0 14 5.2"></path>'
DOWN = '<path d="M3 7L10 14L17 7"></path>'; RIGHT = '<path d="M7 3L14 10L7 17"></path>'
SEARCH = '<circle cx="8.5" cy="8.5" r="5"></circle><path d="M12.5 12.5L17 17"></path>'
MIDI = '<rect x="2.1" y="3.6" width="15.8" height="12.8" rx="1.4"></rect><path d="M6.3 3.6h2.2v7.1h-2.2zM11.5 3.6h2.2v7.1h-2.2z" fill="currentColor" stroke="none"></path>'
FOLDER = '<path d="M2.5 5.5V15.5H17.5V7H9.5L7.8 4.5H2.5Z"></path>'
ARM = '<circle cx="10" cy="10" r="7.5"></circle><circle cx="10" cy="10" r="3"></circle>'
MON = '<path d="M2 7.5H5L10 3V17L5 12.5H2Z" fill="currentColor" stroke="none"></path><path d="M13 14L15.5 7L18 14M13.8 12H17.2"></path>'
RET = '<path d="M16 4V11H4M8 7L4 11L8 15"></path>'
TEAL, BLUE = '#2E7D6E', '#4A5FA8'

# ---- arrangement rows (snapshots/instrument-outputs-headers.png)
LANE = 700
GRID = 'background-color:#111C1F;background-image:repeating-linear-gradient(90deg,#3A4D50 0 1px,transparent 1px 100px)'
def lamp(x, on): 
    b, c = {'M': ('#882820', '#E3E8E5'), 'S': ('#D8B23C', '#101A1C')}[x] if on else ('#1F2F32', '#E3E8E5')
    return f'<span style="width:22px;height:20px;line-height:20px;text-align:center;border-radius:4px;background:{b};color:{c};font-size:11px;font-weight:700">{x}</span>'
def meter(level): 
    bars = ''.join(f'<span style="width:4px;height:{l}%;background:#78B5AA"></span>' for l in (level, max(level - 9, 0)))
    return f'<span style="position:absolute;right:2px;top:2px;bottom:2px;width:9px;background:#101A1C;display:flex;align-items:flex-end;gap:1px">{bars}</span>'
def part(x, w, t, col=TEAL, dim=False):
    n = ''.join(f'<span style="position:absolute;left:{12 + i * 32}px;top:{19 + (i * 5) % 11}px;width:24px;height:2.5px;background:#E3E8E5"></span>' for i in range(w // 32 - 1))
    return f'<div style="position:absolute;left:{x}px;top:2px;bottom:2px;width:{w}px;border-radius:4px;background:{col};overflow:hidden;{"opacity:.4;" if dim else ""}"><span style="position:absolute;left:6px;top:2px;font-size:11px;font-weight:600">{t}</span>{n}</div>'
def row(name, extra='', lane='', kind='midi', depth=0, sel=False, mute=False, solo=False, warn=False, chev=None, level=None, dim=False, col=TEAL, live=True, foot=False):
    rail = f'<span style="width:14px;height:100%;background:#1C2C2F;border-left:4px solid {BLUE};box-sizing:border-box;flex:none"></span>' if depth else ''
    ch = f'<span style="display:flex;width:14px;flex:none">{svg(chev, 12, w=2)}</span>' if chev else '<span style="width:14px;flex:none"></span>'
    g = svg(WARN, 16, '#C7847C') if warn else svg({'midi': MIDI, 'folder': FOLDER}[kind], 16, BLUE if kind == 'folder' else '#A4B5AE')
    io = '' if kind == 'folder' else f'<span style="display:flex;gap:8px;margin-right:4px;color:{"#E3E8E5" if live else "#74847D"}">{svg(ARM, 16)}<span style="color:{"#A4B5AE" if live else "#74847D"};display:flex">{svg(MON, 18)}</span></span>'
    ink = '#C7847C' if warn else '#A4B5AE'
    m = meter(level) if level is not None else ''
    return f'<div style="display:flex;height:38px"><div style="position:relative;width:380px;flex:none;box-sizing:border-box;display:flex;align-items:center;gap:6px;padding-right:20px;background:{"#1F3B3A" if sel else "#172326"};border-bottom:1px solid #2B3B3D;{"box-shadow:inset 0 0 0 1.5px #78B5AA;" if sel else ""}">{rail}<span style="width:4px;height:100%;background:{BLUE if kind == "folder" else col};flex:none"></span>{ch}{g}<b style="white-space:nowrap">{name}</b><span style="flex:1;font-size:11px;color:{ink};white-space:nowrap">{extra}</span>{io}<span style="display:flex;gap:2px">{lamp("M", mute)}{lamp("S", solo)}</span>{m}</div><div style="position:relative;width:{LANE}px;box-sizing:border-box;border-bottom:1px solid #243236;{GRID}">{lane}</div></div>'
def rows(*r): return f'<div style="border-radius:6px;overflow:hidden;width:{380 + LANE}px">{"".join(r)}</div>'
def sect(t, r): return f'<div style="display:flex;flex-direction:column;gap:8px">{note(t, "max-width:1000px")}{r}</div>'
def button(t, main=False, off=False, extra=''): return f'<button style="height:24px;min-width:96px;border:0;border-radius:4px;padding:0 14px;background:{"#336A64" if main else "#1F2F32"};color:#E3E8E5;font:12px {F2};display:flex;align-items:center;justify-content:center;gap:8px" {extra}>{t}{svg(RET, 13) if main else ""}</button>'

# =============================================================== 1 link
W1, H1 = 1180, 610
irow = f'''<sc-for list="{{{{ rows }}}}" as="r" hint-placeholder-count="5"><button onClick="{{{{ r.pick }}}}" aria-pressed="{{{{ r.on }}}}" style="height:28px;border:0;border-radius:4px;background:{{{{ r.bg }}}};padding:0 8px;display:flex;align-items:center;gap:10px;text-align:left;color:#E3E8E5;font:13px {F2}"><svg aria-hidden="true" width="14" height="14" viewBox="0 0 17 17" style="flex:none"><path d="M3 8.5l4 4 7-8" fill="none" stroke="{{{{ r.tick }}}}" stroke-width="2"></path></svg><span>{{{{ r.t }}}}</span><span style="flex:1;font-size:11px;color:#A4B5AE">{{{{ r.i }}}}</span><span style="font-size:11px;color:#A4B5AE">{{{{ r.k }}}}</span></button></sc-for>'''
crow = f'''<sc-for list="{{{{ chans }}}}" as="c" hint-placeholder-count="16"><button onClick="{{{{ c.pick }}}}" title="{{{{ c.tip }}}}" aria-label="{{{{ c.tip }}}}" aria-pressed="{{{{ c.on }}}}" style="position:relative;height:28px;border:0;border-radius:4px;background:{{{{ c.bg }}}};color:#E3E8E5;font:12px {F2};padding:0">{{{{ c.n }}}}<span style="position:absolute;left:50%;bottom:3px;margin-left:-6px;width:12px;height:2px;border-radius:1px;background:{{{{ c.dot }}}}"></span></button></sc-for>'''
live = f'<div style="display:flex;height:38px;width:560px"><div style="width:380px;flex:none;box-sizing:border-box;display:flex;align-items:center;gap:6px;padding-right:20px;background:#1F3B3A;box-shadow:inset 0 0 0 1.5px #78B5AA"><span style="width:4px;height:100%;background:{TEAL};flex:none"></span><span style="width:14px;flex:none"></span>{svg(MIDI, 16, "#A4B5AE")}<b>Violas</b><span style="flex:1;font-size:11px;color:#A4B5AE;white-space:nowrap">{{{{ link }}}}</span><span style="display:flex;gap:8px;margin-right:4px">{svg(ARM, 16)}<span style="color:#A4B5AE;display:flex">{svg(MON, 18)}</span></span><span style="display:flex;gap:2px">{lamp("M", 0)}{lamp("S", 0)}</span></div><div style="position:relative;width:180px;{GRID}">{part(0, 178, "Theme A")}</div></div>'
body = head('Link a track to an instrument', "Play Another Track's Instrument opens this callout from the instrument slot, the track menu or the command. Clef has already chosen the first free channel. Changing the channel later opens the same callout. Try it: pick an instrument and a channel, the track on the right follows.") + f'''
<div style="display:flex;gap:48px;align-items:flex-start">
<div style="width:420px;box-sizing:border-box;background:#172326;border:1.25px solid #48565A;border-radius:8px;box-shadow:0 10px 30px #0008;padding:14px;display:flex;flex-direction:column;gap:10px">
<div style="display:flex;align-items:baseline;gap:6px"><b>Play Another Track&#39;s Instrument</b><span style="font-size:11px;color:#A4B5AE">· Violas</span></div>
<div style="position:relative"><span style="position:absolute;left:8px;top:7px;color:#A4B5AE">{svg(SEARCH, 14)}</span><input aria-label="Find instrument" placeholder="Find instrument" value="{{{{ q }}}}" onInput="{{{{ setQ }}}}" style="width:100%;height:28px;box-sizing:border-box;border:1px solid #3A4D50;border-radius:4px;background:#1F2F32;color:#E3E8E5;padding:0 10px 0 28px;font:13px {F2}"></div>
<div style="display:flex;flex-direction:column;gap:2px;height:174px"><div style="display:flex;padding:2px 8px 4px;font-size:11px;font-weight:700;color:#A4B5AE"><span style="flex:1">INSTRUMENT</span><span>PLAYED BY</span></div>{irow}<sc-if value="{{{{ none }}}}" hint-placeholder-val="{{{{ false }}}}"><div style="padding:8px;color:#A4B5AE">No instrument matches this search.</div></sc-if></div>
<div style="padding:2px 8px 0;font-size:11px;font-weight:700;color:#A4B5AE">MIDI CHANNEL</div>
<div style="display:grid;grid-template-columns:repeat(8,minmax(0,1fr));gap:4px">{crow}</div>
<div style="min-height:32px;font-size:11px;line-height:16px;color:#A4B5AE">{{{{ hint }}}}</div>
<div style="display:flex;justify-content:flex-end;gap:8px">{button("Cancel")}{button("Link", True)}</div>
</div>
<div style="display:flex;flex-direction:column;gap:16px;width:560px">
{note("The track once linked")}
<div style="border-radius:6px;overflow:hidden">{live}</div>
{note("The instrument and channel stand beside the name. The track has no level meter, because it has no sound of its own.")}
{note("A small line under a number marks a channel that is already played. You can still choose it: the notes and controllers add up.")}
{note("In a rack with several instruments each one is listed. Tracks that are linked themselves are not in the list.")}
</div></div>'''
js = r'''const I=[['Strings','Kontakt 8',{1:'Violins I',2:'Violins II',4:'Cellos'}],['Woodwinds','Kontakt 8',{1:'Woodwinds'}],['Brass','Falcon',{}],['Percussion','VProm3, in a rack',{1:'Percussion'}],['Percussion','Kontakt 8, in a rack',{1:'Percussion',10:'Taiko'}]];
const free=(i)=>{for(let c=1;c<=16;c++) if(!I[i][2][c]) return c; return 1;};
class Component extends DCLogic {
  state={q:'',i:0,c:3};
  renderVals(){
    const s=this.state,q=s.q.trim().toLowerCase(),used=I[s.i][2];
    const rows=I.map((x,i)=>({t:x[0],i:x[1],k:Object.keys(x[2]).length?Object.keys(x[2]).length+(Object.keys(x[2]).length===1?' track':' tracks'):'',on:i===s.i,bg:i===s.i?'#1F2F32':'transparent',tick:i===s.i?'#78B5AA':'none',pick:()=>this.setState({i,c:free(i)})})).filter((r)=>(r.t+' '+r.i).toLowerCase().includes(q));
    const chans=Array.from({length:16},(_,k)=>{const n=k+1,on=n===s.c;return {n,on,bg:on?'#336A64':'#1F2F32',dot:used[n]?'#A4B5AE':'transparent',tip:'Channel '+n+(used[n]?', played by '+used[n]:', free'),pick:()=>this.setState({c:n})};});
    return {q:s.q,setQ:(e)=>this.setState({q:e.target.value}),rows,none:!rows.length,chans,link:I[s.i][0]+' · Ch '+s.c,
      hint:used[s.c]?'Channel '+s.c+' is also played by '+used[s.c]+'. Their notes and controllers add up.':'Channel '+s.c+' is free. Use the same channel inside '+I[s.i][1].split(',')[0]+'.'};
  }
}'''
page('Main.dc.html', 'Link a track to an instrument', W1, H1, body, js)

# =============================================================== 2 arrangement
W2, H2 = 1160, 780
A = rows(row('Strings', '3 outputs', chev=RIGHT, level=62),
         row('Violins', '', '', 'folder', chev=DOWN),
         row('Violins I', 'Strings · Ch 1', part(0, 400, 'Theme A') + part(400, 200, 'Theme B'), depth=1),
         row('Violins II', 'Strings · Ch 2', part(100, 300, 'Theme A'), depth=1),
         row('Violas', 'Strings · Ch 3', part(0, 400, 'Pads'), sel=True),
         row('Cellos', 'Strings · Ch 4', part(200, 400, 'Theme B')))
B = rows(row('Strings', '3 outputs', chev=RIGHT, level=0, mute=True),
         row('Violas', 'Strings muted', part(0, 400, 'Pads', dim=True)))
C = rows(row('Strings', '3 outputs', chev=RIGHT, level=44),
         row('Violas', 'Strings · Ch 3', part(0, 400, 'Pads'), solo=True),
         row('Cellos', 'Strings · Ch 4', part(200, 400, 'Theme B', dim=True)))
D = rows(row('Violas', 'No instrument · Ch 3', part(0, 400, 'Pads', dim=True), warn=True))
body = head('Arrangement', 'Linked tracks are ordinary MIDI tracks: they can stand anywhere and go into any folder. The sound, and the meter, stay on Strings and its outputs. They do not appear in the mixer.') + sect('Two linked tracks in a folder, two outside it', A) + sect('Strings is muted, so everything that plays it is silent. The M of Violas stays off: it is not muted itself.', B) + sect('Violas is soloed. Strings still sounds, but only with the notes of Violas.', C) + sect('The instrument was deleted. The track keeps its notes and waits for another one. The tooltip says: "Strings no longer exists. Choose another instrument."', D)
page('Arrangement.dc.html', 'Linked tracks in the arrangement', W2, H2, body)

# =============================================================== 3 channel strip (snapshots/disable-strip.png)
W3, H3 = 1180, 985
def slot(t, on=False, ink=None, edge=''): return f'<span style="height:20px;flex:none;border-radius:4px;background:{"#336A64" if on else "#1F2F32"};color:{ink or "#E3E8E5"};font-size:11px;display:flex;align-items:center;justify-content:center;gap:5px;white-space:nowrap;{edge}">{t}</span>'
OFF = 'background:#172326;box-shadow:inset 0 0 0 1px #2B3B3D;'
SC = ((6, 0), (0, 26), (-6, 44), (-12, 62), (-24, 92), (-36, 116), (-48, 134))
def fader(level):
    t = ''.join(f'<span style="position:absolute;left:36px;width:18px;text-align:right;top:{y}px;font-size:11px;line-height:12px;color:#A4B5AE">{v}</span>' for v, y in SC)
    b = ''.join(f'<span style="position:absolute;left:{x}px;bottom:1px;width:5px;height:{h}px;background:#78B5AA"></span>' for x, h in ((1, level), (7, max(level - 8, 0))))
    return f'<div style="position:relative;height:170px;flex:none"><span style="position:absolute;left:18px;top:0;bottom:0;width:5px;border-radius:3px;background:#1F2F32"></span><span style="position:absolute;left:9px;top:14px;width:22px;height:38px;border-radius:4px;background:#336A64"><span style="position:absolute;left:3px;right:3px;top:18px;height:1.5px;background:#E3E8E5"></span></span>{t}<span style="position:absolute;right:6px;top:0;bottom:0;width:13px;background:#101A1C;box-shadow:inset 0 0 0 1px #2B3B3D">{b}</span></div>'
def knob(t): return f'<span style="font-size:11px;color:#A4B5AE;text-align:center"><span style="display:block;width:26px;height:26px;box-sizing:border-box;border-radius:13px;background:#1F2F32;border:1px solid #2B3B3D;margin:0 auto 4px;padding-left:11px"><span style="display:block;width:2px;height:10px;background:#E3E8E5;margin-top:3px"></span></span>{t}</span>'
def field(c, v): return f'<div style="display:flex;align-items:center;height:22px"><span style="width:62px;font-size:11px;color:#A4B5AE">{c}</span>{v}</div>'
def namebox(t, col=TEAL): return f'<b style="height:20px;box-sizing:border-box;border:1px solid {col};background:{col}66;border-radius:4px;display:flex;align-items:center;justify-content:center;font-size:12px;flex:none">{t}</b>'
def drawer(state):
    miss, frozen = state == 'missing', state == 'frozen'
    fz = f'<span style="width:20px;height:20px;border-radius:4px;display:flex;align-items:center;justify-content:center;background:{"#78B5AA" if frozen else "#1F2F32"};color:{"#101A1C" if frozen else "#74847D" if miss else "#E3E8E5"}">{svg(FREEZE, 13)}</span>'
    top = f'<div style="padding:8px;display:flex;flex-direction:column;gap:4px;height:196px;box-sizing:border-box"><div style="display:flex;align-items:center;gap:8px;height:22px"><b style="flex:1;font-size:13px">Violas</b><span style="color:{"#74847D" if frozen else "#E3E8E5"};display:flex;gap:8px">{svg(ARM, 16)}{svg(MON, 17)}</span>{fz}</div><div style="font-size:11px;color:#A4B5AE;height:16px">TRACK</div>{field("Record", f"<span style=flex:1>{slot(chr(71) + "lobal (Merge) " + svg(DOWN, 10))}</span>")}{field("Transpose", "<span style=font-size:12px>Follow, on</span>")}{field("Delay", f"<span style=width:76px>{slot("0.00 ms")}</span><span style=color:#A4B5AE;margin-left:12px;letter-spacing:8px>−+</span>")}{field("Lanes", "<span style=font-size:12px>none</span>")}</div>'
    if miss: ins = slot('No instrument', ink='#C7847C')
    elif frozen: ins = slot('Strings · frozen', ink='#8A9A93', edge=OFF)
    else: ins = slot('Strings', True)
    ch = slot('Channel 3 ' + svg(DOWN, 10), ink='#8A9A93' if frozen else None, edge=OFF if frozen else '')
    left = f'<div style="width:98px;box-sizing:border-box;padding:8px 5px;background:#172326;display:flex;flex-direction:column;gap:12px">{slot("MIDI: Any", ink="#8A9A93" if frozen else None, edge=OFF if frozen else "")}<div style="display:flex;flex-direction:column;gap:4px;margin-top:62px">{ins}{ch}</div><span style="flex:1"></span><div style="display:flex;gap:2px"><span style="flex:1">{slot("<b>M</b>")}</span><span style="flex:1">{slot("<b>S</b>")}</span></div>{namebox("Violas")}</div>'
    if miss: right = '<div style="width:98px;background:#172326"></div>'
    else: right = f'<div style="width:98px;box-sizing:border-box;padding:8px 5px;background:#172326;display:flex;flex-direction:column;gap:12px">{slot("MIDI: None")}<div style="height:50px;display:flex;justify-content:center">{knob("0.0 dB")}</div><div style="display:flex;flex-direction:column;gap:4px">{slot("Kontakt 8 Rack" if not frozen else "Rack · frozen", not frozen, "#8A9A93" if frozen else None, OFF if frozen else "")}{slot("EQ", True)}{slot("+")}</div>{slot("Hall · -12 dB")}{slot("Read " + svg(DOWN, 10))}<div style="display:flex;justify-content:space-around">{knob("C")}{knob("100%")}</div>{fader(96)}<div style="text-align:center;font-size:12px;font-weight:600">0.0 dB</div><div style="display:flex;gap:2px"><span style="flex:1">{slot("<b>M</b>")}</span><span style="flex:1">{slot("<b>S</b>")}</span></div>{slot("Master")}{namebox("Strings")}</div>'
    return f'<div style="width:208px;background:#172326;border-radius:6px;overflow:hidden">{top}<div style="display:flex;gap:4px;background:#101A1C;height:610px;padding:0 4px">{left}{right}</div></div>'
def dcol(st, t, c): return f'<div style="width:280px;display:flex;flex-direction:column;gap:12px"><h2 style="margin:0;font-size:15px">{t}</h2>{drawer(st)}</div>' if not c else f'<div style="width:320px;display:flex;gap:16px"><div style="display:flex;flex-direction:column;gap:12px"><h2 style="margin:0;font-size:15px;white-space:nowrap">{t}</h2>{drawer(st)}</div></div>'
cols = ''.join(f'<div style="display:flex;flex-direction:column;gap:12px;width:208px"><h2 style="margin:0;font-size:14px">{t}</h2>{drawer(s)}</div>' for s, t in (('live', 'Linked'), ('missing', 'Without its instrument'), ('frozen', 'Frozen with its instrument')))
body = head('Channel strip', 'The strip of a linked track holds only what concerns MIDI: input, instrument, channel, mute and solo. Beside it, where a track normally shows the channel it feeds, stands the instrument track, so its fader, effects and sends are at hand.') + f'''
<div style="display:flex;gap:48px">{cols}<div style="flex:1;display:flex;flex-direction:column;gap:16px;padding-top:30px">
{note("Click the instrument slot to open the window of Kontakt. Its menu chooses another instrument or unlinks the track.")}
{note("Click the channel to change it, in the same callout used to link the track.")}
{note("Effects, sends, fader and pan of the track are kept while it is linked, and come back when you unlink it.")}
{note("Freeze acts on the whole instrument: Strings, its outputs and every linked track, from any of them.")}
</div></div>'''
page('Strip.dc.html', 'Channel strip of a linked track', W3, H3, body)

# =============================================================== 4 rack
W4, H4, GW, GH = 1240, 560, 1176, 330
MID, ACC = '#C08A4E', '#78B5AA'
def pin(x, y, c=MID): return f'<span style="position:absolute;left:{x - 5}px;top:{y - 5}px;width:10px;height:10px;border-radius:5px;background:{c}"></span>'
def lab(x, y, t, right=False, c='#A4B5AE'): return f'<span style="position:absolute;{"right" if right else "left"}:{x}px;top:{y - 8}px;font-size:11px;line-height:16px;color:{c};white-space:nowrap">{t}</span>'
def cable(x1, y1, x2, y2):
    m = (x1 + x2) / 2; return f'<path d="M{x1} {y1}C{m} {y1} {m} {y2} {x2} {y2}" stroke="{MID}"></path>'
SX, SW, IX, IW, OX = 270, 300, 720, 230, 1060
ys = [128, 158, 188, 218]
def box(x, y, w, h, t, sub, inner=''): return f'<div style="position:absolute;left:{x}px;top:{y}px;width:{w}px;height:{h}px;box-sizing:border-box;background:#1F2F32;border:1px solid #2B3B3D;border-radius:2px"><div style="height:32px;display:flex;align-items:center;gap:8px;padding:0 10px;border-bottom:1px solid #2B3B3D">{svg(POWER, 14, ACC)}<b style="flex:1;white-space:nowrap">{t}</b><span style="font-size:11px;color:#A4B5AE">{sub}</span></div>{inner}</div>'
arts = [('Legato', 'C0'), ('Staccato', 'C#0'), ('Pizzicato', 'D0'), ('Tremolo', 'D#0, CH16')]
inner = ''.join(f'<span style="position:absolute;left:78px;top:{y - 60 - 8}px;font-size:12px;line-height:16px">{n}</span><span style="position:absolute;left:152px;top:{y - 60 - 8}px;font-size:11px;line-height:16px;color:#A4B5AE">{k}</span>' for (n, k), y in zip(arts, ys))
cab = cable(110, 173, SX, 173) + ''.join(cable(SX + SW, y, IX, 173) for y in ys)
pins = pin(110, 173) + lab(GW - 100, 173, 'MIDI · Ch 3', True) + pin(SX, 173) + lab(SX + 12, 173, 'MIDI') + ''.join(pin(SX + SW, y) for y in ys) + pin(IX, 173) + lab(IX + 12, 173, 'MIDI')
inst = box(IX, 110, IW, 126, 'Strings', 'Linked', f'<span style="position:absolute;left:64px;top:50px;display:flex;flex-direction:column;gap:8px"><span style="line-height:20px">Kontakt 8</span><button style="height:22px;border:0;border-radius:4px;padding:0 12px;background:#172326;color:#E3E8E5;font:12px {F2}">Open</button></span>')
body = head('FX Racks', 'A linked track keeps its own MIDI nodes and its own Articulation Split. The last node is the instrument of the other track: its notes go straight there, without passing through the articulations of Strings. The channel is given at the entrance, so a keyswitch with CH16 still leaves on channel 16.') + f'''
<div style="display:flex;gap:8px;width:{GW}px"><div style="background:#172326;box-shadow:inset 0 0 0 1.5px #78B5AA;border-radius:4px;padding:2px;width:{GW}px;box-sizing:border-box"><div style="height:36px;display:flex;align-items:center;gap:12px;padding:0 14px">{svg(POWER, 16, ACC)}<span style="font-size:11px;color:#A4B5AE">PLUGIN</span><b>Violas Rack</b></div>
<div style="position:relative;width:{GW - 4}px;height:{GH}px;overflow:hidden;background-color:#111C1F;background-image:radial-gradient(#243236 1px,transparent 1px);background-size:16px 16px"><svg aria-hidden="true" width="{GW}" height="{GH}" viewBox="0 0 {GW} {GH}" style="position:absolute;left:0;top:0"><path d="M110 0V{GH}M{OX} 0V{GH}" stroke="#2B3B3D"></path><g fill="none" stroke-width="2">{cab}</g></svg><span style="position:absolute;left:70px;top:14px;font-size:11px;color:#A4B5AE">IN</span><span style="position:absolute;left:{OX + 14}px;top:14px;font-size:11px;color:#A4B5AE">OUT</span>{lab(OX + 14, 173, 'No sound here', c='#8A9A93')}{box(SX, 60, SW, 186, 'Articulation Split', '', inner)}{inst}{pins}</div></div></div>
{note("The Violas track had two inserts. They are kept but not shown here while it is linked, and return when you unlink it.")}'''
page('Rack.dc.html', 'Rack of a linked track', W4, H4, body)

# =============================================================== 5 create, menus, freeze, bounce
W5, H5 = 1240, 730
def item(t, k='', bold=False, red=False, dim=False): return f'<div style="height:24px;display:flex;align-items:center;padding:0 12px;white-space:nowrap;color:{"#C7847C" if red else "#8A9A93" if dim else "#E3E8E5"};{"font-weight:700;" if bold else ""}"><span style="flex:1">{t}</span>{k}</div>'
line = '<div style="height:1px;background:#2B3B3D;margin:4px 0"></div>'
def menu(r): return f'<div style="background:#172326;border:1px solid #3A4D50;border-radius:6px;padding:6px 0">{"".join(r)}</div>'
def prog(n, st, p): return f'<div style="display:flex;align-items:center;gap:12px;height:24px"><span style="width:70px">{n}</span><span style="flex:1;height:6px;border-radius:3px;background:#1F2F32;overflow:hidden"><span style="display:block;height:6px;width:{p}%;background:#78B5AA"></span></span><span style="width:40px;text-align:right;font-size:11px;color:#A4B5AE">{st}</span></div>'
def col(w, t, inner, c): return f'<div style="width:{w}px;display:flex;flex-direction:column;gap:12px"><h2 style="margin:0;font-size:15px">{t}</h2>{inner}{note(c)}</div>'
step = f'<button aria-label="One fewer" style="width:24px;height:24px;border:0;border-radius:4px;background:#1F2F32;color:#E3E8E5;font:14px {F2}">−</button><input aria-label="Number of tracks" value="4" style="width:56px;height:24px;box-sizing:border-box;border:1px solid #78B5AA;border-radius:4px;background:#1F2F32;color:#E3E8E5;text-align:center;font:13px {F2}"><button aria-label="One more" style="width:24px;height:24px;border:0;border-radius:4px;background:#1F2F32;color:#E3E8E5;font:14px {F2}">+</button>'
dialog = f'<div style="background:#172326;border:1px solid #2B3B3D;border-radius:6px;padding:16px;display:flex;flex-direction:column;gap:12px"><div style="display:flex;flex-direction:column;gap:8px"><b>Add linked MIDI tracks</b><div style="font-size:12px;line-height:18px;color:#A4B5AE">New MIDI tracks that play Kontakt 8 on Strings.</div></div><div style="display:flex;flex-direction:column;gap:6px"><span style="font-size:11px;color:#A4B5AE">TRACKS</span><div style="display:flex;align-items:center;gap:4px">{step}<span style="margin-left:12px;font-size:12px;color:#A4B5AE">Channels 5 to 8. 12 channels are free.</span></div></div><div style="display:flex;justify-content:flex-end;gap:8px;margin-top:8px">{button("Cancel")}{button("Add 4 tracks", True)}</div></div>'
made = f'<div style="border-radius:6px;overflow:hidden">{"".join(f"""<div style="height:28px;display:flex;align-items:center;gap:8px;background:#172326;border-bottom:1px solid #2B3B3D"><span style="width:4px;height:100%;background:{TEAL}"></span>{svg(MIDI, 14, "#A4B5AE")}<b>Strings Ch {n}</b><span style="font-size:11px;color:#A4B5AE">Strings · Ch {n}</span></div>""" for n in (5, 6, 7, 8))}</div>'
frz = f'<div style="background:#172326;border:1px solid #2B3B3D;border-radius:6px;padding:14px;display:flex;flex-direction:column;gap:6px"><div style="font-size:11px;font-weight:700;color:#A4B5AE">FREEZE · RENDERING</div><b>Freezing Strings, 3 outputs and 4 linked tracks</b>{prog("Strings", "62 %", 62)}{prog("Close", "62 %", 62)}{prog("Tree", "62 %", 62)}{prog("Ambient", "62 %", 62)}<div style="display:flex;justify-content:flex-end;margin-top:6px">{button("Cancel")}</div></div>'
bnc = f'<div style="background:#172326;border:1.25px solid #48565A;border-radius:8px;box-shadow:0 10px 30px #0008;padding:14px;display:flex;flex-direction:column;gap:8px"><div style="display:flex;align-items:center;gap:8px">{svg(WARN, 16, "#C7847C")}<b>Violas plays the instrument of Strings</b></div><div style="line-height:18px;color:#A4B5AE">Its sound comes out of Strings. To print Violas alone, mute the other tracks that play Strings, then render its stems.</div><div style="display:flex;justify-content:flex-end">{button("Render...", True)}</div></div>'
body = head('Creating tracks, menus, freeze and bounce', 'The new commands also appear in Actions and Commands search, and take a keystroke of your choice.') + f'''
<div style="display:flex;gap:40px;align-items:flex-start">
{col(420, "From the instrument track", dialog + made, "The tracks are created below Strings and its outputs, one free channel each. One undo removes them all.")}
{col(320, "Freezing", frz, "Linked tracks produce no file. They are locked while the instrument is frozen, like any frozen track.")}
{col(356, "Bounce in Place on a linked track", bnc, "Audio parts are refused in the same way: a linked track has nowhere to play them.")}
</div>
<div style="display:flex;gap:40px;align-items:flex-start">
{col(290, "Slot of an ordinary MIDI track", menu([item("Discover plugins..."), item("Open instrument editor", dim=True), line, item("Play Another Track&#39;s Instrument...", bold=True)]), "The list of plugins follows, as today.")}
{col(290, "Slot of a linked track", menu([item("Open instrument editor"), line, item("Play Another Track&#39;s Instrument...", bold=True), item("Set Linked MIDI Channel...", bold=True), item("Unlink Instrument", bold=True, red=True)]), "The editor is the window of the instrument it plays.")}
{col(290, "Slot of the instrument track", menu([item("Open instrument rack"), item("Instrument Outputs..."), item("Hide Output Channels"), line, item("Add Linked MIDI Tracks...", bold=True)]), "The same entries are in the track menu.")}
</div>'''
page('Actions.dc.html', 'Creating tracks, menus, freeze and bounce', W5, H5, body)

boards = {'Main.dc.html': dict(x=0, y=0, w=W1, h=H1, title='1 · Link a track', is_interactive=True), 'Arrangement.dc.html': dict(x=W1 + 80, y=0, w=W2, h=H2, title='2 · Arrangement'),
          'Strip.dc.html': dict(x=0, y=H2 + 120, w=W3, h=H3, title='3 · Channel strip'), 'Rack.dc.html': dict(x=W3 + 80, y=H2 + 120, w=W4, h=H4, title='4 · FX Racks'),
          'Actions.dc.html': dict(x=0, y=H2 + H3 + 240, w=W5, h=H5, title='5 · Creating, menus, freeze and bounce')}
json.dump(dict(v=3, createdOnFiles=dict(v=1, at='2026-12-26T18:00:00Z'), title='Linked MIDI tracks (D151)', launch=dict(view='canvas'), pages=[], boards=boards, order=list(boards), notes={}, designSystems=[]), open(here + '/canvas.json', 'w'), ensure_ascii=False)
