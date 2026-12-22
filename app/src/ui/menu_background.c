#include "menu_background.h"
#include "menu_background_image.h"
#include "../user.h"
#include "../game/native_preferences.h"
#include "../platform/compat.h"
#include <external/stb/stb_image.h>
#include <errno.h>
#ifdef _WIN32
#include <commdlg.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#elif defined(__APPLE__)
#include "../platform/mac_dialog.h"
#endif

typedef struct {
  const char* path;
  texture* image;
  VkDescriptorSet descriptor;
  bool reset;
  char message[192];
} background_slot;

static background_slot menu={.path=BACKGROUND_PATH}, game={.path=GAME_BACKGROUND_PATH};
static background_slot* choosing;

static void replace(tenv* env, background_slot* slot, texture* next, VkDescriptorSet descriptor) {
  if(slot==&game) renderer_game_background(env->usr->r,env->ctx,next);
  else {
    vkQueueWaitIdle(env->ctx->queue);
    if(slot->descriptor) igImplVulkan_RemoveTexture(slot->descriptor);
  }
  if(slot->image) destroy_texture(env->ctx,slot->image);
  slot->image=next;
  slot->descriptor=descriptor;
}

// Only commit the saved file after decoding and uploading the replacement.
static void load_background(tenv* env, background_slot* slot, FILE* file, bool save) {
  int width,height;
  size_t length;
  unsigned char* pixels;
  unsigned char* bytes=read_image(file,&length,&pixels,&width,&height);
  if(!bytes) {
    snprintf(slot->message,sizeof(slot->message),"%s",save ?
      "Choose a PNG, JPG or BMP up to 16 MB and 4096 pixels per side." :
      "Could not read the saved background. Select the image again.");
    return;
  }
  texture* next=create_rgba_texture(env->ctx,pixels,width,height);
  stbi_image_free(pixels);
  VkDescriptorSet descriptor=VK_NULL_HANDLE;
  if(next && slot==&menu) descriptor=igImplVulkan_AddTexture(env->usr->r->linear_sampler,
      next->view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  if(!next || (slot==&menu && !descriptor)) {
    snprintf(slot->message,sizeof(slot->message),"Could not display the image. Choose a smaller image.");
  } else if(save && !save_image(slot->path,bytes,length)) {
    snprintf(slot->message,sizeof(slot->message),"Could not save the image. Keeping the previous background.");
  } else {
    replace(env,slot,next,descriptor);
    if(save) snprintf(slot->message,sizeof(slot->message),"Background saved.");
    free(bytes);
    return;
  }
  if(descriptor) igImplVulkan_RemoveTexture(descriptor);
  if(next) destroy_texture(env->ctx,next);
  free(bytes);
}

#ifdef _WIN32
// The native dialog runs outside the frame loop so the game continues servicing the socket.
static HANDLE picker;
static wchar_t selected[32768];
static DWORD WINAPI pick_image(void* owner) {
  OPENFILENAMEW dialog={0};
  dialog.lStructSize=sizeof(dialog);
  dialog.hwndOwner=(HWND)owner;
  dialog.lpstrFilter=L"Images (PNG, JPG, BMP)\0*.png;*.jpg;*.jpeg;*.bmp\0\0";
  dialog.lpstrFile=selected;
  dialog.nMaxFile=sizeof(selected)/sizeof(*selected);
  dialog.lpstrTitle=choosing==&game ? L"Choose game background" : L"Choose menu background";
  dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
  selected[0]=0;
  if(GetOpenFileNameW(&dialog)) return 0;
  selected[0]=0;
  return CommDlgExtendedError();
}
#elif defined(__APPLE__)
static char selected[4096];
static bool picker_done;
static void picked(const char* path) {
  snprintf(selected,sizeof(selected),"%s",path ? path : "");
  picker_done=true;
}
#endif

static void choose_background(tenv* env, background_slot* slot) {
  if(choosing) return;
  choosing=slot;
#ifdef _WIN32
  picker=CreateThread(NULL,0,pick_image,glfwGetWin32Window(env->wnd->handle),0,NULL);
  if(picker) return;
#elif defined(__APPLE__)
  picker_done=false;
  mac_choose_image_async(slot==&game ? "Choose game background" : "Choose menu background",picked);
  return;
#endif
  choosing=NULL;
  snprintf(slot->message,sizeof(slot->message),"Could not open the file picker.");
}

void menu_background_prepare(tenv* env) {
  // Swap before building this frame's draw lists, never while an old draw list refers to the image.
  background_slot* slots[]={&menu,&game};
  for(int i=0;i<2;i++) {
    background_slot* slot=slots[i];
    if(!slot->reset) continue;
    slot->reset=false;
    replace(env,slot,NULL,VK_NULL_HANDLE);
  }
  if(!choosing) return;
#ifdef _WIN32
  if(WaitForSingleObject(picker,0)!=WAIT_OBJECT_0) return;
  DWORD error=0;
  GetExitCodeThread(picker,&error);
  CloseHandle(picker);
  picker=NULL;
  if(error) snprintf(choosing->message,sizeof(choosing->message),"Could not open the file picker.");
  else if(*selected) load_background(env,choosing,_wfopen(selected,L"rb"),true);
#elif defined(__APPLE__)
  if(!picker_done) return;
  if(*selected) load_background(env,choosing,fopen(selected,"rb"),true);
#endif
  choosing=NULL;
}

void menu_background_init(tenv* env) {
  FILE* file=fopen(menu.path,"rb");
  if(file) load_background(env,&menu,file,false);
  file=fopen(game.path,"rb");
  if(file) load_background(env,&game,file,false);
}

void menu_background_destroy(tenv* env) {
#ifdef _WIN32
  if(picker) CloseHandle(picker);
#endif
  if(game.image) replace(env,&game,NULL,VK_NULL_HANDLE);
  if(menu.image) replace(env,&menu,NULL,VK_NULL_HANDLE);
}

void menu_background_draw(tenv* env) {
  if(native_prefs.no_mod_visuals && env->usr->gdata.curr_screen!=TITLE_SCREEN) return;
  if(env->usr->gdata.curr_screen==PLAYING || !menu.descriptor) return;
  ImGuiViewport* viewport=igGetMainViewport();
  ImVec2 size=viewport->Size, uv0={0,0}, uv1={1,1};
  if(size.x<=0 || size.y<=0) return;
  float image_ratio=(float)menu.image->size[0]/menu.image->size[1];
  float screen_ratio=size.x/size.y;
  if(image_ratio>screen_ratio) { float crop=screen_ratio/image_ratio; uv0.x=(1-crop)*.5f; uv1.x=1-uv0.x; }
  else { float crop=image_ratio/screen_ratio; uv0.y=(1-crop)*.5f; uv1.y=1-uv0.y; }
  ImDrawList_AddImage(igGetWindowDrawList(),(ImTextureRef){NULL,(ImTextureID)menu.descriptor},
      viewport->Pos,(ImVec2){viewport->Pos.x+size.x,viewport->Pos.y+size.y},uv0,uv1,0xffffffff);
}

static void background_buttons(tenv* env, background_slot* slot) {
  bool in_game=slot==&game;
  igBeginDisabled(choosing!=NULL);
  if(igButton(in_game ? "Choose game image" : "Choose background image",(ImVec2){0}))
    choose_background(env,slot);
  igSameLine(0,-1);
  if(igButton(in_game ? "Restore grid" : "Restore default background",(ImVec2){0})) {
    if(remove(slot->path)==0 || errno==ENOENT) {
      slot->reset=true;
      snprintf(slot->message,sizeof(slot->message),"Default background restored.");
    } else snprintf(slot->message,sizeof(slot->message),"Could not delete the background file. Check file permissions.");
  }
  igEndDisabled();
  if(slot->message[0]) igTextWrapped("%s",slot->message);
}

void menu_background_settings(tenv* env) {
  igSeparatorText("Game background");
  background_buttons(env,&game);
  igTextWrapped("The image repeats across the map. Adjust Background scale in Normal mode or Assist mode.");
  igTextDisabled("PNG / JPG / BMP  |  Up to 16 MB, 4096 x 4096 pixels");
  if(native_prefs.no_mod_visuals)
    igTextWrapped("Turn off No mod visuals to see the game image.");
  else {
    user_settings* s=&env->usr->usrs;
    bool assist=s->hotkeys[HOTKEY_ASSIST].active;
    if(!s->modes[assist].show_background)
      igTextWrapped("Enable Show background in %s mode to see the game image.",assist?"Assist":"Normal");
  }
  igSpacing();
  igSeparatorText("Menu background");
  background_buttons(env,&menu);
  igTextWrapped("PNG / JPG / BMP  |  Up to 16 MB, 4096 x 4096 pixels\nFills the menu while preserving aspect ratio. Edges may be cropped.");
  igSpacing();
}
