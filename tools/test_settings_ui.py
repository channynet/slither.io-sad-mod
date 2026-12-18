"""Render the real settings and exercise moved controls in an isolated client.

Inputs are queued inside the test-only ImGui build. No desktop clicks are sent.
Screenshots and settings are written under build/settings-ui-check.
"""
from pathlib import Path
import json, os, re, shutil, subprocess
from build_windows import ROOT, BIN, BUILD, run

OUT=ROOT/'build/settings-ui-check'
OUT.mkdir(exist_ok=True)
shutil.copytree(ROOT/'app/res',OUT/'app/res',dirs_exist_ok=True)
flags=['-std=gnu11','-O1','-DGLFW_INCLUDE_NONE','-DGLFW_INCLUDE_VULKAN',
       '-DCGLM_FORCE_DEPTH_ZERO_TO_ONE','-DCIMGUI_NO_EXPORT',
       '-DAPP_VERSION="UI-check"','-DSETTINGS_VERSION="1.3"']
for folder in ['glfw/include','thermite/include','thermite/src','.tools/Vulkan-Headers/include',
               'app/src','app/src/ui','app/src/network']:
    flags+=['-I',str(ROOT/folder)]

main=(ROOT/'app/src/main.c').read_text(encoding='utf-8')
main='#include <assert.h>\n#include <external/stb/stb_image_write.h>\n'+main
probe=r'''
static int test_frame, test_changes;
static ImVec2 test_pos;
static bool test_found;
bool ui_test_checkbox(const char* label,bool* value) {
  bool changed=igCheckbox(label,value);
  const char* match=getenv("CHECK_LABEL");
  if(match && *match && strstr(label,match)) {
    ImVec2 pos;igGetItemRectMin(&pos);
    test_pos=(ImVec2){pos.x+10,pos.y+10};test_found=true;
    if(changed) test_changes++;
  }
  return changed;
}
void ui_test_input(void) {
  ImGuiIO* io=igGetIO_Nil();
  ImGuiIO_AddFocusEvent(io,true);
  if(test_found) {
    ImGuiIO_AddMousePosEvent(io,test_pos.x,test_pos.y);
    ImGuiIO_AddMouseButtonEvent(io,0,test_frame==20);
  }
}
'''
main=main.replace('void tinput(tenv* env) {',probe+'\nvoid tinput(tenv* env) {')
main=main.replace('  head_face_init(env);',r'''  head_face_init(env);
  glfwHideWindow(env->wnd->handle);
  glfwSetWindowSize(env->wnd->handle,atoi(getenv("CHECK_WIDTH")),atoi(getenv("CHECK_HEIGHT")));
  usr->usrs.ui_font_size=1;
  native_prefs.gpu_saving=false;native_prefs.no_mod_visuals=false;
  native_prefs.team_status=false;native_prefs.team_skin_enabled=false;
  native_prefs.death_freeze=false;native_prefs.team_panel=false;
  usr->gdata.curr_screen=atoi(getenv("CHECK_SCREEN"));
''')
main=main.replace('void trender(tenv* env) {',r'''void trender(tenv* env) {
  if(env->ctx->capture_ready) {
    const char* match=getenv("CHECK_LABEL");
    assert(!match || !*match || (test_found && test_changes==1));
    tcontext* c=env->ctx;
    for(int i=0;i<c->capture_w*c->capture_h;i++) {
      unsigned char* p=c->capture_pixels+i*4;
      if(c->capture_bgra) {unsigned char t=p[0];p[0]=p[2];p[2]=t;}
      p[3]=255;
    }
    assert(stbi_write_png("preview.png",c->capture_w,c->capture_h,4,c->capture_pixels,c->capture_w*4));
    free(c->capture_pixels);c->capture_pixels=NULL;c->capture_ready=false;
    native_preferences_tick(&env->usr->usrs,true);
    env->config.running=false;return;
  }
  if(++test_frame==40) env->ctx->capture_request=true;
''')
for call in ['native_shortcuts(env);','ntl_frame(env);','ntl_tag_server_tick(env);',
             'tag_share_tick(env);','auto_update_startup();']:
    main=main.replace(call,'')
