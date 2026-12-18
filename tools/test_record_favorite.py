"""Native menu star storage interoperates with the GUI without changing recording data."""
from build_windows import ROOT, BIN, BUILD, run
from pathlib import Path
import json
import subprocess
import sys
import tempfile

sys.path.insert(0, str(ROOT.parent / 'slither-server/runtime'))
import record_favorites

exe = BUILD / 'record_favorite_test.exe'
run([BIN / 'x86_64-w64-mingw32-clang.exe', '-std=gnu11', '-O1', '-static',
     ROOT / 'tests/record_favorite_test.c', ROOT / 'app/src/game/record_favorite.c',
     BUILD / 'app_src_external_quickjs-ng_quickjs-amalgam.c.o', '-lwinmm', '-o', exe])

with tempfile.TemporaryDirectory() as folder:
    def client(*args, ok=True):
        result = subprocess.run([str(exe), *args], cwd=folder, text=True, capture_output=True, timeout=10)
        assert result.returncode == (0 if ok else 2), result.stderr
        return result.stdout.strip()

    assert client() == '|0'
    client('toggle', ok=False)
    root = Path(folder, 'recordings')
    root.mkdir()
    old, latest = '20261212-120000.slrec', '20261213-120000.slrec'
    (root / old).write_bytes(b'older recording')
    (root / latest).write_bytes(b'latest recording')
    marks = {latest: {'star': True, 'memo': '한글 메모', 'kills': [[2.5, 'victim']]},
             old: {'star': True, 'memo': 'older memo'}}
    marks_path = root / 'marks.json'
    marks_path.write_text(json.dumps(marks, ensure_ascii=False), encoding='utf-8')
    original = marks_path.read_bytes()
    assert client() == latest + '|1'
    assert client('toggle') == latest + '|0'
    assert client() == latest + '|0'  # persisted across native restart, overrides legacy true
    assert record_favorites.apply(root, marks)
    assert marks[latest] == {'star': False, 'memo': '한글 메모', 'kills': [[2.5, 'victim']]}
    record_favorites.set_star(root, latest, True)
    assert client() == latest + '|1'
    assert client('switch', old) == old + '|0'  # new current game replaces startup choice
    assert client('toggle') == latest + '|0'
    archive = root / 'archive/2026-12-13'
    archive.mkdir(parents=True)
    (root / latest).rename(archive / latest)
    record_favorites.apply(root, marks)
    assert not marks[latest]['star']  # archive keeps same key
    assert marks_path.read_bytes() == original
    assert (archive / latest).read_bytes() == b'latest recording'
    client('kill', latest)
    assert record_favorites.apply(root, marks)
    assert record_favorites.kill_indices(marks, latest, [(2, 'first'), (8, 'second'), (10, 'later')]) == {0, 1}
    assert not marks[latest]['star']
    assert marks[latest]['memo'] == '한글 메모'
    assert not record_favorites.apply(root, marks)
    assert (archive / latest).read_bytes() == b'latest recording'
    # Saving failure must not report success or silently change the star state.
    (root / 'stars' / (old + '.star')).mkdir()
    client('toggle', ok=False)
    print('PASS: newest record, legacy stars, add/remove/restart, GUI sync, memo preservation, archive, save failure')
