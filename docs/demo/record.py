#!/usr/bin/env python3
"""Record an actual Lauki v0.3.2 standalone performance in a disposable X11/JACK session."""
from __future__ import annotations
import argparse, json, math, os, re, shutil, signal, struct, subprocess as sp, tempfile, time, wave
from pathlib import Path

TITLE = 'Lauki — Spatial Sampler | ixi audio demo'
DESCRIPTION = ('Lauki is a spatial sampler by ixi audio. Explore sound, pitch and stereo space through a field of playable pads, with live looping, sample editing and resampling. Available as a standalone instrument and as VST3, LV2 and AU plug-ins (formats vary by platform).\n\nDownload: https://github.com/enrike/Lauki/releases\nMore about ixi audio: https://www.ixi-audio.net/\n')
INTRO = 'ixi audio is an experimental music software and artistic research project.'
FORMATS = 'Available as standalone, VST3, LV2 and AU (macOS).'
DOWNLOAD = 'Download at www.ixi-audio.net.'
LANGUAGES = ('en', 'es', 'is', 'eu')
# Spanish, Icelandic and Basque translations, in that order. Timing is shared.
TRANSLATIONS = {
    "ixi audio is an experimental music software and artistic research project.": [
        "ixi audio es un proyecto de software musical\nexperimental e investigación artística.",
        "ixi audio er verkefni á sviði tilraunakennds\ntónlistarhugbúnaðar og listrænna rannsókna.",
        "ixi audio musika-software esperimentala eta\nikerketa artistikoa uztartzen dituen proiektua da."
    ],
    "Lauki — a spatial sampler by ixi audio.": [
        "Lauki — un sampler espacial de ixi audio.",
        "Lauki — hljóðsamplari með rýmisstýringu frá ixi audio.",
        "Lauki — ixi audioren sampler espaziala."
    ],
    "Load your own sounds and assign them to pads.": [
        "Carga tus propios sonidos y asígnalos a los pads.",
        "Hladdu inn eigin hljóðum og úthlutaðu þeim á hljóðreiti.",
        "Kargatu zure soinuak eta esleitu pad-ei."
    ],
    "Click a pad to start or stop its loop.": [
        "Haz clic en un pad para iniciar o detener su bucle.",
        "Smelltu á hljóðreit til að hefja eða stöðva lykkju.",
        "Egin klik pad batean haren begizta abiarazteko edo gelditzeko."
    ],
    "Horizontal position controls stereo pan.\nVertical position controls pitch.": [
        "La posición horizontal controla el panorama estéreo.\nLa vertical controla la altura tonal.",
        "Lárétt staða stýrir staðsetningu í steríói.\nLóðrétt staða stýrir tónhæð.",
        "Posizio horizontalak estereo-panorama kontrolatzen du.\nPosizio bertikalak tonu-altuera kontrolatzen du."
    ],
    "Play several pads together to build layered patterns.": [
        "Toca varios pads a la vez para crear\npatrones de sonido superpuestos.",
        "Spilaðu á nokkra hljóðreiti í einu\ntil að byggja upp marglaga hljóðmynstur.",
        "Jo hainbat pad aldi berean\nsoinu-patroi gainjarriak sortzeko."
    ],
    "Change the sample region and reverse playback in real time.": [
        "Cambia la región de la muestra e invierte\nsu reproducción en tiempo real.",
        "Breyttu spilunarsvæði hljóðsýnisins og spilaðu það\naftur á bak í rauntíma.",
        "Aldatu laginaren erreprodukzio-eremua eta\nalderantzikatu erreprodukzioa denbora errealean."
    ],
    "Switch from looping to one-shot playback.": [
        "Pasa de reproducir en bucle a una sola reproducción.",
        "Skiptu úr lykkjuspilun yfir í staka spilun.",
        "Aldatu begiztako erreprodukziotik erreprodukzio bakarrera."
    ],
    "Use the pitch grid to play within a musical scale.": [
        "Usa la cuadrícula de afinación para tocar\ndentro de una escala musical.",
        "Notaðu tónhæðarnetið til að spila innan tónstiga.",
        "Erabili tonu-sareta musika-eskala baten barruan jotzeko."
    ],
    "Resample Lauki’s own output to create a new sound.": [
        "Remuestrea la salida de Lauki para crear un nuevo sonido.",
        "Endursamplaðu úttak Lauki til að búa til nýtt hljóð.",
        "Berriz lagindu Laukiren irteerako soinua soinu berri bat sortzeko."
    ],
    "Save your layout and sample settings as a session.": [
        "Guarda tu disposición y los ajustes de las muestras\ncomo una sesión.",
        "Vistaðu uppsetningu þína og stillingar hljóðsýna\nsem vinnulotu.",
        "Gorde zure antolaketa eta laginen ezarpenak saio gisa."
    ],
    "Record your performance directly to a stereo WAV file.": [
        "Graba tu interpretación directamente en un archivo WAV estéreo.",
        "Taktu flutninginn upp beint í steríó WAV-skrá.",
        "Grabatu zure emanaldia zuzenean WAV estereo fitxategi batean."
    ],
    "Available as standalone, VST3, LV2 and AU (macOS).": [
        "Disponible en versión autónoma (standalone),\nVST3, LV2 y AU (macOS).",
        "Fæst sem sjálfstætt forrit og sem\nVST3-, LV2- og AU-viðbætur (AU á macOS).",
        "Aplikazio autonomo (standalone) gisa eta\nVST3, LV2 eta AU (macOS) plugin gisa eskuragarri."
    ],
    "Download at www.ixi-audio.net.": [
        "Descárgalo en www.ixi-audio.net.",
        "Sæktu Lauki á www.ixi-audio.net.",
        "Deskargatu Lauki www.ixi-audio.net webgunean."
    ]
}
PTS = {'A': (-.65, 0), 'B': (-.28, .25), 'C': (.24, -.10), 'D': (.65, .42), 'E': (-.5, -.43), 'F': (.60, -.54), 'G': (-.06, -.66), 'H': (.08, .68), 'I': (-.67,.65), 'J': (.82,.05), 'K': (-.13,-.25), 'L': (.34,-.67)}
SAMPLE_RATE = 48000


