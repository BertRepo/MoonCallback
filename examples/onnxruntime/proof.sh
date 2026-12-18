#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p _build
work=$(mktemp -d "$PWD/_build/proof.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
bash build.sh "$work"
export LD_LIBRARY_PATH="$PWD/../../.tools/ort/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NN_MODEL="$PWD/../../.tools/image-demo/model.onnx"
python3 -I - "$work" <<'PY'
import json, os, pathlib, subprocess, sys

work = pathlib.Path(sys.argv[1])
worker = work / 'native/debug/build/example/onnx-image-batch/onnx-image-batch.exe'
tensor = work / 'zero.f32'
tensor.write_bytes(bytes(3 * 224 * 224 * 4))
stop = work / 'stop'
for cancel in (False, True):
    if cancel:
        stop.touch()
    run = subprocess.run([worker], env=dict(os.environ, NN_INPUT=str(tensor), NN_STOP=str(stop)),
                         stdout=subprocess.PIPE, text=True, check=True,
                         timeout=int(os.environ.get('NN_PROOF_TIMEOUT', '240')))
    print(run.stdout, end='', flush=True)
    events = [json.loads(line) for line in run.stdout.splitlines()]
    assert len(events) == (2 if cancel else 3), events
    trace, stats = events[-2:]
    assert trace['foreignThread'] is True and trace['callbackThread'] != trace['ownerThread'], trace
    assert trace['sourceCleared'] is True and trace['inferenceOk'] is True, trace
    assert stats['accepted'] == 1 and stats['postResult'] == stats['pending'] == stats['rejected'] == 0, stats
    assert stats['cancelled'] is cancel and stats['ownerHandled'] is (not cancel), stats
    assert (stats['delivered'], stats['discarded']) == ((0, 1) if cancel else (1, 0)), stats
    if not cancel:
        result = events[0]
        assert all(result[k] == trace[k] for k in ('foreignThread', 'callbackThread', 'ownerThread')), result
        top = result['top']
        assert len(top) == len({item['index'] for item in top}) == 5, top
        assert all(0 <= item['index'] < 1000 and 0 < item['score'] <= 1 for item in top), top
        assert top == sorted(top, key=lambda item: -item['score']), top
print('RunAsync: copied result delivered once, cancelled result discarded once')
PY
