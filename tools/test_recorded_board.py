"""Exercise the actual recorder and callback, then read its file with the replay server."""
from build_windows import ROOT, BIN, BUILD, run
import subprocess
import sys
import tempfile
from pathlib import Path

obj = BUILD / 'recorded_board_test.o'
exe = BUILD / 'recorded_board_test.exe'
flags = ['-DGLFW_INCLUDE_NONE', '-DGLFW_INCLUDE_VULKAN', '-DCIMGUI_NO_EXPORT']
for folder in ['glfw/include', 'thermite/include', 'thermite/src', '.tools/Vulkan-Headers/include']:
    flags += ['-I', str(ROOT / folder)]
run([BIN / 'x86_64-w64-mingw32-clang.exe', '-std=gnu11', '-O1', *flags,
     '-c', ROOT / 'tests/recorded_board_test.c', '-o', obj])
link = (BUILD / 'link.rsp').read_text(encoding='utf-8')
lines = [line for line in link.replace((BUILD / 'app_src_main.c.o').as_posix(), obj.as_posix()).splitlines()
         if 'thermite_src_core_tentry.c.o' not in line]
lines[-1] = '"' + exe.as_posix() + '"'
rsp = BUILD / 'recorded_board_test.rsp'
rsp.write_text('\n'.join(lines), encoding='utf-8')
run([BIN / 'x86_64-w64-mingw32-clang++.exe', '@' + str(rsp)])
with tempfile.TemporaryDirectory() as folder:
    result = subprocess.run([str(exe)], cwd=folder, capture_output=True, text=True, timeout=20)
    print(result.stdout, end='')
    if result.returncode:
        raise RuntimeError(f'{result.returncode}: {result.stderr}')
    sys.path.insert(0, str(ROOT.parent / 'slither-server/runtime'))
    from game_record import Recording
    rec = Recording(next(Path(folder, 'recordings').glob('*.slrec')))
    assert rec.food_sector == 480
    assert [tuple(p) for t,p in rec.food_events] == [
        (102,15,12,20,35,6,16), (70,16,12,3,23,44,21,7,64,80,25),
        (102,16,12,42,69,4,18), (102,16,12,55,60,4,17),
        (60,16,12,42,69,0,50), (60,16,12,55,60,0,50), (99,16,12,23,44), (119,16,12)]
    print('PASS: initial food, sector, spawn, abbreviated packets, eating, removal, unload, visible on seek')
    assert rec.complete and len(rec.boards) == 1 and rec.board_mscps == 300
    assert rec.boards[0][1][:6] == b'l\1\0\1\1\xf4'
    assert b'recorded' in rec.boards[0][1] and b'other' in rec.boards[0][1]
    print('PASS: native recording read by Python with exact leaderboard payload')
