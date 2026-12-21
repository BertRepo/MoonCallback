"""Prepare one local image or tensor and display the database query result."""
import argparse
import json
import os
from pathlib import Path
import runpy
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parents[1] / '.tools'
ASSETS = TOOLS / 'image-demo'
WORKER = HERE / '_build/native/debug/build/example/pipeline/pipeline.exe'


def classify(source, database, stop=None):
    with tempfile.TemporaryDirectory(dir=HERE / '_build') as tmp:
        tensor = source.resolve()
        if source.suffix != '.f32':
            tensor = Path(tmp) / 'source.f32'
            preprocess = runpy.run_path(str(HERE.parent / 'onnxruntime/web/server.py'))['preprocess']
            preprocess(source.read_bytes(), tensor)
        env = dict(os.environ, PIPE_SOURCE=str(source.resolve()), PIPE_DB=str(database),
                   PIPE_URL=tensor.as_uri(), NN_INPUT=str(Path(tmp) / 'staged.f32'),
                   NN_MODEL=str(ASSETS / 'model.onnx'), NN_STOP=str(stop or Path(tmp) / 'stop'),
                   LD_LIBRARY_PATH=os.pathsep.join(filter(None, [str(TOOLS / 'ort/lib'),
                                                                os.getenv('LD_LIBRARY_PATH')])))
        return subprocess.run([WORKER], env=env, capture_output=True, text=True, timeout=240)


def display(source, database, stop=None):
    labels = (ASSETS / 'synset.txt').read_text(encoding='utf-8').splitlines()
    if len(labels) != 1000 or not all(line.strip() for line in labels):
        raise ValueError('Expected 1000 nonempty ImageNet labels')
    result = classify(source, database, stop)
    if result.returncode:
        raise SystemExit(result.stderr + result.stdout)
    events = [json.loads(line) for line in result.stdout.splitlines()]
    if events[-1]['cancelled']:
        print('Cancelled before save')
    else:
        for item in events[0]['top']:
            print(f"{item['score']:7.2%}  {labels[item['index']]}")


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('database', type=Path)
    parser.add_argument('--stop', type=Path, help='skip saving if this file exists before dispatch')
    args = parser.parse_args()
    display(args.source, args.database, args.stop)
