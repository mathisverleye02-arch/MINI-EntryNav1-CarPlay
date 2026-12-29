"""Offline, only synthetic ioreg, netstat and local protocol data."""
from pathlib import Path
import runpy, plistlib, struct, socket
m=runpy.run_path(str(Path(__file__).with_name('mini-mac-usb.py')))
node={'idVendor':1452,'idProduct':4776,'IORegistryEntryID':47,'USB Serial Number':'AB-CD',
      'IORegistryEntryChildren':[{'bInterfaceClass':2,'bInterfaceSubClass':13,
       'IORegistryEntryChildren':[{'BSD Name':'en7'}]}]}
rows=[{'DeviceID':5,'Properties':{'SerialNumber':'abcd','ConnectionType':'USB'}}]
assert m['phone']([node,node]) is node
assert m['interfaces'](node)=={'en7':None}
raw=b'''    +-o iPhone@001  <class IOUSBHostDevice, id 0x54, registered>
      | "idVendor" = 1452
      | "idProduct" = 4777
      | "USB Serial Number" = "AB-CD"
      +-o USB Interface  <class IOUSBHostInterface, id 0x55, registered>
        | "bInterfaceClass" = 2
        | "bInterfaceSubClass" = 13
        | "bInterfaceNumber" = 4
        +-o interface  <class Network, id 0x56, registered>
            "BSD Name" = "en8"
      +-o other  <class Network, id 0x57, registered>
          "BSD Name" = "en9"'''
g=m['tree'].__globals__
old=g['run']
g['run']=lambda *args:b'invalid' if '-a' in args else raw
fallback=m['tree']('abcd')
assert m['interfaces'](fallback)=={'en8':4}
assert fallback['IORegistryEntryID']==84 and m['match'](fallback,rows)==5
try:
    m['tree']('different')
except m['RegistryError']:
    pass
else:
    raise AssertionError('unmatched phone selected')
g['run']=old
print("PASS alternate product, text fallback, unrelated adapter excluded")
assert m['match'](node,rows)==5
assert m['match'](node,rows*2) is None
assert m['match'](dict(node,**{'USB Serial Number':'other'}),rows) is None
assert not m['stable'](node,dict(node,IORegistryEntryID=48))
assert not m['stable'](node,dict(node,IORegistryEntryChildren=[]))
assert m['match'](node,[{'DeviceID':5,'Properties':{'SerialNumber':'abcd','ConnectionType':'Network'}}]) is None
output="""Name Mtu Network Address Ipkts Ierrs Ibytes Opkts Oerrs Obytes Coll
en0 1500 <Link#3> xx 2 0 999 3 0 999 0
en7 1500 <Link#5> xx 2 0 201 3 0 302 0"""
assert m['counters']('en7',output)==(201,302)
class Test:
    def __init__(self):
        self.data=b''
        self.sent=0
    def sendall(self,b):
        if not self.sent:
            q=plistlib.loads(b[16:])
            assert q['MessageType']=='Connect' and q['PortNumber']==socket.htons(62078)
            x=plistlib.dumps({'Number':0})
            self.data=struct.pack('<4I',len(x)+16,1,8,1)+x
        else:
            assert plistlib.loads(b[4:])['Request']=='QueryType'
            x=plistlib.dumps({'Type':'com.apple.mobile.lockdown'})
            self.data=struct.pack('>I',len(x))+x
        self.sent+=1
    def recv(self,n):
        n=min(n,7)
        b,self.data=self.data[:n],self.data[n:]
        return b
s=Test()
assert m['query'](s,5) and m['lockdown'](s) and s.sent==3
print("PASS USB-only match, ambiguity, interface isolation, reconnect, byte counters, fragmented Lockdown replies")
from contextlib import redirect_stdout
from io import StringIO
from types import SimpleNamespace
class Dummy:
    def close(self): pass
def trial(delta,change=False,end=True):
    pair=iter([node,dict(node,IORegistryEntryID=48) if change else node])
    samples=iter([{'en7':(10,20)},{'en7':(10+delta[0],20+delta[1])}]*5)
    m['main'].__globals__.update(tree=lambda target:next(pair),local=Dummy,
        mux=lambda *args:{'DeviceList':rows},query=lambda *args:True,
        sample=lambda names:next(samples),lockdown=lambda s:end,time=SimpleNamespace(sleep=lambda _:None))
    with redirect_stdout(StringIO()) as log:
        result=m['main']()
    assert 'AB-CD' not in log.getvalue()
    return result
assert trial((30,20))==0
assert trial((0,0))==trial((4,0))==trial((0,4))==2
assert trial((30,20),change=True)==trial((30,20),end=False)==2
try:
    trial((-1,30))
except ValueError:
    pass
else:
    raise AssertionError('counter reset')
print("PASS bidirectional, idle, unidirectional, disconnect, failed final query, counter reset")