def run(*args, **kw):
    return sp.run([str(x) for x in args], check=True, text=True, **kw)


def output(*args):
    return run(*args, stdout=sp.PIPE, stderr=sp.PIPE).stdout


def sleep(s):
    time.sleep(s)


def wait_for(fn, label, timeout=15):
    end=time.monotonic()+timeout
    while time.monotonic()<end:
        try:
            value=fn()
            if value: return value
        except (sp.CalledProcessError, ValueError, OSError, IndexError, sp.TimeoutExpired): pass
        sleep(.2)
    raise RuntimeError('Timed out: '+label)


def write_sample(path:Path, kind:str, duration:float):
    """Original, synthesized demonstration sounds. Actual audio playback is exclusively Lauki."""
    n=round(duration*SAMPLE_RATE)
    with wave.open(str(path),'wb') as w:
        w.setparams((1,2,SAMPLE_RATE,0,'NONE','not compressed'))
        data=bytearray()
        for i in range(n):
            t=i/SAMPLE_RATE
            if kind=='Wood':
                phase=t%0.5; dec=math.exp(-phase*15)
                x=(math.sin(2*math.pi*155*phase)+.42*math.sin(2*math.pi*467*phase)+.15*math.sin(2*math.pi*1217*phase))*dec
                x*=.095*min(1,phase/.007)
            elif kind=='Glass':
                phase=t%1.; dec=math.exp(-phase*3.8)
                x=.095*(math.sin(2*math.pi*261.626*phase)+.4*math.sin(2*math.pi*523.252*phase)+.2*math.sin(2*math.pi*1046.504*phase))*dec*min(1,phase/.009)
            else:
                x=.045*(math.sin(2*math.pi*130.813*t)+.45*math.sin(2*math.pi*196*t+.45*math.sin(t*7))+.22*math.sin(2*math.pi*392*t))*(.62+.38*math.sin(2*math.pi*t/duration))
            x*=min(1,t/.01,(duration-t)/.03)
            data+=struct.pack('<h', int(max(-1,min(1,x))*32767))
        w.writeframes(data)
    return {'name':path.stem,'duration':duration,'path':str(path.resolve())}


