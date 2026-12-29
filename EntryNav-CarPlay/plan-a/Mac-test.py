"""USB / CarKit measurement on macOS, one phone at a time."""
from pathlib import Path
import contextlib, runpy, os, sys, shlex, tempfile, subprocess, threading, shutil, time
base=Path(__file__).resolve().parent
usb=runpy.run_path(str(base/'mini-mac-usb.py'))

class Log:
    def __init__(self,f):
        self.f=f
    def write(self,s):
        sys.__stdout__.write(s)
        self.f.write(s)
        self.flush()
    def flush(self):
        sys.__stdout__.flush()
        self.f.flush()

def compile_probe(out):
    if not shutil.which("pkg-config"):
        raise RuntimeError("Installeer eerst pkgconf en libimobiledevice volgens LEESMIJ.")
    flags=subprocess.check_output(["pkg-config","--cflags","--libs","libimobiledevice-1.0"],text=True)
    subprocess.run(["xcrun","clang","-std=c11","-O2","-DMINI_MAC","iphone-trust.c",
                    "-o",str(out)]+shlex.split(flags),cwd=base,check=True)

def detail(err):
    if isinstance(err,usb['RegistryError']):
        return str(err)
    if isinstance(err,subprocess.CalledProcessError):
        return f"{Path(err.cmd[0]).name} stopte met code {err.returncode}"
    if isinstance(err,OSError) and err.errno:
        return f"{type(err).__name__} ({err.errno}, {os.strerror(err.errno)})"
    return type(err).__name__

def get_target():
    print("Stap 1 van 3 • USB-apparaat zoeken")
    try:
        with contextlib.closing(usb['local']()) as s:
            rows=usb['mux'](s,'ListDevices')['DeviceList']
        ids=[r['Properties']['SerialNumber'] for r in rows
             if r['Properties'].get('ConnectionType')=='USB']
    except Exception as err:
        print("USBMux-lijst niet leesbaar.",detail(err))
        ids=None
    if not ids and shutil.which('idevice_id'):
        print("Extra USB-controle via libimobiledevice.")
        ids=subprocess.check_output(['idevice_id','-l'],timeout=8,
             stderr=subprocess.DEVNULL,text=True).splitlines()
    if ids is None:
        raise RuntimeError("USBMux niet bereikbaar. Controleer of Finder de iPhone ziet.")
    if len(ids)!=1:
        raise RuntimeError(f"{len(ids)} USB-toestellen gevonden. Sluit één ontgrendelde iPhone aan en controleer Finder.")
    serial=ids[0]
    if not isinstance(serial,str) or not serial or len(serial)>90 or not serial.replace('-','').isalnum():
        raise RuntimeError("Ongeldige USB-apparaatcode. Test gestopt.")
    return serial

def observe(target):
    try:
        d=usb['tree'](target)
        if usb['norm'](d.get('USB Serial Number'))==usb['norm'](target):
            return d,usb['interfaces'](d)
        print("USB-register niet aan deze iPhone te koppelen.")
    except Exception as err:
        print("Netwerkmeting via ioreg niet beschikbaar.",detail(err))
    return None,{}

def sample(names):
    try:
        return usb['sample'](names)
    except (OSError,ValueError,IndexError,StopIteration,subprocess.SubprocessError):
        print("Netwerktellers niet beschikbaar.")
        return {}

def measure(p,serial,names,expired=None):
    start=time.monotonic()
    phase="USB-koppeling"
    window=None
    p.stdin.write(serial+'\n')
    p.stdin.flush()
    first=last=None
    for line in p.stdout:
        event=line.strip()
        if event=='MAC_OPEN' and first is None:
            phase="CarKit open"
            print("CarKit-datakanaal open. Begin netwerkmeting.")
            first=sample(names)
            window=time.monotonic()
        elif event=='MAC_AA00' and first is not None and last is None:
            phase="AA00 ontvangen"
            print("CarKit-meetvenster tussen de tellermetingen (ms):",round((time.monotonic()-window)*1000))
            last=sample(names)
        elif event.startswith('MAC_'):
            raise RuntimeError("Onverwachte volgorde. Proef gestopt.")
        else:
            for prefix,label in (("Vertrouwde Lockdown","Lockdown actief"),
                                 ("CarKit gestart","CarKit gestart"),
                                 ("iAP2 link bevestigd","iAP2 verbonden"),
                                 ("1d01 testprofiel","profiel verzonden"),
                                 ("Testprofiel geaccepteerd","profiel geaccepteerd")):
                if event.startswith(prefix):
                    phase=label
            print(f"[{time.monotonic()-start:.3f} s]",event.replace(serial,'[telefoon]'))
            continue
        p.stdin.write('+')
        p.stdin.flush()
    code=p.wait(timeout=4)
    print(f"Laatste fase: {phase}. Procescode: {code}. Duur: {time.monotonic()-start:.2f} s.")
    if expired is not None and expired.is_set():
        raise RuntimeError("De totale tijdslimiet van 125 seconden is bereikt.")
    if code or first is None or last is None:
        raise RuntimeError("Geen volledige CarKit-meting tot AA00.")
    return first,last

