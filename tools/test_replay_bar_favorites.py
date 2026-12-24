from build_windows import ROOT, BIN, BUILD, run

flags = ['-DGLFW_INCLUDE_NONE', '-DGLFW_INCLUDE_VULKAN', '-DCIMGUI_NO_EXPORT']
for folder in ['glfw/include', 'thermite/include', 'thermite/src', '.tools/Vulkan-Headers/include']:
    flags += ['-I', str(ROOT / folder)]
exe = BUILD / 'replay_bar_favorites_test.exe'
run([BIN / 'x86_64-w64-mingw32-clang.exe', '-std=gnu11', '-O1', '-static',
     '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections', *flags,
     ROOT / 'tests/replay_bar_favorites_test.c', '-o', exe])
print(run([exe]))