def setup_samples(folder):
    folder.mkdir(parents=True,exist_ok=True)
    glass=write_sample(folder/'Glass.wav','Glass',2.)
    mist=write_sample(folder/'Mist.wav','Mist',4.)
    wood=write_sample(folder/'Wood.wav','Wood',2.)
    pads=[]
    for i,(name,(x,y)) in enumerate(PTS.items()):
        sample=glass if name in 'CEH' else mist if name in 'DIJ' else None
        pads.append(dict(name=sample['name'] if sample else f'Pad {i+1}',sample=sample,normX=x,normY=y,volumeDb=-4.5,loop=True,retrigger=False,reverse=False,locked=False,trimStart=0,trimEnd=1))
    session=dict(app='Lauki',version=2)
    session.update({'global':{'pitchMin':-12,'pitchMax':12,'masterVolumeDb':-2,'backgroundColor':'#ffffff','pitchGrid':'off','loopXfade':True,'padAnimation':True},'pads':pads,'samples':[glass,mist],'selectedPadIndex':0})
    p=folder/'Demo layout.json';p.write_text(json.dumps(session,indent=2))
    return p,Path(wood['path'])


def stamp(sec):
    ms=int(round(max(0,sec)*1000))
    h,ms=divmod(ms,3600000);m,ms=divmod(ms,60000);s,ms=divmod(ms,1000)
    return f'{h:02}:{m:02}:{s:02},{ms:03}'


def write_captions(cues, folder):
    """Write UTF-8 SRT files with identical recorded-action timestamps."""
    tracks={lang:[] for lang in LANGUAGES}
    for i,(a,b,english) in enumerate(cues,1):
        translations=TRANSLATIONS[english]
        if b<=a:raise ValueError(f'Caption {i} has invalid timing: {a}..{b}')
        for lang,txt in zip(LANGUAGES,(english,*translations)):
            tracks[lang].append(f'{i}\n{stamp(a)} --> {stamp(b)}\n{txt}\n')
    for lang,lines in tracks.items():
        (folder/f'Lauki-demo-{lang}.srt').write_text('\n'.join(lines),encoding='utf-8')


def read_srt(path):
    """Read the UTF-8 SRT emitted by this recorder, preserving exact timing."""
    def seconds(stamp_text):
        h,m,s=stamp_text.split(':')
        return int(h)*3600+int(m)*60+float(s.replace(',','.'))
    cues=[]
    for block in re.split(r'\n\s*\n',path.read_text(encoding='utf-8-sig').strip()):
        lines=block.splitlines()
        if len(lines)<3 or not lines[0].isdigit():
            raise ValueError(f'Invalid SRT cue in {path}: {block[:80]}')
        a,b=lines[1].split(' --> ')
        start,end=seconds(a),seconds(b)
        if end<=start:raise ValueError(f'Invalid SRT timing in {path}')
        cues.append([start,end,'\n'.join(lines[2:])])
    if not cues:raise ValueError(f'No caption cues in {path}')
    return cues


def ass_stamp(sec):
    cs=int(round(max(0,sec)*100));h,cs=divmod(cs,360000);m,cs=divmod(cs,6000);s,cs=divmod(cs,100)
    return f'{h}:{m:02}:{s:02}.{cs:02}'


def write_fixed_english(cues, folder):
    """Keep the English line(s) below the app, above the player caption area."""
    header='''[Script Info]
ScriptType: v4.00+
PlayResX: 1920
PlayResY: 1080
ScaledBorderAndShadow: yes
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,DejaVu Sans,34,&H00FFFFFF,&H00FFFFFF,&H001B2026,&H001B2026,0,0,0,0,100,100,0,0,1,1,0,2,70,70,146,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
'''
    events=[]
    for a,b,txt in cues:
        text=txt.replace('\n',r'\N')
        events.append(f'Dialogue: 0,{ass_stamp(a)},{ass_stamp(b)},Default,,0,0,0,,{text}')
    (folder/'fixed-en.ass').write_text(header+'\n'.join(events)+'\n',encoding='utf-8')


def encode_hybrid(src, final, cues, from_clean=False):
    """Render fixed English, leaving a separate lower area for optional captions.

    The previous clean version had its 970-pixel content at the top; crop that
    known padding when converting it. Retain the original AAC audio unchanged
    on a conversion. A fresh capture uses actual JACK PCM audio.
    """
    src=Path(src).resolve();final=Path(final).resolve()
    if src==final:raise ValueError('Refusing to overwrite source footage.')
    with tempfile.TemporaryDirectory(prefix='lauki-caption-') as tmp:
        folder=Path(tmp);write_fixed_english(cues,folder)
        filt=('crop=1920:970:0:0,' if from_clean else '')+'scale=1920:854:force_original_aspect_ratio=decrease:force_divisible_by=2,pad=1920:1080:(ow-iw)/2:0:color=0x1b2026,ass=fixed-en.ass'
        audio=['-c:a','copy'] if from_clean else ['-c:a','aac','-b:a','256k']
        run('ffmpeg','-hide_banner','-y','-loglevel','warning','-i',src,'-vf',filt,'-c:v','libx264','-preset','medium','-crf','19','-pix_fmt','yuv420p',*audio,'-movflags','+faststart',final,cwd=folder)