def car(binary):
    target=get_target()
    print("Stap 2 van 3 • Netwerkinterfaces controleren")
    d,names=observe(target)
    if not names:
        print("Geen bevestigde NCM-interface. CarKit gaat apart verder.")
    print("Stap 3 van 3 • CarKit op de USB-iPhone openen")
    with subprocess.Popen([str(binary)],stdin=subprocess.PIPE,stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL,text=True) as p:
        expired=threading.Event()
        def stop():
            if p.poll() is None:
                expired.set()
                p.kill()
        timer=threading.Timer(125,stop)
        timer.start()
        try:
            a,b=measure(p,target,names,expired)
        finally:
            timer.cancel()
            if p.poll() is None:
                p.kill()
    print("CarKit en certificaatvraag bevestigd. Geen Apple-authenticatie of projectie.")
    if not names:
        print("Geen gelijktijdige netwerkmeting beschikbaar.")
        return
    after,_=observe(target)
    if after is None or not usb['stable'](d,after):
        print("USB-interface gewijzigd. Alleen de netwerkmeting vervalt.")
        return
    both=False
    for name in a.keys() & b.keys():
        rx,tx=(y-x for x,y in zip(a[name],b[name]))
        if min(rx,tx)<0:
            continue
        print(name,"ontvangen",rx,"verzonden",tx,"bytes")
        both |= rx>0 and tx>0
    if both:
        print("Tijdens CarKit liep NCM-verkeer in beide richtingen. De bron kan ook Xcode zijn.")
    else:
        print("Gelijktijdig NCM-verkeer niet aangetoond. Het meetvenster kan kort zijn.")

def main():
    if sys.platform!='darwin':
        sys.exit("Open dit bestand op de Mac met Python 3.")
    choice=input("1 = USB, 2 = CarKit, 3 = beide, 4 = offline controle. Kies 1, 2, 3 of 4: ").strip()
    if choice not in ('1','2','3','4'):
        return 2
    with tempfile.NamedTemporaryFile('w',encoding='utf8',prefix='MINI-resultaat-',suffix='.txt',
                                     delete=False,dir=base) as log, contextlib.redirect_stdout(Log(log)):
        print("MINI Mac-test 4 • optie",choice)
        print("Resultaatbestand:",Path(log.name).name)
        if choice=='4':
            with tempfile.TemporaryDirectory() as tmp:
                exe=Path(tmp)/'test'
                for src in ('test-identify.c','test-rtsp-stream.c'):
                    subprocess.run(['xcrun','clang','-std=c11','-O2',src,'-o',str(exe)],cwd=base,check=True)
                    print(subprocess.check_output([str(exe)],text=True,timeout=15))
            return 0
        if choice in ('1','3'):
            try:
                usb['main']()
            except Exception as e:
                print("USB-test onvolledig:",detail(e))
        if choice in ('2','3'):
            with tempfile.TemporaryDirectory() as tmp:
                exe=Path(tmp)/'mini-carkit'
                try:
                    compile_probe(exe)
                    print("CarKit gebruikt de USB-iPhone en stuurt een labprofiel. Een nieuwe vertrouwenskoppeling blijft bewaard.")
                    if input("Typ START voor deze proef: ").strip().upper()=='START':
                        car(exe)
                    else:
                        print("CarKit overgeslagen.")
                except RuntimeError as err:
                    print(err)
                    return 1
                except Exception as err:
                    print("CarKit onvolledig.",detail(err))
                    return 1
    return 0
if __name__=='__main__':
    sys.exit(main())
