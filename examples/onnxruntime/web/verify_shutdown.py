"""Exercise graceful shutdown while an actual batch worker is active (Windows)."""
import base64,json,os,pathlib,socket,time,urllib.request
if not __debug__: raise SystemExit('Run verification without Python -O')
PORT=int(os.environ.get('NN_PORT','4187'))
if not 1<=PORT<=65535:raise SystemExit('Set NN_PORT to the actual listening port (1-65535)')
BASE=f'http://127.0.0.1:{PORT}'
ROOT=pathlib.Path(__file__).resolve().parents[3]
D=ROOT/'.tools/image-demo'
body=json.dumps({'files':[{'name':'shutdown.jpg','data':base64.b64encode((D/'grace_hopper.jpg').read_bytes()).decode()}]*32}).encode()
req=urllib.request.Request(BASE+'/api/batch',body,{'Content-Type':'application/json'})
with urllib.request.urlopen(req,timeout=10) as response:id=json.load(response)['id']
# Wait until tensor exists: the worker has preprocessed and is entering native execution.
end=time.monotonic()+15
while time.monotonic()<end:
    if (D/'runs'/id/'0.f32').exists():break
    time.sleep(.01)
else:raise AssertionError('active worker did not start')
start=time.monotonic()
shutdown=urllib.request.Request(BASE+'/api/shutdown',b'{}',{'Content-Type':'application/json'})
with urllib.request.urlopen(shutdown,timeout=10) as response:assert json.load(response)['stopping']
while time.monotonic()-start<65:
    with socket.socket() as sock:
        sock.settimeout(5)
        try: sock.connect(('127.0.0.1',PORT))
        except ConnectionRefusedError: break
        except TimeoutError: continue
    time.sleep(.1)
else:raise AssertionError('port remains open')
logs=list((D/'runs'/id).glob('*.json'))
assert logs,'worker did not settle/log'
events=[]
cancelled=False
for log in logs:
    worker=json.loads(log.read_text(encoding='utf-8'))
    assert worker['returncode']==0,worker
    records=worker['events']
    diag,summary=records[-2:]
    assert diag['inferenceOk'] and diag['sourceCleared'] and diag['foreignThread'],diag
    assert diag['callbackThread']!=diag['ownerThread'],diag
    assert summary['accepted']==1 and summary['postResult']==summary['rejected']==summary['pending']==0,summary
    if summary['cancelled']:
        assert len(records)==2 and not summary['ownerHandled'],records
        assert summary['delivered']==0 and summary['discarded']==1,summary
        cancelled=True
    events.extend(records)
assert cancelled,'shutdown did not capture a cancelled native callback; inspect logs/timing'
assert not list((D/'runs'/id).glob('*.f32')),'input tensor left behind'
report={'batch':id,'shutdownSeconds':round(time.monotonic()-start,2),'portClosed':True,'nativeEvents':events,'stopMethod':'POST /api/shutdown; waited for port close'}
print(json.dumps(report,ensure_ascii=False,indent=2))
