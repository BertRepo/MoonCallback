import json
from pathlib import Path
import sqlite3
import struct
import tempfile
from classify import classify

with tempfile.TemporaryDirectory(dir='_build') as tmp:
    folder = Path(tmp)
    db = folder / 'results.db'
    source = folder / "test ' #.f32"
    stop = folder / 'stop'
    saved = []
    for value in (0., 1., None):
        if value is None:
            stop.touch()
        else:
            source.write_bytes(struct.pack('<f', value) * (3 * 224 * 224))
        run = classify(source, db, stop)
        assert run.returncode == 0, run
        events = [json.loads(line) for line in run.stdout.splitlines()]
        print(run.stdout, end='')
        trace, stats = events[-2:]
        assert trace['foreignThread'] and trace['callbackThread'] != trace['ownerThread']
        assert trace['inferenceOk'] and trace['sourceCleared']
        assert stats['pending'] == stats['errors'] == 0 and stats['accepted'] > 1
        assert stats['accepted'] == stats['delivered'] + stats['discarded']
        assert stats['cancelled'] is (value is None) and stats['discarded'] == int(value is None)
        if value is None:
            assert len(events) == 2
        else:
            top = events[0]['top']
            assert len(top) == len({t['index'] for t in top}) == 5
            assert all(0 <= t['index'] < 1000 and 0 < t['score'] <= 1 for t in top)
            assert top == sorted(top, key=lambda t: -t['score'])
            saved.append((str(source.resolve()), top))
    assert saved[0][1] != saved[1][1]
    for path, target, error in [(folder / 'missing.f32', db, 'libcurl:'),
                                (source, folder, 'SQLite:')]:
        run = classify(path, target)
        assert run.returncode != 0 and error in run.stderr, run
    source.write_bytes(b'short')
    run = classify(source, db)
    assert run.returncode != 0 and 'received 5' in run.stdout and 'RunAsync' not in run.stderr, run
    with sqlite3.connect(db) as con:
        rows = con.execute('SELECT source, top FROM predictions ORDER BY id')
        assert [(name, json.loads(top)) for name, top in rows] == saved
    print('Pipeline OK: two distinct predictions persisted, late result discarded, three errors checked')
