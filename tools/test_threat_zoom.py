from build_windows import ROOT, BIN, BUILD, run
import subprocess
import tempfile

BUILD.mkdir(parents=True, exist_ok=True)
flags = ['-DGLFW_INCLUDE_NONE', '-DGLFW_INCLUDE_VULKAN', '-DCIMGUI_NO_EXPORT', '-DSETTINGS_VERSION="1.3"']
for folder in ['glfw/include', 'thermite/include', 'thermite/src', '.tools/Vulkan-Headers/include']:
    flags += ['-I', str(ROOT / folder)]
exe = BUILD / 'threat_zoom_test.exe'
run([BIN / 'x86_64-w64-mingw32-clang.exe', '-std=gnu11', '-O2', '-static', *flags,
     ROOT / 'tests/threat_zoom_test.c', ROOT / 'app/src/game/threat_zoom.c',
     ROOT / 'thermite/src/util/tdarray.c', '-o', exe])
print(run([exe]))
exe = BUILD / 'native_preferences_test.exe'
run([BIN / 'x86_64-w64-mingw32-clang.exe', '-std=gnu11', '-O1', '-static', *flags,
     ROOT / 'tests/native_preferences_test.c', ROOT / 'app/src/game/native_preferences.c',
     ROOT / 'app/src/game/user_settings.c', ROOT / 'app/src/game/replay_appearance.c',
     ROOT / 'app/src/external/mongoose.c', '-ffunction-sections', '-fdata-sections',
     '-Wl,--gc-sections', '-lws2_32', '-o', exe])
with tempfile.TemporaryDirectory(prefix='zoom-preferences-', dir=BUILD) as sandbox:
    result = subprocess.run([str(exe)], cwd=sandbox, check=True, capture_output=True, text=True)
    print(result.stdout)
