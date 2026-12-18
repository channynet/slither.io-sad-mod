"""Check scoped UI styling and food rendering without a game connection."""
from build_windows import ROOT, BIN, BUILD, run
flags=['-DGLFW_INCLUDE_NONE','-DGLFW_INCLUDE_VULKAN','-DCIMGUI_NO_EXPORT']
for folder in ['glfw/include','thermite/include','thermite/src','.tools/Vulkan-Headers/include']:
    flags+=['-I',str(ROOT/folder)]
objects=[]
for name,source in [('no_mod_theme_test','tests/no_mod_theme_test.c'),('no_mod_imgui','app/src/ui/no_mod_theme.c')]:
    obj=BUILD/(name+'.o')
    run([BIN/'x86_64-w64-mingw32-clang.exe','-std=gnu11','-O1','-ffunction-sections','-fdata-sections',*flags,'-c',ROOT/source,'-o',obj])
    objects.append(obj)
objects += [BUILD/f'app_src_cimgui_imgui_{name}.cpp.o' for name in ['imgui','imgui_draw','imgui_tables','imgui_widgets','imgui_demo']]
objects += [BUILD/'app_src_cimgui_cimgui.cpp.o']
exe=BUILD/'no_mod_theme_test.exe'
run([BIN/'x86_64-w64-mingw32-clang++.exe','-static','-Wl,--gc-sections',*objects,'-limm32','-o',exe])
print(run([exe]))
exe=BUILD/'food_appearance_test.exe'
run([BIN/'x86_64-w64-mingw32-clang.exe','-std=gnu11','-O1','-static',*flags,
     '-ffunction-sections','-fdata-sections','-Wl,--gc-sections',
     ROOT/'tests/food_appearance_test.c',ROOT/'app/src/rendering/fd_renderer.c','-o',exe])
print(run([exe]))
