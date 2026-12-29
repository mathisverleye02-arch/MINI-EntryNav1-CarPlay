from pathlib import Path
import io, plistlib, zipfile, wave, array
try:
    from PIL import Image
except ImportError:
    Image=None

root=Path(__file__).resolve().parent
with zipfile.ZipFile(root.parent/'MINIProef2.zip') as archive:
    assert archive.testzip() is None
    def read(path):
        data=archive.read('MINIProef2/'+path)
        assert data==(root/path).read_bytes()
        return data
    p=plistlib.loads(read('MINIProef2.xcodeproj/project.pbxproj'))
    obj=p['objects']
    project=obj[p['rootObject']]
    target=obj[project['targets'][0]]
    for parent in (project,target):
        configs=obj[parent['buildConfigurationList']]['buildConfigurations']
        assert {obj[c]['name'] for c in configs}=={'Debug','Release'}
    paths={obj[obj[f]['fileRef']]['path'] for phase in target['buildPhases'] for f in obj[phase]['files']}
    assert paths=={'MINIProef.swift','A.wav','B.wav','A.png','B.png'}
    assert plistlib.loads(read('Info.plist'))['UIBackgroundModes']==['audio']
    swift=read('MINIProef.swift').decode()
    for cmd in ('play','pause','togglePlayPause','nextTrack','previousTrack','stop'):
        assert 'bind(center.'+cmd+'Command,' in swift
    read('LEESMIJ.md')
    read('Meting.html')
    assert plistlib.loads(read('Info.plist'))['CFBundleShortVersionString']=='2.0'
    assert 'CADisplayLink' in swift and 'MPMediaItemPropertyArtwork' in swift
    assert '[1, 2, 5, 10, 15, 30]' in swift
    print('ZIP, projectreferenties, plist en zes commandoregistraties gecontroleerd')
    for key,count,hz in [('A',1,440),('B',2,740)]:
        png=read(key+'.png')
        if Image:
            image=Image.open(io.BytesIO(png))
            image.load()
            assert image.size==(640,640)
        else:
            import struct
            assert png.startswith(b'\x89PNG\r\n\x1a\n') and struct.unpack('>II',png[16:24])==(640,640)
            print('Alleen PNG-formaat en afmetingen gecontroleerd zonder Pillow')
        with wave.open(io.BytesIO(read(key+'.wav'))) as w:
            rate=w.getframerate()
            assert w.getnchannels()==1 and w.getsampwidth()==2 and w.getnframes()==4*rate
            a=array.array('h',w.readframes(w.getnframes()))
        assert 3100<max(map(abs,a))<=3200
        starts=[i for i in range(1,len(a)) if a[i-1]<=0<a[i]]
        peaks=[i for i,t in enumerate(starts) if i==0 or t-starts[i-1]>rate/10]
        assert len(peaks)==count
        assert abs(len(starts)/count/0.24-hz)<5
        print(key,count,'piep(en)',hz,'Hz, 4 seconden, hoes 640x640')
