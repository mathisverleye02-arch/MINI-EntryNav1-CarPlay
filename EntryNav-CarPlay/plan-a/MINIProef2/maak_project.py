"""Rebuild the local Xcode project and diagnostic signals. Python 3 + Pillow."""
from pathlib import Path
import math, struct, wave, plistlib, zipfile
from PIL import Image, ImageDraw

root = Path(__file__).resolve().parent
for key, freq, starts, bg in [('A',440,[0.15],'#00465c'),('B',740,[0.15,0.55],'#84264a')]:
    image = Image.new("RGB",(640,640),bg)
    pen = ImageDraw.Draw(image)
    if key == 'A':
        pen.line([(173,444),(320,104),(467,444)],fill='white',width=52,joint='curve')
        pen.line([(223,334),(417,334)],fill='white',width=48)
    else:
        pen.line([(218,105),(218,445)],fill='white',width=52)
        for y in (105,275):
            pen.rounded_rectangle((192,y,450,y+170),radius=83,outline='white',width=46)
            pen.rectangle((194,y,280,y+45),fill='white')
            pen.rectangle((194,y+125,280,y+170),fill='white')
    for x in ([320] if key=='A' else [269,371]):
        pen.ellipse((x-28,505,x+28,561),fill='#b5ffe1')
    image.save(root/(key+'.png'))
    rate=44100
    pcm=bytearray(4*rate*2)
    for start in starts:
        for i in range(int(rate*0.24)):
            env=min(1,i/880,(rate*0.24-i)/880)
            val=round(3200*env*math.sin(2*math.pi*freq*i/rate))
            struct.pack_into('<h',pcm,2*(round(start*rate)+i),val)
    with wave.open(str(root/(key+'.wav')),'wb') as audio:
        audio.setparams((1,2,rate,0,'NONE','not compressed'))
        audio.writeframes(pcm)

name='MINIProef2'
proj=root/(name+'.xcodeproj')
proj.mkdir(exist_ok=True)
info=dict(CFBundleName='$(PRODUCT_NAME)',CFBundleDisplayName='MINI Proef 2',
          CFBundleExecutable='$(EXECUTABLE_NAME)',CFBundleIdentifier='$(PRODUCT_BUNDLE_IDENTIFIER)',
          CFBundleInfoDictionaryVersion='6.0',CFBundlePackageType='APPL',
          CFBundleShortVersionString='2.0',CFBundleVersion='2',UILaunchScreen={},
          UIBackgroundModes=['audio'],UIApplicationSceneManifest=dict(UIApplicationSupportsMultipleScenes=False),
          UISupportedInterfaceOrientations=['UIInterfaceOrientationPortrait'])
(root/'Info.plist').write_bytes(plistlib.dumps(info))
objects={}
def ref(n):
    return f'{n:024X}'
def add(n,kind,**props):
    objects[ref(n)]=dict(isa=kind,**props)
    return ref(n)
files=['MINIProef.swift','A.wav','B.wav','A.png','B.png']
for i,path in enumerate(files):
    kind={'swift':'sourcecode.swift','wav':'audio.wav','png':'image.png'}[path.split('.')[-1]]
    add(20+i,'PBXFileReference',path=path,lastKnownFileType=kind,sourceTree='<group>')
    add(30+i,'PBXBuildFile',fileRef=ref(20+i))
add(4,'PBXFileReference',path=name+'.app',explicitFileType='wrapper.application',sourceTree='BUILT_PRODUCTS',includeInIndex='0')
add(5,'PBXGroup',children=[ref(4)],name='Products',sourceTree='<group>')
add(6,'PBXFileReference',path='Info.plist',lastKnownFileType='text.plist.xml',sourceTree='<group>')
add(3,'PBXGroup',children=[ref(i) for i in (20,21,22,23,24,6,5)],sourceTree='<group>')
for i,(kind,ids) in enumerate([('Sources',[30]),('Frameworks',[]),('Resources',[31,32,33,34])]):
    add(7+i,'PBX'+kind+'BuildPhase',files=[ref(j) for j in ids],buildActionMask='2147483647',runOnlyForDeploymentPostprocessing='0')
for i,cfg in enumerate(['Debug','Release']):
    add(12+i,'XCBuildConfiguration',name=cfg,buildSettings=dict(SDKROOT='iphoneos',
        IPHONEOS_DEPLOYMENT_TARGET='16.0',CLANG_ENABLE_MODULES='YES',
        SWIFT_OPTIMIZATION_LEVEL=['-Onone','-O'][i],SWIFT_ACTIVE_COMPILATION_CONDITIONS=['DEBUG',''][i]))
    add(14+i,'XCBuildConfiguration',name=cfg,buildSettings=dict(SWIFT_VERSION='5.0',
        CODE_SIGN_STYLE='Automatic',TARGETED_DEVICE_FAMILY='1',PRODUCT_NAME='$(TARGET_NAME)',
        INFOPLIST_FILE='Info.plist',PRODUCT_BUNDLE_IDENTIFIER='local.plana.MINIProef19F7.v2',
        SUPPORTED_PLATFORMS='iphoneos iphonesimulator',SUPPORTS_MACCATALYST='NO'))
for i in [10,11]:
    add(i,'XCConfigurationList',buildConfigurations=[ref(12+(i-10)*2+j) for j in range(2)],
        defaultConfigurationIsVisible='0',defaultConfigurationName='Release')
add(2,'PBXNativeTarget',name=name,productName=name,productReference=ref(4),
    productType='com.apple.product-type.application',buildConfigurationList=ref(11),
    buildPhases=[ref(7),ref(8),ref(9)],buildRules=[],dependencies=[])
add(1,'PBXProject',buildConfigurationList=ref(10),compatibilityVersion='Xcode 14.0',
    developmentRegion='nl',knownRegions=['nl','Base'],mainGroup=ref(3),productRefGroup=ref(5),
    projectDirPath='',projectRoot='',targets=[ref(2)])
project=dict(archiveVersion='1',classes={},objectVersion='56',objects=objects,rootObject=ref(1))
(proj/'project.pbxproj').write_bytes(plistlib.dumps(project,sort_keys=False))
with zipfile.ZipFile(root.parent/'MINIProef2.zip','w',zipfile.ZIP_DEFLATED) as z:
    for f in files+['Info.plist','MINIProef2.xcodeproj/project.pbxproj','LEESMIJ.md','Meting.html']:
        z.write(root/f,name+'/'+f)
