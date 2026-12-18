"""Loopback image host. Pillow/NumPy preprocess only; inference is the native worker."""
import base64, io, json, os, pathlib, subprocess, threading, time, uuid, shutil
WORKERS=[]
SERVER=None
SHUTTING_DOWN=False
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from PIL import Image, ImageOps, UnidentifiedImageError
import numpy as np
ROOT = pathlib.Path(__file__).resolve().parents[2]
ASSETS = ROOT / '.tools/image-demo'
WORKER = ROOT / 'examples/onnxruntime/_build/native/debug/build/example/onnx-image-batch/onnx-image-batch.exe'
RUNS = ASSETS / 'runs'
LABELS = []
BATCHES = {}
LOCK = threading.Lock()

def stop_workers():
    global SHUTTING_DOWN
    with LOCK:
        SHUTTING_DOWN = True
        for batch in BATCHES.values():
            if not batch['finished']:
                batch['stopped'] = True
                (RUNS / batch['id'] / 'stop').touch()
        return tuple(WORKERS)


def preprocess(raw, output):
    with Image.open(io.BytesIO(raw)) as im:
        if im.width * im.height > 24000000:
            raise ValueError('图片超过2400万像素，请缩小后重试')
        im = ImageOps.exif_transpose(im).convert('RGB')
        w, h = im.size
        # Bound extreme aspect ratios before allocating resized pixels.
        # The center 224/256 fraction equals short-edge resize(256)+center-crop(224).
        side=min(w,h)*224/256
        box=((w-side)/2,(h-side)/2,(w+side)/2,(h+side)/2)
        im=im.resize((224,224),Image.Resampling.BILINEAR,box=box)
        a = np.asarray(im, dtype=np.float32)/255
        a = (a-np.array([.485,.456,.406],dtype=np.float32))/np.array([.229,.224,.225],dtype=np.float32)
        a.transpose(2,0,1).astype('<f4').tofile(output)

def run(batch, files):
    try:
        run_items(batch,files)
    finally:
        with LOCK:
            batch['finished']=True
            for item in batch['items']:
                if item['state'] in ('queued','running'): item['state']='stopped' if batch['stopped'] else 'error'

def run_items(batch, files):
    folder = RUNS / batch['id']; folder.mkdir(exist_ok=True)
    stop = folder/'stop'
    for i, item in enumerate(files):
        with LOCK:
            if batch['stopped']: break
            batch['items'][i]['state']='running'
        try:
            tensor = folder/f'{i}.f32'
            preprocess(base64.b64decode(item['data'], validate=True), tensor)
            arguments = ['env', 'LD_LIBRARY_PATH=.tools/ort/lib', 'NN_MODEL=.tools/image-demo/model.onnx',
                         'NN_INPUT='+tensor.relative_to(ROOT).as_posix(), 'NN_STOP='+stop.relative_to(ROOT).as_posix(),
                         'timeout','--kill-after=2s','55s', WORKER.relative_to(ROOT).as_posix()]
            if os.name=='nt':
                distro=os.environ.get('NN_WSL_DISTRO')
                arguments=['wsl.exe', *(['-d',distro] if distro else []), '--cd', str(ROOT), '--exec', *arguments]
            started=time.monotonic()
            process=subprocess.Popen(arguments, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,encoding='utf-8',errors='replace')
            stdout, stderr=process.communicate(timeout=60)
            events=[json.loads(line) for line in stdout.splitlines() if line.startswith('{')]
            (folder/f'{i}.json').write_text(json.dumps({'events':events,'stderr':stderr,'returncode':process.returncode},ensure_ascii=False,indent=2))
            if process.returncode: raise ValueError(stderr[-600:] or '原生推理进程失败')
            result=next((e for e in events if 'top' in e or 'error' in e),None)
            if result and 'error' in result: raise ValueError(result['error'])
            with LOCK:
                if not batch['stopped']:
                    if not result: raise ValueError('未收到owner识别结果')
                    result['top']=[dict(t,label=LABELS[t['index']]) for t in result['top']]
                    batch['items'][i].update(state='done',result=result,ms=round((time.monotonic()-started)*1000),proof=events[-1])
        except Exception as exc:
            if 'process' in locals() and process.poll() is None:
                process.kill(); process.communicate()
            with LOCK:
                if not batch['stopped']:
                    message='无法解码这张图片，请换用有效的 JPEG、PNG 或 WebP 图片。' if isinstance(exc,UnidentifiedImageError) else str(exc)
                    batch['items'][i].update(state='error',error=message)
        # Tensor is derived user data; never retain it after this image settles.
        if 'tensor' in locals() and tensor.resolve().parent==folder.resolve():
            tensor.unlink(missing_ok=True)
        with LOCK:
            if not batch['stopped']: batch['completed']+=1
    with LOCK:
        batch['finished']=True
        for item in batch['items']:
            if item['state'] in ('queued','running'):item['state']='stopped'

