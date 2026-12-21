"""Pinned official artifacts. Run with Python 3 on Windows or Linux; no inference here."""
import hashlib, pathlib, time, urllib.error, urllib.request
ROOT=pathlib.Path(__file__).resolve().parents[2]
D=ROOT/'.tools/image-demo'; D.mkdir(parents=True,exist_ok=True)
ORT=ROOT/'.tools/ort'; ORT.mkdir(parents=True,exist_ok=True)
REV='c5cae0f1942c8d7727372c7b1f6b485aa39e4421'
FILES=[
 (ORT/'sdk.tgz','https://github.com/microsoft/onnxruntime/releases/download/v1.20.1/onnxruntime-linux-x64-1.20.1.tgz','67db4dc1561f1e3fd42e619575c82c601ef89849afc7ea85a003abbac1a1a105'),
 (D/'model.onnx',f'https://media.githubusercontent.com/media/onnx/models/{REV}/validated/vision/classification/squeezenet/model/squeezenet1.1-7.onnx','1eeff551a67ae8d565ca33b572fc4b66e3ef357b0eb2863bb9ff47a918cc4088'),
 (D/'synset.txt',f'https://raw.githubusercontent.com/onnx/models/{REV}/validated/vision/classification/synset.txt','acf75ef0abe89694b19056e0796401068b459c457baa30335f240c7692857355'),
 (D/'grace_hopper.jpg','https://raw.githubusercontent.com/matplotlib/matplotlib/v3.10.0/lib/matplotlib/mpl-data/sample_data/grace_hopper.jpg','a8ca6d734765703b09728ab47fe59f473d93ae3967fc24c7c0288c3c7adb7130'),
 (D/'MODEL-LICENSE',f'https://raw.githubusercontent.com/onnx/models/{REV}/LICENSE','cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30'),
]


def download(url):
    request = urllib.request.Request(url, headers={'User-Agent': 'MoonCallback-local-demo'})
    for attempt in range(3):
        try:
            with urllib.request.urlopen(request, timeout=180) as response:
                return response.read()
        except (urllib.error.URLError, TimeoutError) as error:
            if attempt == 2 or getattr(error, 'code', 500) < 500:
                raise
            time.sleep(2 ** attempt)


for path, url, expected in FILES:
    if path.exists() and hashlib.sha256(path.read_bytes()).hexdigest() == expected:
        print('verified', path.name, flush=True)
        continue
    print('download', path.name, flush=True)
    content = download(url)
    actual = hashlib.sha256(content).hexdigest()
    if actual != expected:
        raise RuntimeError(f'{path.name}: SHA256 mismatch {actual}')
    path.write_bytes(content)
