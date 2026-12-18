"""Real native integration checks, against a running loopback application."""
import base64,json,os,pathlib,time,urllib.request
ROOT=pathlib.Path(__file__).resolve().parents[2]
ASSETS=ROOT/'.tools/image-demo'
if not __debug__: raise SystemExit('Run verification without Python -O')
PORT=int(os.environ.get('NN_PORT','4187'))
if not 1<=PORT<=65535:raise SystemExit('Set NN_PORT to the actual listening port (1-65535)')
BASE=f'http://127.0.0.1:{PORT}'

def request(path,data=None):
    req=urllib.request.Request(BASE+path,None if data is None else json.dumps(data).encode(),{'Content-Type':'application/json'})
    with urllib.request.urlopen(req,timeout=10) as response:return json.load(response)

def wait(id):
    deadline=time.monotonic()+40
    while time.monotonic()<deadline:
        batch=request('/api/batch/'+id)
        if batch['finished']:return batch
        time.sleep(.1)
    raise AssertionError('batch timeout')

sample=base64.b64encode((ASSETS/'grace_hopper.jpg').read_bytes()).decode()
image={'name':'公开肖像.jpg','data':sample}
mixed=request('/api/batch',{'files':[{'name':'损坏.jpg','data':base64.b64encode(b'bad image').decode()},image]})['id']
b=wait(mixed)
assert b['completed']==2 and b['items'][0]['state']=='error' and b['items'][1]['state']=='done',b
result=b['items'][1]['result']; proof=b['items'][1]['proof']
assert result['foreignThread'] and result['callbackThread']!=result['ownerThread']
assert proof['ownerHandled'] and proof['delivered']==1 and proof['postResult']==0
assert len(result['top'])==5 and all(0<=t['score']<=1 for t in result['top'])
old=request('/api/batch',{'files':[image]*32})['id']
request('/api/stop',{'id':old})
new=request('/api/batch',{'files':[dict(image,name='新批次.jpg')]})['id']
new_batch=wait(new); old_batch=wait(old)
assert old!=new and old_batch['stopped'] and old_batch['completed']==0,old_batch
assert new_batch['completed']==1 and new_batch['items'][0]['name']=='新批次.jpg' and new_batch['items'][0]['state']=='done',new_batch

# proof.sh exercises deterministic cancellation without relying on HTTP timing.
report={'imageBatch':mixed,'top1':result['top'][0],'callbackThread':result['callbackThread'],'ownerThread':result['ownerThread'],'ownerProof':proof,'stoppedBatch':old,'newBatch':new,'oldCompleted':old_batch['completed'],'newCompleted':new_batch['completed']}
print(json.dumps(report,ensure_ascii=False,indent=2))