class Handler(BaseHTTPRequestHandler):
    def send(self,status,data,kind='application/json; charset=utf-8'):
        body=json.dumps(data,ensure_ascii=False).encode() if not isinstance(data,bytes) else data
        self.send_response(status);self.send_header('Content-Type',kind);self.send_header('Content-Length',len(body));self.send_header('Cache-Control','no-store');self.end_headers();self.wfile.write(body)
    def do_GET(self):
        path=self.path.split('?')[0]
        if path=='/favicon.ico': return self.send(204,b'','image/x-icon')
        if path=='/': return self.send(200,(pathlib.Path(__file__).parent/'index.html').read_bytes(),'text/html; charset=utf-8')
        if path=='/sample.jpg': return self.send(200,(ASSETS/'grace_hopper.jpg').read_bytes(),'image/jpeg')
        if path.startswith('/api/batch/'):
            with LOCK:
                batch=BATCHES.get(path.rsplit('/',1)[-1])
                body=json.dumps(batch or {'error':'批次不存在'},ensure_ascii=False).encode()
            return self.send(200 if batch else 404,body)
        self.send(404,{'error':'未找到页面'})
    def do_POST(self):
        try:
            port = self.server.server_port
            hosts = (f'127.0.0.1:{port}', f'localhost:{port}')
            if port == 80: hosts += ('127.0.0.1', 'localhost')
            if self.headers.get('Host') not in hosts:return self.send(403,{'error':'只接受本地主机请求'})
            if self.headers.get('Origin') not in (None, *('http://'+host for host in hosts)):return self.send(403,{'error':'只接受本地页面请求'})
            length=int(self.headers.get('Content-Length','0'))
            if not 0<length<=30000000:raise ValueError('单批请求须为1至30000000字节')
            data=json.loads(self.rfile.read(length))
            if self.path=='/api/shutdown':
                stop_workers()
                threading.Thread(target=SERVER.shutdown).start()
                self.send(200,{'stopping':True})
                return
            if self.path=='/api/batch':
                files=data['files']
                if not 1<=len(files)<=32:raise ValueError('每批请选择1至32张图片')
                batch={'id':uuid.uuid4().hex,'stopped':False,'finished':False,'completed':0,'items':[{'name':str(f['name'])[:200],'state':'queued'} for f in files]}
                worker=threading.Thread(target=run,args=(batch,files))
                with LOCK:
                    if SHUTTING_DOWN:raise ValueError('服务正在停止')
                    if sum(not b['finished'] for b in BATCHES.values())>=4:raise ValueError('后台仍在收尾，请稍后再试')
                    for old_id in list(BATCHES):
                        if len(BATCHES)<8:break
                        if BATCHES[old_id]['finished']:
                            owned=RUNS/old_id
                            if owned.resolve().parent==RUNS.resolve() and len(old_id)==32:
                                shutil.rmtree(owned,ignore_errors=True)
                            del BATCHES[old_id]
                    (RUNS/batch['id']).mkdir()
                    WORKERS[:]=[w for w in WORKERS if w.is_alive()]
                    worker.start()
                    WORKERS.append(worker)
                    BATCHES[batch['id']]=batch
                return self.send(200,{'id':batch['id']})
            if self.path=='/api/stop':
                with LOCK:
                    batch=BATCHES[data['id']];batch['stopped']=True
                    folder=RUNS/batch['id'];folder.mkdir(exist_ok=True);(folder/'stop').touch()
                return self.send(200,{'stopped':True})
            self.send(404,{'error':'接口不存在'})
        except Exception as exc:self.send(400,{'error':str(exc)})

if __name__=='__main__':
    RUNS.mkdir(exist_ok=True)
    LABELS = [line.strip().split(' ', 1)[1] for line in (ASSETS/'synset.txt').read_text(encoding='utf-8').splitlines()]
    SERVER=ThreadingHTTPServer(('127.0.0.1',int(os.environ.get('NN_PORT','4187'))),Handler)
    url=f'http://127.0.0.1:{SERVER.server_port}'
    print('MoonCallback 图片识别: '+url,flush=True)
    if os.environ.get('NN_OPEN_BROWSER')=='1':
        import webbrowser
        webbrowser.open(url)
    try:SERVER.serve_forever()
    finally:
        for worker in stop_workers():worker.join()
        SERVER.server_close()
