from build_windows import ROOT, BIN, BUILD, run

BUILD.mkdir(parents=True, exist_ok=True)
flags = ['-DGLFW_INCLUDE_NONE', '-DGLFW_INCLUDE_VULKAN', '-DCIMGUI_NO_EXPORT']
for folder in ['glfw/include', 'thermite/include', 'thermite/src', '.tools/Vulkan-Headers/include']:
    flags += ['-I', str(ROOT / folder)]
exe = BUILD / 'replay_restart_test.exe'
run([BIN / 'x86_64-w64-mingw32-clang.exe', '-std=gnu11', '-O1', '-static', *flags,
     ROOT / 'tests/replay_restart_test.c', ROOT / 'app/src/game/native_shortcuts.c',
     ROOT / 'thermite/src/util/tdarray.c', '-o', exe])
print(run([exe]))