main=re.sub(r'server_status_menu\([^;]+;', 'server_status_menu(false);',main)
settings=(ROOT/'app/src/ui/settings.c').read_text(encoding='utf-8')
settings=re.sub(r'igBeginTabItem\("([^"]+)",NULL,0\)',
  lambda m:f'igBeginTabItem("{m[1]}",NULL,strcmp(getenv("CHECK_TAB"),"{m[1]}")==0 ? ImGuiTabItemFlags_SetSelected : 0)',settings)
ntl=(ROOT/'app/src/network/ntl.c').read_text(encoding='utf-8')
pos=ntl.index('void ntl_display_settings(')
ntl=ntl[:pos]+'bool ui_test_checkbox(const char*,bool*);\n'+ntl[pos:].replace('igCheckbox(','ui_test_checkbox(')
imgui=(ROOT/'app/src/imgui_setup.c').read_text(encoding='utf-8')
imgui=imgui.replace('  igNewFrame();','  extern void ui_test_input(void);\n  ui_test_input();\n  igNewFrame();')
units=[('main',main,'app_src_main.c.o'),('settings',settings,'app_src_ui_settings.c.o'),
       ('ntl',ntl,'app_src_network_ntl.c.o'),('imgui_setup',imgui,'app_src_imgui_setup.c.o')]
link=(BUILD/'link.rsp').read_text(encoding='utf-8')
for name,source,obj in units:
    (OUT/f'{name}.c').write_text(source,encoding='utf-8')
    run([BIN/'x86_64-w64-mingw32-clang.exe',*flags,'-c',OUT/f'{name}.c','-o',OUT/f'{name}.o'])
    link=link.replace((BUILD/obj).as_posix(),(OUT/f'{name}.o').as_posix())
link='\n'.join(link.splitlines()[:-1]+['"'+(OUT/'SettingsCheck.exe').as_posix()+'"'])
(OUT/'link.rsp').write_text(link,encoding='utf-8')
run([BIN/'x86_64-w64-mingw32-clang++.exe','@'+str(OUT/'link.rsp')])
cases=[('General',1280,800,'','',3),('Display',1280,800,'','',3),
       ('Team',1280,800,'Use one skin','team_skin_enabled',3),
       ('Performance',1280,800,'GPU saving mode','gpu_saving',3),
       ('Gameplay',800,600,'Freeze on death','death_freeze',3),
       ('Performance',800,600,'','',3),('Main',1280,800,'','',0),('Skins',1280,800,'','',1)]
for tab,width,height,label,key,screen in cases:
    name=f'{tab}-{width}'
    (OUT/'native-settings.json').write_text(json.dumps({'version':2,'fullscreen':False,
        'render_scale':0,'frame_cap':0,'team_panel':False,'team_status':False}),encoding='utf-8')
    env=dict(os.environ,SLITHER_DATA_DIR=str(OUT),SLITHER_SKIP_UPDATE_ONCE='1',
             CHECK_WIDTH=str(width),CHECK_HEIGHT=str(height),CHECK_TAB=tab,
             CHECK_LABEL=label,CHECK_SCREEN=str(screen))
    env.pop('SLITHER_AUTOPLAY',None)
    with (OUT/f'{name}.log').open('w',encoding='utf-8') as log:
        subprocess.run([str(OUT/'SettingsCheck.exe')],cwd=OUT,env=env,stdout=log,stderr=log,
                       timeout=45,check=True)
    if key:
        saved=json.loads((OUT/'native-settings.json').read_text(encoding='utf-8'))
        assert saved[key] is True,(name,key,saved.get(key))
    (OUT/'preview.png').replace(OUT/f'{name}.png')
    print('PASS actual render and moved control:',name,flush=True)
