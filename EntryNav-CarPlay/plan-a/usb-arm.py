"""Build a standalone ARM RAM disk using only the installed Debian test kernel."""
import lzma, re, stat, sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent))
import cpio_ram as ram

kernel, = Path('db/files/boot').glob('vmlinuz-*')
if kernel.read_bytes()!=Path('vmlinuz').read_bytes():
    raise RuntimeError('Testkernel komt niet overeen')
version=kernel.name[8:]
tree=Path('db/files/usr/lib/modules')/version/'kernel'
modules={p.name[:-6].replace('-','_'):p for p in tree.rglob('*.ko.xz')}
loaded=[]
def include(name):
    name=name.replace('-','_')
    if name in loaded:
        return
    data=lzma.decompress(modules[name].read_bytes())
    if name in ('ci_hdrc_tegra','phy_tegra_usb'):
        for target in (('udc','ehci') if name=='ci_hdrc_tegra' else ('usb-phy',)):
            alias='nvidia,tegra20-'+target
            if alias.encode() not in data:
                raise RuntimeError('Geen Tegra 20-vermelding voor '+alias)
            print('MODULE',name,alias)
    for dep in re.search(rb'\x00depends=([^\x00]*)',data)[1].decode().split(','):
        if dep:
            include(dep)
    ram.entry('mods/'+name,stat.S_IFREG|0o400,data)
    loaded.append(name)

combined=sys.argv[3:]==['--combined']
for d in (('cfg','mods') if combined else ('dev','sys','proc','cfg','mods')):
    ram.entry(d,stat.S_IFDIR|0o755)
if not combined:
    ram.entry('dev/console',stat.S_IFCHR|0o600,b'',5,1)
ram.entry('usb-av' if combined else 'init',stat.S_IFREG|0o700,Path(sys.argv[1]).read_bytes())
for m in ('roles','phy_tegra_usb','ci_hdrc_tegra','libcomposite','usb_f_acm','cdc_acm',
          'usb_f_ncm','cdc_ncm','dummy_hcd'):
    include(m)
ram.entry('usb-order',stat.S_IFREG|0o400,('\n'.join(loaded)+'\n').encode())
ram.save(sys.argv[2])
