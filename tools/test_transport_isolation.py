from build_windows import ROOT, BIN, BUILD, run

for name in ['transport_isolation','network_pump']:
    exe=BUILD/f'{name}_test.exe'
    run([BIN/'x86_64-w64-mingw32-clang.exe','-std=gnu11','-O1','-static',
         '-D_WIN32_WINNT=0x0A00',ROOT/f'tests/{name}_test.c',
         ROOT/'app/src/external/mongoose.c','-lws2_32','-o',exe])
    print(run([exe]))
