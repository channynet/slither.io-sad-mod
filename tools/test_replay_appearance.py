from build_windows import ROOT, BIN, BUILD, run
import subprocess
import tempfile
flags=['-DGLFW_INCLUDE_NONE','-DGLFW_INCLUDE_VULKAN','-DSETTINGS_VERSION="1.3"']
for folder in ['glfw/include','thermite/include','thermite/src','.tools/Vulkan-Headers/include']:
    flags+=['-I',str(ROOT/folder)]
exe=BUILD/'replay_appearance_test.exe'
run([BIN/'x86_64-w64-mingw32-clang.exe','-std=gnu11','-O1','-static',*flags,
     ROOT/'tests/replay_appearance_test.c',ROOT/'app/src/game/replay_appearance.c',
     ROOT/'app/src/game/user_settings.c',ROOT/'app/src/game/native_preferences.c',
     ROOT/'app/src/external/mongoose.c','-lws2_32','-o',exe])
with tempfile.TemporaryDirectory(dir=BUILD,prefix='appearance-test-') as sandbox:
    result=subprocess.run([str(exe),str(BUILD/'appearance-sample.bin')],cwd=sandbox,capture_output=True,text=True)
    print(result.stdout,result.stderr)
    result.check_returncode()
