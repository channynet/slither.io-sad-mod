"""Link the real game callback; no game server or GUI is started."""
from build_windows import ROOT, BIN, BUILD, run

obj=BUILD/'connection_isolation_test.o'
exe=BUILD/'connection_isolation_test.exe'
flags=['-DGLFW_INCLUDE_NONE','-DGLFW_INCLUDE_VULKAN','-DCIMGUI_NO_EXPORT']
for folder in ['glfw/include','thermite/include','thermite/src','.tools/Vulkan-Headers/include']:
    flags+=['-I',str(ROOT/folder)]
run([BIN/'x86_64-w64-mingw32-clang.exe','-std=gnu11','-O1',*flags,
     '-c',ROOT/'tests/connection_isolation_test.c','-o',obj])
link=(BUILD/'link.rsp').read_text(encoding='utf-8')
main=(BUILD/'app_src_main.c.o').as_posix()
assert main in link
lines=[line for line in link.replace(main,obj.as_posix()).splitlines()
       if 'thermite_src_core_tentry.c.o' not in line]
lines[-1]='"'+exe.as_posix()+'"'
rsp=BUILD/'connection_isolation_test.rsp'
rsp.write_text('\n'.join(lines),encoding='utf-8')
run([BIN/'x86_64-w64-mingw32-clang++.exe','@'+str(rsp)])
print(run([exe]))
