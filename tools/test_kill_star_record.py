from build_windows import ROOT, BIN, BUILD, run
import subprocess
import tempfile

flags = ['-DGLFW_INCLUDE_NONE', '-DGLFW_INCLUDE_VULKAN', '-DCIMGUI_NO_EXPORT']
for folder in ['glfw/include', 'thermite/include', 'thermite/src', '.tools/Vulkan-Headers/include']:
    flags += ['-I', str(ROOT / folder)]
exe = BUILD / 'kill_star_record_test.exe'
run([BIN / 'x86_64-w64-mingw32-clang.exe', '-std=gnu11', '-O1', '-static', *flags,
     ROOT / 'tests/kill_star_record_test.c', ROOT / 'app/src/game/game_record.c',
     ROOT / 'app/src/game/record_favorite.c', ROOT / 'thermite/src/util/tdarray.c',
     BUILD / 'app_src_external_quickjs-ng_quickjs-amalgam.c.o', '-lwinmm', '-o', exe])
with tempfile.TemporaryDirectory() as folder:
    result = subprocess.run([str(exe)], cwd=folder, capture_output=True, text=True, timeout=10)
    assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)
    print(result.stdout)
