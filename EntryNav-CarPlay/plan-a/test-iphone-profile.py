"""Replay only USB topology through the Linux matcher. No phone or USB I/O."""
import json
from pathlib import Path
import subprocess
import tempfile

base=Path(__file__).resolve().parent
profile=json.loads((base/'iphone-usb-20261227.json').read_text(encoding='utf-8-sig'))
assert profile['active']==1
expected={5:[(2,135,5,134),(4,136,6,0)],6:[(3,136,6,135),(5,137,7,0)]}
with tempfile.TemporaryDirectory() as work:
    binary=Path(work)/'profile'
    flags=subprocess.check_output(['pkg-config','--cflags','libusb-1.0'],text=True).split()
    subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-ffunction-sections',
                    '-Wl,--gc-sections','-Iupstream',*flags,'../linux/cp_usb.c',
                    'test-iphone-profile.c','-o',binary],cwd=base,check=True)
    assert [c['config'] for c in profile['configurations']]==list(range(1,7))
    for cfg in profile['configurations']:
        number=cfg['config']
        rows=cfg['interfaces']
        values=[number,len(rows)]
        for row in rows:
            values.extend([row['number'],row['alt'],*row['classes'],len(row['endpoints'])])
            for endpoint in row['endpoints']:
                values.extend(endpoint)
        data=' '.join(map(str,values))
        result=subprocess.check_output([binary],input=data,text=True)
        found=[tuple(map(int,line.split())) for line in result.splitlines()]
        assert found==expected.get(number,[]),(number,found)
        print('Configuratie',number,'NCM',found or 'geen')
    print('PASS 6 configuraties, 4 kandidaatkanalen, geen automatische keuze')
