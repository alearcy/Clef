#!/usr/bin/env python3
"""Writes the kit's track icon table (D149) from icons.json and the names below.

Each name line is: id | names of one | names of several | flags. Names are lower case, words separated by single spaces,
names separated by commas. They serve both the picker's search and "Icon from name". An instrument whose usual name is
already plural (timpani, bongos) keeps it under "names of one". Flags: g = a general word, which gives way to an
instrument in the same name; n = searched only, never recognised in a track's name."""
import json, os
here = os.path.dirname(os.path.abspath(__file__))
icons = json.load(open(here + '/icons.json'))
WORDS = '''
violin | violin, violino, vln, vl, vn, fiddle | violins, violini, vlns, vlni, vns
viola | viola, vla, va | violas, viole, vlas, vle
cello | cello, violoncello, vc, vcl, vlc | cellos, celli, violoncelli, violoncellos, vcs, vcls
doubleBass | double bass, contrabass, contrabbasso, upright bass, acoustic bass, string bass, bass, basso, cb, db | double basses, contrabasses, contrabbassi, string basses, basses, bassi, cbs, dbs
harp | harp, arpa, hp | harps, arpe
strings | strings, string section, string ensemble, string orchestra, string quartet, archi, quartetto d archi, orchestra d archi, str | | g
piccolo | piccolo, piccolo flute, ottavino, picc | piccolos, piccolo flutes, ottavini
flute | flute, flauto, fl, alto flute, bass flute, flauto contralto, flauto in sol, flauto basso, flauto traverso | flutes, flauti, fls, alto flutes, bass flutes, flauti contralti, flauti bassi
recorder | recorder, flauto dolce | recorders, flauti dolci
oboe | oboe, ob, oboe d amore | oboes, oboi, obs
englishHorn | english horn, cor anglais, corno inglese, cor ingl, cor ang, eng horn, eng hn, e hn, eh | english horns, corni inglesi, cors anglais
clarinet | clarinet, clarinetto, cl, clar, clarinetto piccolo | clarinets, clarinetti, cls
bassClarinet | bass clarinet, clarinetto basso, bass cl, cl basso, b cl, bcl, contrabass clarinet, clarinetto contrabbasso | bass clarinets, clarinetti bassi
bassoon | bassoon, fagotto, fg, fag, bsn, bn | bassoons, fagotti, bsns, bns
contrabassoon | contrabassoon, double bassoon, controfagotto, cfg, c fg, c fag, cbsn, c bn, cbn | contrabassoons, controfagotti
saxophone | saxophone, sax, sassofono, alto sax, tenor sax, baritone sax, soprano sax, bass sax, sax alto, sax tenore, sax baritono, sax soprano, alto saxophone, tenor saxophone, baritone saxophone, soprano saxophone | saxophones, saxes, sassofoni
horn | french horn, horn, corno, hn, hrn, cor, f horn | french horns, horns, corni, hns, hrns
trumpet | trumpet, tromba, tpt, trp, piccolo trumpet, bass trumpet, tromba bassa, cornet, cornetta | trumpets, trombe, tpts, trps, cornets, cornette
flugelhorn | flugelhorn, flicorno, flicorno soprano, flg, flhn | flugelhorns, flicorni
trombone | trombone, tbn, trb, trbn, tenor trombone, trombone tenore | trombones, tromboni, tbns, trbs, tenor trombones, tromboni tenori
bassTrombone | bass trombone, trombone basso, bass tbn, b tbn, btbn, tbn basso, contrabass trombone, trombone contrabbasso | bass trombones, tromboni bassi
euphonium | euphonium, eufonio, baritone horn, flicorno baritono, euph | euphoniums, eufoni
tuba | tuba, bass tuba, contrabass tuba, bassotuba, basso tuba, tba, cimbasso | tubas, tube, bassi tuba, tbas
timpani | timpani, timpano, timp, kettledrum, kettledrums |
snare | snare, snare drum, rullante, side drum, field drum, military drum, tamburo militare, tamburo rullante, tamburo | snares, snare drums, side drums, field drums, rullanti, tamburi militari, tamburi
bassDrum | bass drum, grancassa, gran cassa, cassa, kick, kick drum, gc | bass drums, kicks, casse
toms | toms, tom, tom tom, tom toms, tamtoms |
cymbals | cymbals, cymbal, piatti, piatto, suspended cymbal, piatto sospeso, crash, ride, hi hat, hihat, hat, hats, hi hats, cymb |
gong | gong, tam tam, tamtam, tam | gongs, tam tams
triangle | triangle, triangolo, trgl | triangles, triangoli
tambourine | tambourine, tamburello, tamb | tambourines, tamburelli
xylophone | xylophone, xilofono, silofono, xyl | xylophones, xilofoni
marimba | marimba, mar | marimbas, marimbe
vibraphone | vibraphone, vibrafono, vibes, vib, vibra | vibraphones, vibrafoni
glockenspiel | glockenspiel, glock, campanelli, orchestra bells, crotales, crotali, music box, carillon | glockenspiels
tubularBells | tubular bells, tubular bell, chimes, campane tubolari, campane, campana, bells, tub bells |
woodblock | woodblock, wood block, temple block, blocco di legno, legnetti, claves | woodblocks, wood blocks, temple blocks
castanets | castanets, castanet, nacchere, nacchera |
cowbell | cowbell, cow bell, campanaccio, agogo | cowbells, cow bells, campanacci
shaker | maracas, maraca, shaker, egg shaker, cabasa | shakers
handClap | hand claps, hand clap, handclap, handclaps, clap, claps, battimani, battito di mani |
drumKit | drum kit, drumkit, drum set, drums, drum, batteria, percussion kit, kit | batterie, drum kits
congas | congas, conga |
bongos | bongos, bongo, bonghi |
mallets | percussion, percussion section, percussion ensemble, percussioni, perc, mallets, bacchette | | g
grandPiano | grand piano, piano, pianoforte, concert grand, pianoforte a coda, pno, pf, prepared piano, pianoforte preparato | grand pianos, pianos, pianoforti
uprightPiano | upright piano, upright, pianoforte verticale, piano verticale, felt piano, honky tonk | upright pianos, pianoforti verticali
electricPiano | electric piano, piano elettrico, rhodes, wurlitzer, wurli, e piano, ep, clavinet | electric pianos, piani elettrici
harpsichord | harpsichord, clavicembalo, cembalo, hpsd, spinet, spinetta | harpsichords, clavicembali, cembali
celesta | celesta, celeste, cel | celestas
pipeOrgan | pipe organ, church organ, organ, organo, organo a canne, organo da chiesa, org | pipe organs, organs, organi
hammondOrgan | drawbar organ, hammond, hammond organ, organo hammond, organo elettrico, b3 | hammonds
classicalGuitar | classical guitar, nylon guitar, nylon string guitar, spanish guitar, chitarra classica, chitarra nylon | classical guitars, nylon guitars, chitarre classiche
acousticGuitar | acoustic guitar, steel guitar, steel string guitar, twelve string guitar, chitarra acustica, guitar, chitarra, gtr, gt, ac gtr | acoustic guitars, chitarre acustiche, guitars, chitarre, gtrs
electricGuitar | electric guitar, chitarra elettrica, e guitar, el gtr, e gtr, distorted guitar, clean guitar, lead guitar, rhythm guitar, chitarra distorta | electric guitars, chitarre elettriche, distorted guitars
bassGuitar | bass guitar, electric bass, basso elettrico, e bass, el bass, fretless bass, basso fretless, slap bass | bass guitars, electric basses, bassi elettrici
mandolin | mandolin, mandolino, mandola | mandolins, mandolini
banjo | banjo | banjos
ukulele | ukulele, uke | ukuleles
analogSynth | analogue synth, analog synth, synth analogico, sintetizzatore analogico, analogue, analog, analogico, moog, minimoog, prophet, juno, jupiter | analogue synths, analog synths, synth analogici, sintetizzatori analogici
modularSynth | modular synth, modular, modulare, synth modulare, sintetizzatore modulare, eurorack, buchla | modular synths, sintetizzatori modulari
synth | keyboard synth, synth, synthesizer, synthesiser, sintetizzatore, keyboard, tastiera, keys | synths, synthesizers, synthesisers, sintetizzatori, keyboards, tastiere | g
synthLead | synth lead, lead synth, lead | synth leads, leads | g
synthBass | synth bass, bass synth, basso synth, sub bass, sub | synth basses
synthPad | synth pad, pad, synth strings, string synth, tappeto | synth pads, pads, tappeti | g
arpeggio | arpeggio, arpeggiator, arp, arpeggiatore | arpeggios, arpeggiators, arps, arpeggi | g
sampler | sampler, campionatore, sample | samplers, campionatori, samples | g
drumMachine | drum machine, batteria elettronica, electronic drums, drum computer, beat, beats, 808, 909 | drum machines, batterie elettroniche
stepSequencer | sequencer, step sequencer, sequence, sequenza, seq | sequencers, step sequencers, sequences, sequenze | g
voice | voice, voce, vocal, vox, solo voice, singer, cantante | voices, voci, vocals, singers, cantanti
femaleVoice | female voice, voce femminile, soprano, mezzosoprano, mezzo soprano, mezzo, alto, contralto, sop | female voices, voci femminili, sopranos, soprani, mezzosopranos, mezzosoprani, altos, contraltos, contralti, women, donne
maleVoice | male voice, voce maschile, tenor, tenore, baritone, baritono, countertenor, controtenore, bass voice | male voices, voci maschili, tenors, tenori, baritones, baritoni, men, uomini
childVoice | child voice, boy soprano, treble, voce bianca, bambino | child voices, trebles, voci bianche, children, bambini
choir | choir, chorus, coro, cori, choirs, choral, coro misto, coro femminile, coro maschile, coro di voci bianche, children s choir, boys choir, male choir, female choir |
duduk | duduk | duduks
shakuhachi | shakuhachi | shakuhachis
panFlute | pan flute, panpipes, pan pipes, flauto di pan, siku, zampona | pan flutes, flauti di pan
bagpipes | bagpipes, bagpipe, cornamusa, zampogna, uilleann pipes, pipes | cornamuse, zampogne
sitar | sitar | sitars
koto | koto, guzheng, zither, cetra | kotos
erhu | erhu | erhus
oud | oud, ud, lute, liuto | ouds, lutes, liuti
bouzouki | bouzouki, saz | bouzoukis
accordion | accordion, fisarmonica, bandoneon, concertina, accord | accordions, fisarmoniche
harmonica | harmonica, armonica, armonica a bocca | harmonicas, armoniche
taiko | taiko, taiko drum | taikos, taiko drums, taiko ensemble
djembe | djembe | djembes
tabla | tabla | tablas
handpan | handpan, hand pan, hang, hang drum | handpans
kalimba | kalimba, mbira, thumb piano | kalimbas
didgeridoo | didgeridoo, didjeridoo | didgeridoos
orchestra | orchestra, full orchestra, orch, tutti, symphony | | g
dialogue | dialogue, dialog, dialogo, dialoghi, dx, voice over, voiceover, vo, narration, narrator, narratore, doppiaggio | | g
foley | foley, rumori, passi, footsteps | | g
ambience | ambience, ambient, atmosphere, atmos, ambiente, ambienti, atmosfera, background sound | | g
soundEffect | sound effect, sound effects, sfx, fx, effetto sonoro, effetti sonori, effetti | | g
impact | impact, impacts, hit, hits, boom, booms, braam, braams, impatto, impatti, colpo, colpi | | g
riser | riser, risers, rise, uplifter, build up, crescendo, salita | | g
downer | downer, downers, downlifter, discesa, caduta | | g
whoosh | whoosh, whooshes, swoosh, swish, transition, transitions, transizione, transizioni | | g
drone | drone, drones, bordone, bordoni | | g
texture | texture, textures, trama, trame, granular, granulare | | g
clapperboard | clapperboard, slate, ciak | | g
filmStrip | film, movie, video, pellicola, cinema | | g
microphone | microphone, mic, microfono | | g
speaker | speaker, speakers, altoparlante, cassa acustica, monitor | | g
headphones | headphones, cuffie, cuffia, cue mix | | g
tape | tape, tapes, nastro, nastri, cassette, cassetta | | g
waveform | waveform, forma d onda, audio | | n
click | click, click track, metronome, metronomo | | g
reverb | reverb, riverbero, room, hall | | n
delay | delay, echo, eco, ritardo | | n
knob | knob, manopola, macro | | n
faders | faders, fader, mix, mixer | | n
midi | midi | | n
cable | cable, cavo, jack, patch | | n
note | note, nota, music, musica | | n
star | star, stella, favourite, favorite, preferito | | n
heart | heart, cuore, love, amore | | n
flag | flag, bandiera | | n
bolt | bolt, lightning, fulmine, energy, energia | | n
sun | sun, sole, day, giorno | | n
moon | moon, luna, night, notte | | n
drop | drop, goccia, water, acqua | | n
flame | flame, fire, fiamma, fuoco | | n
leaf | leaf, foglia, nature, natura | | n
mountain | mountain, montagna, landscape, paesaggio | | n
bell | bell, campanella, alert, avviso | | n
number1 | one, uno, 1 | | n
number2 | two, due, 2 | | n
number3 | three, tre, 3 | | n
number4 | four, quattro, 4 | | n
number5 | five, cinque, 5 | | n
number6 | six, sei, 6 | | n
number7 | seven, sette, 7 | | n
number8 | eight, otto, 8 | | n
number9 | nine, nove, 9 | | n
'''
words, seen = {}, {}
for line in WORDS.strip().splitlines():
    parts = [p.strip() for p in line.split('|')] + ['', '']
    lists = [[' '.join(w.split()) for w in p.split(',') if w.strip()] for p in parts[1:3]]
    words[parts[0]] = (lists, parts[3])
    if 'n' in parts[3]: continue
    for w in lists[0] + lists[1]:
        assert w not in seen, f'"{w}" names both {seen[w]} and {parts[0]}'
        seen[w] = parts[0]
assert set(words) == {i['id'] for i in icons}, set(words) ^ {i['id'] for i in icons}
out = ['// Generated by UI/Mockups/D149/make_kit.py from icons.json. Do not edit by hand.',
       '// { id, name, family, names of one, names of several, flags, ensemble, halo, stroked path, filled path }']
for i in icons:
    (one, many), flags = words[i['id']]
    assert not many or i['ensemble'], i['id']
    layout = {'': 'none', 'stack': 'stack', 'side': 'side'}[i['ensemble']]
    out.append('{ "%s", "%s", "%s",\n  ",%s,", ",%s,", %s, %s, Ensemble::%s, %sf,\n  "%s",\n  "%s" },' % (
        i['id'], i['name'], i['family'], ','.join(one), ','.join(many), str('g' in flags).lower(), str('n' not in flags).lower(),
        layout, float(i['halo']), i['s'], i['f']))
path = os.path.normpath(here + '/../../ComposerStyleKit/Source/ComposerStyleTrackIconData.inc')
open(path, 'w').write('\n'.join(out) + '\n')
print(len(icons), 'icons,', sum(bool(i['ensemble']) for i in icons), 'ensembles ->', path)
