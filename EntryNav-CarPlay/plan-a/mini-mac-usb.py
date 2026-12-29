"""Local macOS USB observation. No pairing, configuration change or CarKit start."""
import plistlib, re, socket, struct, subprocess, sys, time
from contextlib import closing

def receive(s, n):
    if not 0 < n <= 4*1024*1024:
        raise ValueError()
    data=bytearray()
    while len(data)<n:
        part=s.recv(n-len(data))
        if not part:
            raise ConnectionError()
        data.extend(part)
    return bytes(data)

def mux(s, kind, **args):
    data=plistlib.dumps(dict(MessageType=kind,ClientVersionString="MINI USB check",
                             ProgName="mini-usb",kLibUSBMuxVersion=3,**args))
    s.sendall(struct.pack("<4I",16+len(data),1,8,1)+data)
    size,v,t,tag=struct.unpack("<4I",receive(s,16))
    if (v,t,tag)!=(1,8,1):
        raise ValueError()
    return plistlib.loads(receive(s,size-16))

def local():
    s=socket.socket(socket.AF_UNIX,socket.SOCK_STREAM)
    s.settimeout(4)
    s.connect("/var/run/usbmuxd")
    return s

def query(s, device):
    status=mux(s,"Connect",DeviceID=device,PortNumber=socket.htons(62078))
    if status.get("Number")!=0:
        return False
    return lockdown(s)

def lockdown(s):
    data=plistlib.dumps(dict(Request="QueryType",Label="mini-usb"))
    s.sendall(struct.pack(">I",len(data))+data)
    n=struct.unpack(">I",receive(s,4))[0]
    return plistlib.loads(receive(s,n)).get("Type")=="com.apple.mobile.lockdown"

def walk(nodes):
    for node in nodes:
        yield node
        yield from walk(node.get("IORegistryEntryChildren",[]))

def norm(v):
    if isinstance(v,bytes):
        v=v.rstrip(b'\0').decode('ascii','ignore')
    return v.replace("-","").strip().lower() if isinstance(v,str) else ""

class RegistryError(ValueError):
    pass

def phone(roots,target=None):
    # ioreg -r may also include the same device under an upstream hub.
    found={}
    for d in walk(roots):
        if d.get("idVendor")!=0x05ac or 'bInterfaceNumber' in d:
            continue
        if target:
            if norm(d.get('USB Serial Number'))!=norm(target):
                continue
        elif d.get('idProduct')!=0x12a8:
            continue
        found[d.get("IORegistryEntryID",id(d))]=d
    if len(found)!=1:
        raise RegistryError(f"{len(found)} passende USB-apparaten in het Mac-register")
    return next(iter(found.values()))

def match(d, devices):
    serial=norm(d.get("USB Serial Number"))
    ids=[p["DeviceID"] for p in devices if
         p.get("Properties",{}).get("ConnectionType")=="USB" and serial and
         norm(p["Properties"].get("SerialNumber"))==serial]
    return ids[0] if len(ids)==1 else None

def interfaces(d):
    result={}
    for node in walk([d]):
        if node.get("bInterfaceClass")!=2 or node.get("bInterfaceSubClass")!=13:
            continue
        for child in walk([node]):
            name=child.get("BSD Name","")
            if isinstance(name,str) and re.fullmatch(r"[a-z]+[0-9]+",name):
                result[name]=node.get("bInterfaceNumber")
    return result

def run(*cmd):
    return subprocess.check_output(cmd,timeout=12,stderr=subprocess.DEVNULL)

def text_tree(raw):
    # Keep only fields needed for matching, never log the registry dump.
    roots,stack=[],[]
    keys={'idVendor','idProduct','USB Serial Number','bInterfaceClass','bInterfaceSubClass',
          'bInterfaceNumber','BSD Name','bConfigurationValue','kUSBCurrentConfiguration'}
    for line in raw.decode('utf-8','replace').splitlines():
        branch=re.match(r'^([ |]*)\+-o ',line)
        if branch:
            depth=len(branch[1])
            while stack and stack[-1][0]>=depth:
                stack.pop()
            node={'IORegistryEntryChildren':[]}
            entry=re.search(r'\bid (0x[\da-fA-F]+)',line)
            if entry:
                node['IORegistryEntryID']=int(entry[1],16)
            (stack[-1][1]['IORegistryEntryChildren'] if stack else roots).append(node)
            stack.append((depth,node))
            continue
        prop=re.match(r'^[ |]*"([^"]+)"\s*=\s*(.+?)\s*$',line)
        if not stack or not prop or prop[1] not in keys:
            continue
        value=prop[2]
        if re.fullmatch(r'0x[0-9a-fA-F]+|[0-9]+',value):
            value=int(value,16 if value.startswith('0x') else 10)
        else:
            value=value.strip('"')
        stack[-1][1][prop[1]]=value
    return roots