def hybrid_from_clean(source):
    source=Path(source).resolve()
    if not source.is_file():raise RuntimeError('Clean MP4 not found: '+str(source))
    if source.stem.endswith('-hybrid'):raise RuntimeError('Select the original clean MP4, not the hybrid output.')
    meta=json.loads(output('ffprobe','-v','error','-show_streams','-of','json',source))
    video=next(s for s in meta['streams'] if s['codec_type']=='video')
    audio=next(s for s in meta['streams'] if s['codec_type']=='audio')
    if (video['width'],video['height'])!=(1920,1080) or audio['channels']!=2:
        raise RuntimeError('Expected the previous clean 1920x1080 stereo MP4 from this recorder.')
    captions=source.parent/'Lauki-demo-en.srt'
    cues=read_srt(captions)
    final=source.with_name(source.stem+'-hybrid.mp4')
    encode_hybrid(source,final,cues,from_clean=True)
    print('Hybrid video:',final,flush=True)
    print('Original video and four SRT files retained.',flush=True)


class Geometry:
    def __init__(self,x,y,w,h):
        # Standalone JUCE DocumentWindow has a 4px border, a 30px title bar;
        # screenshot and v0.3.2 source checked. Fixed layout, no UI emulation.
        self.x=x;self.y=y;self.w=w;self.h=h
        self.ex=x+4;self.ey=y+30;self.ew=w-8;self.eh=h-34
        self.pw=max(290,min(350,int(self.ew*.24)));self.aw=self.ew-self.pw-1;self.ah=self.eh-44
        self.ax=self.ex;self.ay=self.ey+44;self.left=self.ex+self.ew-self.pw+18;self.right=self.ex+self.ew-18
    def pad(self,p):
        x,y=p;return (round(self.ax+self.aw/2+x*(self.aw/2-14)),round(self.ay+self.ah/2-y*(self.ah/2-14)))
    def panel(self,x,y): return (round(x),round(self.ay+y))
    def controls(self):
        L,R=self.left,self.right;P=self.panel
        return {'load':P(L+62,76),'sample':P(R-20,47),'region_start':P(L+2,133),'region_end':P(R-2,133),'reverse_on':P(R-19,261),'loop_off':P(R-57,285),'move':P(L+60,400),'stop':P(R-65,400),'source':P(R-50,494),'threshold_off':P(L+58,521),'into_off':P(R-57,552),'record':P((L+R)/2,579),'import':P(R-25,645),'save':P(R-76,645),'grid':P(L+80,754),'rec_wav':(self.ex+self.ew-242,self.ey+22)}


