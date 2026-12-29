from pathlib import Path
import runpy, io, contextlib
from types import SimpleNamespace
m=runpy.run_path(str(Path(__file__).with_name("Mac-test.py")))
def check(events,success):
    p=SimpleNamespace(stdin=io.StringIO(),stdout=io.StringIO(events),wait=lambda timeout:0)
    m["usb"]["sample"]=lambda names:{'en2':(12,21)}
    with contextlib.redirect_stdout(io.StringIO()) as log:
        try:
            a,b=m["measure"](p,"private-id",["en2"])
        except RuntimeError:
            assert not success
            return
    assert success and a==b and p.stdin.getvalue()=="private-id\n++"
    assert "private-id" not in log.getvalue()
check("MAC_OPEN\nprivate-id\nMAC_AA00\n",True)
check("MAC_OPEN\n",False)
check("MAC_AA00\n",False)
check("MAC_OPEN\nMAC_OPEN\nMAC_AA00\n",False)
print("PASS Mac gates, no ID in output, missing AA00, out-of-order, duplicate")
def interrupted(expired):
    p=SimpleNamespace(stdin=io.StringIO(),stdout=io.StringIO(
        "MAC_OPEN\niAP2 link bevestigd\nTestprofiel geaccepteerd\n"),wait=lambda timeout:-9)
    with contextlib.redirect_stdout(io.StringIO()) as log:
        try:
            m['measure'](p,'private-id',[],SimpleNamespace(is_set=lambda:expired))
        except RuntimeError as err:
            assert ('125 seconden' in str(err))==expired
        else:
            raise AssertionError('missing failure')
    assert 'profiel geaccepteerd' in log.getvalue() and 'Procescode: -9' in log.getvalue()
    assert 'private-id' not in log.getvalue()
interrupted(True)
interrupted(False)
print("PASS Mac last stage, process termination and 125 s timeout distinguished")
from unittest.mock import patch,MagicMock
import subprocess
def fail_tree(target):
    raise ValueError()
rows=[dict(Properties=dict(ConnectionType='USB',SerialNumber='AB-CD')),
      dict(Properties=dict(ConnectionType='Network',SerialNumber='network'))]
m['usb'].update(tree=fail_tree,local=MagicMock,mux=lambda *args:dict(DeviceList=rows))
p=MagicMock()
p.stdin=io.StringIO()
p.stdout=io.StringIO('MAC_OPEN\nMAC_AA00\n')
p.wait.return_value=0
p.__enter__.return_value=p
with patch.object(subprocess,'Popen',return_value=p),contextlib.redirect_stdout(io.StringIO()) as log:
    m['car']('offline')
assert 'ValueError' in log.getvalue() and 'certificaatvraag bevestigd' in log.getvalue()
assert 'AB-CD' not in log.getvalue() and p.stdin.getvalue()=='AB-CD\n++'
rows.append(rows[0])
with contextlib.redirect_stdout(io.StringIO()):
    try:
        m['get_target']()
    except RuntimeError as err:
        assert '2 USB' in str(err)
    else:
        raise AssertionError('multiple devices')
print("PASS ioreg ValueError, USB-only fallback, multiple devices rejected")