def tree(target=None):
    best=None
    for label,flags in [('USBHost',('-a','-r','-c','IOUSBHostDevice')),
                        ('USB-tekst',('-r','-c','IOUSBHostDevice')),
                        ('USBDevice',('-a','-r','-c','IOUSBDevice'))]:
        try:
            raw=run('/usr/sbin/ioreg',*flags,'-l','-w','0')
            roots=plistlib.loads(raw) if '-a' in flags else text_tree(raw)
            d=phone(roots,target)
            names=interfaces(d)
            print(label,'iPhone herkend. Netwerkinterfaces:',len(names))
            if names:
                return d
            if best is None:
                best=d
        except RegistryError as err:
            print(label,str(err))
        except Exception as err:
            print(label,'uitlezen mislukt',type(err).__name__)
    if best is not None:
        return best
    raise RegistryError("Geen unieke overeenkomst met de USB-iPhone")

def counters(name, text):
    rows=[line.split() for line in text.splitlines() if line.strip()]
    header=next(r for r in rows if "Ibytes" in r and "Obytes" in r)
    for r in rows:
        if r[0].rstrip("*")==name and len(r)>3 and r[2].startswith("<Link#"):
            return tuple(int(r[header.index(k)]) for k in ("Ibytes","Obytes"))
    raise ValueError()

def sample(names):
    return {name:counters(name,run("/usr/sbin/netstat","-ibn","-I",name).decode())
            for name in names}

def stable(a,b):
    return (a.get("IORegistryEntryID") is not None and
            all(a.get(k)==b.get(k) for k in ("IORegistryEntryID","USB Serial Number",
                "bConfigurationValue","kUSBCurrentConfiguration")) and interfaces(a)==interfaces(b))

def main():
    with closing(local()) as s:
        devices=mux(s,"ListDevices")["DeviceList"]
    wired=[r['Properties'].get('SerialNumber') for r in devices
           if r['Properties'].get('ConnectionType')=='USB']
    if len(wired)!=1 or not norm(wired[0]):
        print("Sluit één ontgrendelde USB-iPhone aan.")
        return 2
    before=tree(wired[0])
    names=interfaces(before)
    ctrl=sum(n.get("bInterfaceClass")==2 and n.get("bInterfaceSubClass")==13
             for n in walk([before]))
    print("NCM-besturingsinterfaces:",ctrl,"gekoppelde netwerkinterfaces:",len(names))
    device=match(before,devices)
    if device is None:
        print("Geen unieke USBMux-koppeling met dezelfde iPhone vastgesteld.")
        return 2
    print("Dezelfde iPhone via USBMux gevonden. Meting duurt ongeveer 10 seconden.",flush=True)
    successes=0
    traffic=False
    for _ in range(5):
        with closing(local()) as s:
            if not query(s,device):
                break
            first=sample(names)
            time.sleep(2)
            last=sample(names)
            if not lockdown(s):
                break
            successes+=2
            for name in names:
                rx,tx=(a-b for a,b in zip(last[name],first[name]))
                if min(rx,tx)<0:
                    raise ValueError()
                print(name,"ontvangen",rx,"verzonden",tx,"bytes")
                traffic |= rx>0 and tx>0
    if not stable(before,tree(wired[0])):
        print("USB-apparaat of interface gewijzigd. Meting ongeldig.")
        return 2
    print("Bevestigde Lockdown-antwoorden via USBMux:",successes)
    if successes and traffic:
        print("Tijdens de USBMux-proef liep op dezelfde iPhone NCM-verkeer in beide richtingen.")
    else:
        print("Gelijktijdig verkeer niet aangetoond. Ook een stil netwerk kan beschikbaar zijn.")
    print("CarKit, authenticatie en projectie zijn niet getest.")
    return 0 if successes and traffic else 2

if __name__=="__main__":
    if sys.platform!="darwin":
        sys.exit("Alleen voor een Mac met rechtstreeks aangesloten iPhone.")
    try:
        sys.exit(main())
    except (OSError,ValueError,TypeError,KeyError,IndexError,StopIteration,subprocess.SubprocessError) as err:
        sys.exit("Meting onvolledig bij "+err.__class__.__name__+". Controleer kabel, ontgrendeling en Xcode.")