class Demo:
    def __init__(self, binary, folder):
        self.binary=Path(binary).resolve();self.folder=folder.resolve();self.folder.mkdir(parents=True,exist_ok=True)
        self.diagnostic=self.folder/'diagnostics';self.diagnostic.mkdir(exist_ok=True)
        self.cues=[];self.procs=[];self.pos=dict(PTS);self.t0=None;self.cap=None
        self.work=Path(tempfile.mkdtemp(prefix='lauki-demo-'));self.home=self.work/'home';self.home.mkdir()
        for n in ('Music','Documents','.config'): (self.home/n).mkdir()
        self.env=os.environ.copy();self.env.update(HOME=str(self.home),JACK_DEFAULT_SERVER=f'lauki_demo_{os.getpid()}',JACK_NO_START_SERVER='1',XDG_CONFIG_HOME=str(self.home/'.config'),LANG='C.UTF-8')
        os.environ.update(self.env)
    def proc(self, name, *cmd):
        f=open(self.diagnostic/(name+'.log'),'wb');p=sp.Popen([str(x) for x in cmd],stdout=f,stderr=sp.STDOUT,env=self.env,start_new_session=True);f.close();self.procs.append(p);return p
    def x(self,*cmd):run('xdotool',*cmd,stdout=sp.DEVNULL,timeout=10)
    def click(self,p,button=1):self.x('mousemove',*p,'click',button);sleep(.18)
    def key(self,k):self.x('key','--clearmodifiers',k);sleep(.22)
    def move(self,p):self.x('mousemove',*p)
    def drag(self,a,b,dur=2.2):
        self.move(a);self.x('mousedown',1)
        for i in range(1,33):
            f=i/32;self.move((round(a[0]+(b[0]-a[0])*f),round(a[1]+(b[1]-a[1])*f)));sleep(dur/32)
        self.x('mouseup',1);sleep(.25)
    def pad(self,name):return self.geo.pad(self.pos[name])
    def click_pad(self,name):self.click(self.pad(name))
    def move_pad(self,name,to):self.drag(self.pad(name),self.geo.pad(to));self.pos[name]=to
    def ctrl(self,name):self.click(self.controls[name])
    def snapshot(self,name):run('import','-window','root',self.diagnostic/(name+'.png'),stdout=sp.DEVNULL,stderr=sp.DEVNULL)
    def choose(self,path):
        # GTK/Zenity chooser used by JUCE on the desktop installed by the workflow.
        wait_for(lambda:output('xdotool','getactivewindow').strip()!=self.win,'file dialog')
        self.key('ctrl+l');self.x('type','--clearmodifiers','--delay',3,str(path));self.key('Return');sleep(.65)
        if output('xdotool','getactivewindow').strip()!=self.win:self.key('Return')
        wait_for(lambda:output('xdotool','getactivewindow').strip()==self.win,'file dialog close',10);sleep(1.0)
    def menu(self,ctrl,index):
        self.ctrl(ctrl);sleep(.25);self.key('Home')
        for _ in range(index):self.key('Down')
        self.key('Return');sleep(.35)
    def elapsed(self):return time.monotonic()-self.t0
    def begin(self,name,text):
        now=self.elapsed();print(f'{now:6.1f}: {name}',flush=True)
        if self.cues:self.cues[-1][1]=now
        self.cues.append([now,now,text]);self.scene_name=name
    def hold(self,n):sleep(n)
    def end_scene(self):self.snapshot(self.scene_name)
    def geometry(self):
        d=output('xwininfo','-id',self.win)
        def read(k):return int(re.search(rf'{k}:\s*(-?\d+)',d)[1])
        return Geometry(read('Absolute upper-left X'),read('Absolute upper-left Y'),read('Width'),read('Height'))
    def port_lists(self):
        data=output('jack_lsp','-p');ports={};current=None
        for l in data.splitlines():
            if l and not l[0].isspace():current=l.strip();ports[current]=''
            elif current:ports[current]+=' '+l.strip()
        return ports
    def setup(self):
        if not self.binary.is_file() or not os.access(self.binary,os.X_OK):raise RuntimeError('Executable not found or not executable: '+str(self.binary))
        if not os.environ.get('DISPLAY'):raise RuntimeError('Run under xvfb-run (see README).')
        self.proc('openbox','openbox','--sm-disable');sleep(.6)
        run('xsetroot','-solid','#1b2026');run('xset','s','off')
        self.proc('jack','jackd','-n',self.env['JACK_DEFAULT_SERVER'],'-r','-d','dummy','-r','48000','-p','512')
        wait_for(lambda:output('jack_lsp').strip(),'JACK dummy audio device',20)
        self.layout,self.wood=setup_samples(self.work/'samples')
        self.app=self.proc('lauki',self.binary)
        # JUCE may recreate its X window when it adds the standalone title-bar buttons.
        # Wait until a full-sized client window has held the same XID.
        previous=[None,0.0]
        def stable_window():
            rc=self.app.poll()
            if rc is not None:
                raise RuntimeError(f'Lauki exited during startup (return code {rc}).')
            candidates=output('xdotool','search','--onlyvisible','--name','^Lauki$').strip().splitlines()
            for win in reversed(candidates):
                self.win=win
                try:g=self.geometry()
                except (sp.CalledProcessError,TypeError,ValueError):continue
                if g.w<1200 or g.h<850:continue
                if previous[0]!=win:
                    previous[:]=[win,time.monotonic()]
                    return None
                if time.monotonic()-previous[1]>2.5:return win
            return None
        # A first launch can fail while initializing the new JACK settings on a headless runner;
        # retry once using the settings written on the first attempt, preserving the startup log.
        try:
            self.win=wait_for(stable_window,'stable Lauki client window',35)
        except RuntimeError as err:
            if self.app.poll() is None:raise
            print(f'First startup failed: {err}; attempting a second launch.',flush=True)
            print((self.diagnostic/'lauki.log').read_text(errors='replace'),flush=True)
            sleep(1.0);previous[:]=[None,0.0]
            cmd=[str(self.binary)]
            if shutil.which('gdb'):
                cmd=['gdb','--batch','-ex','set pagination off','-ex','run','-ex','thread apply all bt','--args',str(self.binary)]
            self.app=self.proc('lauki-retry',*cmd)
            self.win=wait_for(stable_window,'stable Lauki client window on retry',40)
        self.x('windowactivate',self.win);sleep(.5)
        # Keep the release's default geometry; resizing as JUCE creates its native peer
        # can invalidate the client XID. Capture the precise actual window bounds.
        self.win=wait_for(stable_window,'stable Lauki window after activation',12)
        self.geo=self.geometry();self.controls=self.geo.controls()
        if self.geo.h<925 or self.geo.w<1260 or self.geo.x<0 or self.geo.y<0:raise RuntimeError(f'Window unexpectedly small: {self.geo.w}x{self.geo.h}')
        self.snapshot('00-window');print('Geometry',vars(self.geo),'Controls',self.controls,flush=True)
        self.ctrl('import');self.choose(self.layout);sleep(2.0);self.snapshot('00-loaded-layout')
        # Check that the actual JUCE client has registered two output ports.
        def get_outputs():
            ports=self.port_lists();p=[n for n,props in ports.items() if 'lauki' in n.split(':')[0].lower() and 'output' in props and 'capture' not in n.lower()]
            return sorted(p)[:2] if len(p)>=2 else None
        self.outputs=wait_for(get_outputs,'two actual Lauki JACK output ports',20)
        print('Lauki audio output ports:',self.outputs,flush=True)
        self.move((self.geo.x+40,self.geo.y+35))
    def start_capture(self):
        g=self.geo;w=g.w//2*2;h=g.h//2*2
        self.raw=self.folder/'capture.mkv';self.t0=time.monotonic()
        self.cap=self.proc('ffmpeg-capture','ffmpeg','-hide_banner','-y','-loglevel','warning','-thread_queue_size','512','-f','x11grab','-draw_mouse','1','-framerate','30','-video_size',f'{w}x{h}','-i',f'{os.environ["DISPLAY"]}+{g.x},{g.y}','-thread_queue_size','1024','-f','jack','-channels','2','-i','LaukiCapture','-c:v','libx264','-preset','ultrafast','-crf','17','-pix_fmt','yuv420p','-c:a','pcm_s16le',self.raw)
        def inputs():
            ps=[n for n,props in self.port_lists().items() if n.startswith('LaukiCapture:') and 'input' in props];return sorted(ps)[:2] if len(ps)>=2 else None
        ins=wait_for(inputs,'FFmpeg JACK capture ports',10)
        for src,dst in zip(self.outputs,ins):run('jack_connect',src,dst)
        sleep(1);self.cues=[[0,0,INTRO]];self.scene_name='01-intro';self.hold(5);self.end_scene()
    def perform(self):
        self.begin('02-title','Lauki — a spatial sampler by ixi audio.');self.hold(5);self.end_scene()
        self.begin('03-import','Load your own sounds and assign them to pads.');self.ctrl('load');self.choose(self.wood);self.hold(4);self.end_scene()
        self.begin('04-loops','Click a pad to start or stop its loop.');self.click_pad('A');self.hold(1.4);self.click_pad('A');self.hold(2.4);self.click_pad('B');self.hold(3);self.click_pad('B');self.hold(1.5);self.end_scene()
        self.begin('05-spatial','Horizontal position controls stereo pan.\nVertical position controls pitch.');self.ctrl('move');self.move_pad('A',(.53,0));self.hold(1.5);self.move_pad('A',(.53,.58));self.hold(1.5);self.move_pad('A',(-.34,.04));self.hold(2);self.ctrl('move');self.end_scene()
        self.begin('06-layer','Play several pads together to build layered patterns.');self.click_pad('C');self.hold(3);self.click_pad('D');self.hold(5);self.end_scene()
        self.begin('07-region','Change the sample region and reverse playback in real time.');self.ctrl('move');self.click_pad('A');self.ctrl('move');self.drag(self.controls['region_end'],(round(self.right()-0.47*(self.right()-self.geo.left)),self.controls['region_end'][1]),2);self.hold(3);self.ctrl('reverse_on');self.hold(4);self.end_scene()
        self.begin('08-one-shot','Switch from looping to one-shot playback.');self.ctrl('loop_off');self.click_pad('A');self.hold(2);self.click_pad('A');self.hold(1.4);self.click_pad('A');self.hold(2);self.end_scene()
        self.begin('09-scale','Use the pitch grid to play within a musical scale.');self.menu('grid',2);self.ctrl('move');self.move_pad('C',(.1,.45));self.hold(2);self.move_pad('C',(.1,-.28));self.hold(2);self.ctrl('move');self.end_scene()
        self.begin('10-resample','Resample Lauki’s own output to create a new sound.');self.menu('source',3);self.ctrl('threshold_off');self.ctrl('into_off');self.ctrl('record');self.hold(5.5);self.ctrl('record');self.hold(1.8);self.key('Escape');self.click_pad('F');self.hold(5);self.end_scene()
        if not list(self.home.rglob('rec-*.wav')):raise RuntimeError('No new resampled WAV found: check sampling screenshots.')
        self.begin('11-session','Save your layout and sample settings as a session.');self.ctrl('save');self.choose(self.home/'Documents'/'Demo-performance.json');self.hold(3);self.end_scene()
        # GTK save dialogs may resolve an absolute name relative to the selected
        # directory instead. Find the actual new native save, not the input layout.
        def native_session():
            for candidate in sorted(self.work.rglob('*.json'),key=lambda p:p.stat().st_mtime,reverse=True):
                try:data=json.loads(candidate.read_text())
                except (OSError,ValueError):continue
                if isinstance(data,dict) and data.get('app')=='Lauki' and data.get('savedAt') and isinstance(data.get('pads'),list):
                    return candidate
            return None
        try:session_file=wait_for(native_session,'native saved session file',10)
        except RuntimeError:
            print('JSON files in disposable workspace:',[str(p.relative_to(self.work)) for p in self.work.rglob('*.json')],flush=True)
            raise
        print('Validated native save:',session_file.relative_to(self.work),flush=True)
        saved=json.loads(session_file.read_text());shutil.copy2(session_file,self.diagnostic/'saved-session.json')
        if len(saved.get('pads',[]))!=len(PTS):raise RuntimeError('The demo layout did not load correctly.')
        if not any((p.get('sample') or {}).get('name','').startswith('rec-') for p in saved['pads']):raise RuntimeError('The recorded sample was not assigned to a pad.')
        if not any(p.get('reverse') for p in saved['pads']):raise RuntimeError('Reverse control did not take effect.')
        if not any(p.get('loop') is False for p in saved['pads']):raise RuntimeError('One-shot control did not take effect.')
        if saved.get('global',{}).get('pitchGrid')!='scale':raise RuntimeError('Scale grid was not applied.')
        self.begin('12-wav','Record your performance directly to a stereo WAV file.');self.ctrl('rec_wav');self.hold(5);self.ctrl('rec_wav');self.hold(1.5);self.end_scene()
        if not list(self.home.rglob('lauki_*.wav')):raise RuntimeError('No performance WAV found: check Rec WAV screenshot.')
        self.begin('13-formats',FORMATS);self.key('Escape');self.hold(5);self.end_scene()
        self.begin('14-download',DOWNLOAD);self.hold(4);self.end_scene();self.cues[-1][1]=self.elapsed()
    def right(self):return self.geo.right
    def close_capture(self):
        if self.cap and self.cap.poll() is None:
            self.cap.send_signal(signal.SIGINT)
            try:self.cap.wait(15)
            except sp.TimeoutExpired:self.cap.kill();self.cap.wait()
        self.cap=None
    def finish(self):
        self.close_capture();write_captions(self.cues,self.folder)
        final=self.folder/'Lauki-demo-hybrid.mp4'
        encode_hybrid(self.raw,final,self.cues)
        meta=json.loads(output('ffprobe','-v','error','-show_streams','-show_format','-of','json',final));(self.diagnostic/'ffprobe.json').write_text(json.dumps(meta,indent=2))
        vid=next(s for s in meta['streams'] if s['codec_type']=='video');audio=next(s for s in meta['streams'] if s['codec_type']=='audio');assert (vid['width'],vid['height'])==(1920,1080) and audio['channels']==2
        loud=sp.run(['ffmpeg','-hide_banner','-i',str(final),'-vn','-af','volumedetect','-f','null','-'],capture_output=True,text=True,check=True).stderr
        (self.diagnostic/'volume.txt').write_text(loud);m=re.search(r'mean_volume:\s*(-?[\d.]+) dB',loud);p=re.search(r'max_volume:\s*(-?[\d.]+) dB',loud)
        if not m or not p or float(m[1])< -57 or float(p[1])>-0.1:raise RuntimeError('Audio silence or possible clipping: inspect diagnostics before delivery.')
        if float(meta['format']['duration'])<60:raise RuntimeError('Capture too short.')
        (self.folder/'YouTube.txt').write_text(TITLE+'\n\n'+DESCRIPTION+'\nSuggested visibility: Unlisted\n')
        run('ffmpeg','-hide_banner','-loglevel','error','-y','-ss','00:00:35','-i',final,'-frames:v','1',self.folder/'thumbnail-preview.jpg')
        self.raw.unlink(missing_ok=True);print('Hybrid recording and four selectable SRTs generated; visually review before publishing.',flush=True)
    def cleanup(self):
        self.close_capture()
        for p in reversed(self.procs):
            if p.poll() is None:
                try:os.killpg(p.pid,signal.SIGTERM);p.wait(4)
                except (ProcessLookupError,sp.TimeoutExpired):
                    if p.poll() is None:os.killpg(p.pid,signal.SIGKILL)
        shutil.rmtree(self.work,ignore_errors=True)
    def run(self):
        try:self.setup();self.start_capture();self.perform();self.finish()
        except BaseException:
            try:self.snapshot('99-failure')
            except Exception:pass
            for name in ('lauki','lauki-retry','jack','openbox','ffmpeg-capture'):
                path=self.diagnostic/(name+'.log')
                if path.exists():print(f'--- {name}.log ---\n{path.read_text(errors="replace")[-4000:]}',flush=True)
            if hasattr(self,'app'):print('Lauki process return code:',self.app.poll(),flush=True)
            # Retain the real recording even if a late scene assertion fails.
            # It is a diagnostic only, never the approved final video.
            self.close_capture()
            if hasattr(self,'raw') and self.raw.is_file():
                shutil.move(self.raw,self.diagnostic/'partial-capture.mkv')
                if self.cues:
                    self.cues[-1][1]=self.elapsed()
                    write_captions(self.cues,self.diagnostic)
            raise
        finally:self.cleanup()


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--app');p.add_argument('--hybrid-from',type=Path,help='Convert an existing clean MP4 without recording again');p.add_argument('--output',default='demo-output');p.add_argument('--self-test',action='store_true');a=p.parse_args()
    if a.self_test:
        with tempfile.TemporaryDirectory() as d:
            f=Path(d);layout,wood=setup_samples(f);data=json.loads(layout.read_text());assert len(data['pads'])==len(PTS)
            for wav in f.glob('*.wav'):
                with wave.open(str(wav)) as w:assert w.getnchannels()==1 and w.getframerate()==SAMPLE_RATE and w.getnframes()>0
            g=Geometry(20,10,1760,1000);assert all(g.x<=x<g.x+g.w and g.y<=y<g.y+g.h for x,y in g.controls().values())
            assert all(g.ax<=x<g.ax+g.aw and g.ay<=y<g.ay+g.ah for x,y in map(g.pad,PTS.values()))
            # Every translated cue is exercised, and all four SRTs share exact timing.
            cues=[[i*6,(i+1)*6,txt] for i,txt in enumerate(TRANSLATIONS)]
            write_captions(cues,f)
            timestamps=[]
            for lang in LANGUAGES:
                track=(f/f'Lauki-demo-{lang}.srt').read_text(encoding='utf-8')
                assert '00:00:06,000' in track and 'VST3' in track and 'www.ixi-audio.net' in track
                timestamps.append([line for line in track.splitlines() if ' --> ' in line])
            assert len(timestamps[0])==len(TRANSLATIONS)
            assert all(t==timestamps[0] for t in timestamps)
            parsed=read_srt(f/'Lauki-demo-en.srt')
            assert parsed==cues
            write_fixed_english(parsed,f)
            fixed=(f/'fixed-en.ass').read_text(encoding='utf-8')
            assert 'PlayResY: 1080' in fixed and 'VST3' in fixed and '146,1' in fixed
        print('Offline tests passed (samples, layout, captions, coordinates). No GUI/audio capture was tested.');return
    if a.hybrid_from:
        hybrid_from_clean(a.hybrid_from);return
    if not a.app:p.error('--app path/to/Standalone/Lauki is required')
    Demo(a.app,Path(a.output)).run()

if __name__=='__main__':main()

