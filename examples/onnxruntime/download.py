"""Pinned official artifacts. Run with Python 3 on Windows or Linux; no inference here."""
import base64, hashlib, json, pathlib, urllib.request
ROOT=pathlib.Path(__file__).resolve().parents[2]
D=ROOT/'.tools/image-demo'; D.mkdir(parents=True,exist_ok=True)
ORT=ROOT/'.tools/ort'; ORT.mkdir(parents=True,exist_ok=True)
REV='c5cae0f1942c8d7727372c7b1f6b485aa39e4421'
FILES=[
 (ORT/'sdk.tgz','https://github.com/microsoft/onnxruntime/releases/download/v1.20.1/onnxruntime-linux-x64-1.20.1.tgz','67db4dc1561f1e3fd42e619575c82c601ef89849afc7ea85a003abbac1a1a105',False),
 (D/'model.onnx',f'https://media.githubusercontent.com/media/onnx/models/{REV}/validated/vision/classification/squeezenet/model/squeezenet1.1-7.onnx','1eeff551a67ae8d565ca33b572fc4b66e3ef357b0eb2863bb9ff47a918cc4088',False),
 (D/'synset.txt',f'https://api.github.com/repos/onnx/models/contents/validated/vision/classification/synset.txt?ref={REV}','acf75ef0abe89694b19056e0796401068b459c457baa30335f240c7692857355',True),
 (D/'grace_hopper.jpg','https://api.github.com/repos/matplotlib/matplotlib/contents/lib/matplotlib/mpl-data/sample_data/grace_hopper.jpg?ref=v3.10.0','a8ca6d734765703b09728ab47fe59f473d93ae3967fc24c7c0288c3c7adb7130',True),
 (D/'MODEL-LICENSE',f'https://api.github.com/repos/onnx/models/contents/LICENSE?ref={REV}','cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30',True),
]
for path,url,expected,api in FILES:
    if path.exists() and (not expected or hashlib.sha256(path.read_bytes()).hexdigest()==expected):
        print('verified',path.name,flush=True); continue
    print('download',path.name,flush=True)
    req=urllib.request.Request(url,headers={'User-Agent':'MoonCallback-local-demo','Accept':'application/vnd.github+json' if api else '*/*'})
    with urllib.request.urlopen(req,timeout=180) as response:content=response.read()
    if api:content=base64.b64decode(json.loads(content)['content'])
    actual=hashlib.sha256(content).hexdigest()
    if expected and actual!=expected:raise RuntimeError(f'{path.name}: SHA256 mismatch {actual}')
    path.write_bytes(content)
print('Official CPU SDK/model/sample ready; SHA256 verified.',flush=True)
