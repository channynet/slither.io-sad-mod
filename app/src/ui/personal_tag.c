#include "personal_tag.h"
#include "tag_image.h"
#include "image_library.h"
#include "cosmetic_geometry.h"
#include "tag_attachment.h"
#include "../user.h"
#include "../game/native_preferences.h"
#include "skin_gradient.h"
#include "ntl_tags_ui.h"
#include "../game/ntl_tags.h"
#include <math.h>
#include <external/stb/stb_image_write.h>
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#else
#include "../platform/compat.h"
#endif

typedef struct {
  texture* tex;
  VkDescriptorSet descriptor;
  tag_image pending;
  bool enabled,changed,rotate,sway;
  float size,gap,angle;
  const char *image_path,*settings_path;
  image_library library;
  texture* thumbnails[IMAGE_LIBRARY_MAX];
  VkDescriptorSet thumbnail_descriptors[IMAGE_LIBRARY_MAX];
  bool thumbnail_attempted[IMAGE_LIBRARY_MAX],request_thumbnails;
  char message[256];
} personal_image;
static personal_image tag={.enabled=true,.size=128,.gap=24,.image_path="personal-tag.rgba",.settings_path="personal-tag.json"};
static personal_image cosmetic={.enabled=true,.rotate=true,.size=160,.gap=-18,.image_path="personal-cosmetic.rgba",.settings_path="personal-cosmetic.json"};
static tag_attachment tag_motion;
static tag_sway tag_swing,preview_swing;
static void save_settings(personal_image* p) {
  image_item* item=&p->library.items[p->library.selected];
  if(!item->name[0]) strcpy(item->name,"Unnamed image");
  item->size=p->size; item->gap=p->gap; item->angle=p->angle; item->rotate=p->rotate; item->sway=p->sway;
  p->library.enabled=p->enabled;
  if(!image_library_save(&p->library)) snprintf(p->message,sizeof(p->message),"Could not save settings. Check file permissions.");
}
static bool decode_file(const wchar_t* path,tag_image* out) {
  FILE* f=_wfopen(path,L"rb"); if(!f) return false;
  fseek(f,0,SEEK_END); long length=ftell(f); rewind(f);
  unsigned char* bytes=length>0 && length<=16*1024*1024 ? malloc(length) : NULL;
  bool read=bytes && fread(bytes,1,length,f)==(size_t)length; fclose(f);
  bool ok=read && tag_image_decode(bytes,length,out); free(bytes); return ok;
}
static bool load_item(personal_image* p,int index,tag_image* out) {
  char path[256]; image_library_path(&p->library,index,path,sizeof(path));
  if(p->library.items[index].id>=100) return tag_image_load(path,out);
  wchar_t wide[256]; MultiByteToWideChar(CP_UTF8,0,path,-1,wide,256);
  return decode_file(wide,out);
}
static void apply_item(personal_image* p,int index,tag_image next) {
  p->library.selected=index;
  const image_item* item=&p->library.items[index];
  p->size=item->size; p->gap=item->gap; p->angle=item->angle; p->rotate=item->rotate; p->sway=item->sway;
  tag_image_free(&p->pending); p->pending=next; p->changed=true; tag_motion.valid=false; tag_swing.valid=preview_swing.valid=false;
}
static bool select_item(personal_image* p,int index) {
  tag_image next={0};
  if(!load_item(p,index,&next)) {
    snprintf(p->message,sizeof(p->message),"Could not read the image. Check the saved image file."); return false;
  }
  save_settings(p); apply_item(p,index,next); save_settings(p); return true;
}
void personal_images_capture(skin_image_state out[2]) {
  personal_image* slots[]={&tag,&cosmetic};
  memset(out,0,sizeof(skin_image_state)*2);
  for(int i=0;i<2;i++) {
    personal_image* p=slots[i];
    out[i].id=p->library.items[p->library.selected].id;
    out[i].enabled=p->enabled;out[i].rotate=p->rotate;out[i].sway=p->sway;
    out[i].size=p->size;out[i].gap=p->gap;out[i].angle=p->angle;
  }
}
bool personal_images_restore(const skin_image_state state[2]) {
  personal_image* slots[]={&tag,&cosmetic};tag_image next[2]={0};int indices[2]={-1,-1};
  for(int i=0;i<2;i++) {
    personal_image* p=slots[i];
    if(p->library.read_only) goto failed;
    for(int k=0;k<p->library.count;k++) if(p->library.items[k].id==state[i].id) indices[i]=k;
    if(indices[i]<0 || !load_item(p,indices[i],&next[i])) goto failed;
  }
  for(int i=0;i<2;i++) {
    personal_image* p=slots[i];apply_item(p,indices[i],next[i]);
    p->enabled=state[i].enabled;p->rotate=state[i].rotate;p->sway=state[i].sway;
    p->size=state[i].size;p->gap=state[i].gap;p->angle=state[i].angle;save_settings(p);
  }
  return true;
failed:
  for(int i=0;i<2;i++) tag_image_free(&next[i]);
  return false;
}
static void read_settings(personal_image* p) {
  FILE* f=fopen(p->settings_path,"rb"); if(!f) return;
  char data[1024]={0}; size_t n=fread(data,1,sizeof(data)-1,f); fclose(f);
  struct mg_str json=mg_str_n(data,n); double value;
  mg_json_get_bool(json,"$.enabled",&p->enabled);
  mg_json_get_bool(json,"$.rotate",&p->rotate);
  bool cos=p==&cosmetic;
  double version=1; mg_json_get_num(json,"$.version",&version);
  bool attached=cos || version>=2;
  if(mg_json_get_num(json,"$.size",&value) && isfinite(value) && value>=24 && value<=(cos?320:192)) p->size=value;
  if(attached && mg_json_get_num(json,"$.gap",&value) && isfinite(value) && value>=(cos?-100:0) && value<=(cos?100:120)) p->gap=value;
  if(attached && mg_json_get_num(json,"$.angle",&value) && isfinite(value) && value>=-180 && value<=180) p->angle=value;
}
void personal_tag_init(tenv* env) {
  tag_motion.valid=false; tag_swing.valid=preview_swing.valid=false;
  personal_image* slots[]={&tag,&cosmetic};
  for(int i=0;i<2;i++) {
    personal_image* p=slots[i]; image_library_seed(&p->library,i==1);
    int status=image_library_load(&p->library);
    if(status==0) {
      read_settings(p); p->library.enabled=p->enabled;
      tag_image legacy={0};
      if(tag_image_load(p->image_path,&legacy)) {
        image_item* item=image_library_add(&p->library,"Existing image");
        item->size=p->size; item->gap=p->gap; item->angle=p->angle; item->rotate=p->rotate; item->sway=i==0;
        char path[256]; image_library_path(&p->library,p->library.count-1,path,sizeof(path));
        if(tag_image_save(path,&legacy)) p->library.selected=p->library.count-1;
        else { p->library.count--; p->library.read_only=true; }
        tag_image_free(&legacy);
      }
      image_library_save(&p->library);
    }
    p->enabled=p->library.enabled;
    tag_image next={0};
    load_item(p,p->library.selected,&next);
    apply_item(p,p->library.selected,next);
    if(status<0 || p->library.read_only) snprintf(p->message,sizeof(p->message),"Could not read the image list. Saving stopped to preserve the existing file.");
    else if(!next.rgba) snprintf(p->message,sizeof(p->message),"Could not find the selected image. Select it again from the list.");
  }
  personal_tag_prepare(env);
}
static void prepare_thumbnail(tenv* env,personal_image* p,int index) {
  p->thumbnail_attempted[index]=true;
  tag_image source={0}; if(!load_item(p,index,&source)) return;
  unsigned char pixels[64*64*4]={0};
  float scale=64.0f/fmaxf(source.width,source.height);
  int w=(int)(source.width*scale),h=(int)(source.height*scale);
  if(w<1) w=1; if(h<1) h=1;
  for(int y=0;y<h;y++) for(int x=0;x<w;x++) {
    int sx=x*source.width/w,sy=y*source.height/h;
    memcpy(pixels+((y+(64-h)/2)*64+x+(64-w)/2)*4,source.rgba+(sy*source.width+sx)*4,4);
  }
  tag_image_free(&source);
  texture* tex=create_rgba_texture(env->ctx,pixels,64,64); if(!tex) return;
  VkDescriptorSet d=igImplVulkan_AddTexture(env->usr->r->linear_sampler,tex->view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  if(!d) { destroy_texture(env->ctx,tex); return; }
  p->thumbnails[index]=tex; p->thumbnail_descriptors[index]=d;
}
void personal_tag_prepare(tenv* env) {
  personal_image* slots[]={&tag,&cosmetic};
  for(int i=0;i<2;i++) {
    personal_image* p=slots[i];
    if(env->usr->gdata.curr_screen!=PLAYING && p->request_thumbnails) {
      for(int j=0;j<p->library.count;j++) if(!p->thumbnail_attempted[j]) { prepare_thumbnail(env,p,j); break; }
    }
    p->request_thumbnails=false;
    if(!p->changed) continue;
    p->changed=false; if(!p->pending.rgba) continue;
    texture* next=create_rgba_texture(env->ctx,p->pending.rgba,p->pending.width,p->pending.height);
    tag_image_free(&p->pending);
    if(!next) { snprintf(p->message,sizeof(p->message),"Could not upload image to graphics memory"); continue; }
    VkDescriptorSet d=igImplVulkan_AddTexture(env->usr->r->linear_sampler,next->view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if(!d) { destroy_texture(env->ctx,next); snprintf(p->message,sizeof(p->message),"Could not prepare image for display"); continue; }
    vkQueueWaitIdle(env->ctx->queue);
    if(p->descriptor) igImplVulkan_RemoveTexture(p->descriptor);
    if(p->tex) destroy_texture(env->ctx,p->tex);
    p->descriptor=d; p->tex=next;
    if(!p->library.read_only) snprintf(p->message,sizeof(p->message),"Local display and appearance-sharing clients · Saved per item");
  }
}
#ifndef _WIN32
#ifdef __APPLE__
#include "../platform/mac_dialog.h"
static bool pick_file(const char* title,char* out,size_t cap) { return mac_choose_image(title,out,cap); }
#else
// Linux test build: zenity or kdialog as a helper process.
static bool pick_file(const char* title,char* out,size_t cap) {
  char command[1024];
  snprintf(command,sizeof(command),"(zenity --file-selection --title='%s' --file-filter='*.png *.jpg *.jpeg *.bmp' || "
      "kdialog --getopenfilename . '*.png *.jpg *.jpeg *.bmp') 2>/dev/null",title);
  FILE* pipe=popen(command,"r"); if(!pipe) return false;
  bool got=fgets(out,(int)cap,pipe)!=NULL; pclose(pipe);
  if(!got) return false;
  size_t n=strlen(out); while(n && (out[n-1]=='\n' || out[n-1]=='\r')) out[--n]=0;
  return n>0;
}
#endif
#endif
static void choose_image(tenv* env,personal_image* p) {
  wchar_t path[32768]={0};
#ifdef _WIN32
  OPENFILENAMEW dialog={0}; dialog.lStructSize=sizeof(dialog); dialog.hwndOwner=glfwGetWin32Window(env->wnd->handle);
  dialog.lpstrFilter=L"Images (PNG, JPG, BMP)\0*.png;*.jpg;*.jpeg;*.bmp\0\0";
  dialog.lpstrFile=path; dialog.nMaxFile=32768;
  dialog.lpstrTitle=p==&tag?L"Choose head tag image":L"Choose cosmetic image";
  dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
  if(!GetOpenFileNameW(&dialog)) {
    DWORD error=CommDlgExtendedError();
    if(error) snprintf(p->message,sizeof(p->message),"Could not open the file picker (error %lu)",error);
    return;
  }
#else
  (void)env;
  char chosen[4096];
  if(!pick_file(p==&tag?"Choose head tag image":"Choose cosmetic image",chosen,sizeof(chosen))) return;
  if(!MultiByteToWideChar(CP_UTF8,0,chosen,-1,path,32768)) return;
  for(wchar_t* c=path;*c;c++) if(*c==L'/') *c=L'\\';      // the name below is cut at the last '\\'
#endif
  tag_image next={0};
  if(!decode_file(path,&next)) { snprintf(p->message,sizeof(p->message),"Choose a PNG/JPG/BMP up to 16 MB and 4096 pixels per side."); return; }
  char name[96];
  const wchar_t* base=wcsrchr(path,L'\\'); base=base?base+1:path;
  if(!WideCharToMultiByte(CP_UTF8,0,base,-1,name,sizeof(name),NULL,NULL)) strcpy(name,"Added image");
  char* dot=strrchr(name,'.'); if(dot && dot!=name) *dot=0;
  save_settings(p);
  int previous=p->library.selected;
  image_item* added=image_library_add(&p->library,name);
  if(!added) { tag_image_free(&next); snprintf(p->message,sizeof(p->message),"The list is full or cannot be saved (maximum 64 items)."); return; }
  char target[256]; image_library_path(&p->library,p->library.count-1,target,sizeof(target));
  p->library.selected=p->library.count-1;
  if(!tag_image_save(target,&next) || !image_library_save(&p->library)) {
    p->library.count--; p->library.selected=previous; tag_image_free(&next);
    snprintf(p->message,sizeof(p->message),"Could not save the image in the list"); return;
  }
  apply_item(p,p->library.count-1,next); p->enabled=true; save_settings(p);
}
static void controls(tenv* env,personal_image* p) {
  bool cos=p==&cosmetic;
  igPushID_Str(cos?"personal-cosmetic":"personal-tag");
  bool playing=env->usr->gdata.curr_screen==PLAYING;
  igBeginDisabled(playing || p->library.read_only);
  if(igButton("Add image",(ImVec2){0})) choose_image(env,p);
  igSameLine(0,-1);
  if(igButton(cos?"Choose cosmetic":"Choose tag",(ImVec2){0})) igOpenPopup_Str("image-library",0);
  igSetNextWindowSize((ImVec2){390,480},ImGuiCond_Appearing);
  if(igBeginPopup("image-library",0)) {
    p->request_thumbnails=true;
    igText("%s list · %d / %d",cos?"cosmetic":"Tags",p->library.count,IMAGE_LIBRARY_MAX);
    igSeparator();
    if(igBeginChild_Str("items",(ImVec2){0,380},0,0)) {
      for(int i=0;i<p->library.count;i++) {
        igPushID_Int(i);
        VkDescriptorSet d=p->thumbnail_descriptors[i];
        bool chosen=false;
        if(d) chosen=igImageButton("image",(ImTextureRef){NULL,(ImTextureID)d},(ImVec2){48,48},(ImVec2){0,0},(ImVec2){1,1},(ImVec4){0,0,0,0},(ImVec4){1,1,1,1});
        else igDummy((ImVec2){56,56});
        igSameLine(0,-1);
        chosen=igSelectable_Bool(p->library.items[i].name,p->library.selected==i,0,(ImVec2){0,56}) || chosen;
        igPopID();
        if(chosen && select_item(p,i)) { igCloseCurrentPopup(); break; }
      }
    }
    igEndChild(); igEndPopup();
  }
  igEndDisabled();
  if(playing) igTextWrapped("Add and select images from the game menu.");
  igSeparator();
  igText("Selected: %s",p->library.items[p->library.selected].name);
  igBeginDisabled(p->library.read_only);
  igInputText("Name",p->library.items[p->library.selected].name,sizeof(p->library.items[0].name),0,NULL,NULL);
  if(igIsItemDeactivatedAfterEdit()) {
    if(!p->library.items[p->library.selected].name[0]) strcpy(p->library.items[p->library.selected].name,"Unnamed image");
    save_settings(p);
  }
  if(igCheckbox(cos?"Show cosmetic · Ctrl+F9":"Show tag · Ctrl+F8",&p->enabled)) save_settings(p);
  if(!cos && igCheckbox("Smooth swing",&p->sway)) {
    tag_swing.valid=preview_swing.valid=false; save_settings(p);
  }
  igSliderFloat("Size",&p->size,24,cos?320:192,"%.0f",ImGuiSliderFlags_AlwaysClamp);
  if(igIsItemDeactivatedAfterEdit()) save_settings(p);
  igSliderFloat(cos?"Forward / backward offset":"Attachment rope length",&p->gap,cos?-100:0,cos?100:120,"%.0f",ImGuiSliderFlags_AlwaysClamp);
  if(igIsItemDeactivatedAfterEdit()) save_settings(p);
  if(cos && igCheckbox("Rotate with direction",&p->rotate)) save_settings(p);
  igSliderFloat("Rotation offset",&p->angle,-180,180,"%.0f°",ImGuiSliderFlags_AlwaysClamp);
  if(igIsItemDeactivatedAfterEdit()) save_settings(p);
  igEndDisabled();
  igTextWrapped("Scales with your snake and zoom.");
  if(p->tex) {
    float s=128.0f/fmaxf(p->tex->size[0],p->tex->size[1]);
    igImage((ImTextureRef){NULL,(ImTextureID)p->descriptor},(ImVec2){p->tex->size[0]*s,p->tex->size[1]*s},(ImVec2){0},(ImVec2){1,1});
  }
  igTextWrapped("%s",p->message);
  igPopID();
}
void personal_tag_controls(tenv* env) {
  if(igCollapsingHeader_TreeNodeFlags("Tag size and rope (mine / others)",0)) ntl_tags_look_controls();
  if(igCollapsingHeader_TreeNodeFlags("NTL tags",0)) ntl_tags_controls(env);
  if(igCollapsingHeader_TreeNodeFlags("My image tag",ImGuiTreeNodeFlags_DefaultOpen)) {
    igTextWrapped("A tag attached to the head that trails behind it. Ordinary images attach at the top center. Visible locally and to appearance-sharing clients."); controls(env,&tag);
  }
  if(igCollapsingHeader_TreeNodeFlags("My cosmetic",0)) controls(env,&cosmetic);
}
void personal_image_editor(tenv* env) {
  ImFont* font=env->usr->imgui_data.regular_font[FONT_SIZE_SMALL]; igPushFont(font,font->LegacySize);
  float inspector_width=fminf(380,fmaxf(280,env->ctx->size[0]*.34f));
  igSetNextWindowPos((ImVec2){env->ctx->size[0]-16,20},ImGuiCond_Always,(ImVec2){1,0});
  igSetNextWindowSize((ImVec2){inspector_width,env->ctx->size[1]-40},ImGuiCond_Always);
  if(igBegin("Skin customization",NULL,ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoCollapse)) {
    if(igBeginTabBar("personal-image-tabs",ImGuiTabBarFlags_FittingPolicyScroll)) {
      if(igBeginTabItem("Special skins",NULL,0)) {
        fire_skin_controls(); igEndTabItem();
      }
      if(igBeginTabItem("Gradient",NULL,0)) {
        skin_gradient_controls(); igEndTabItem();
      }
      if(igBeginTabItem("Tags",NULL,0)) {
        igSeparatorText("Tag size and rope (mine / others)");
        ntl_tags_look_controls();
        ntl_tags_controls(env);
        igSeparatorText("My image tag");
        igTextWrapped("Image tag attached to your head. Changes appear in the skin preview and are saved automatically.");
        controls(env,&tag); igEndTabItem();
      }
      if(igBeginTabItem("cosmetic",NULL,0)) {
        controls(env,&cosmetic); igEndTabItem();
      }
      if(igBeginTabItem("Face",NULL,0)) {
        igTextWrapped("Applies to default and custom skins. Visible locally and saved automatically.");
        igCheckbox("Smiling face",&native_prefs.face_smile);
        igCheckbox("Claw-shaped eyes",&native_prefs.face_claws);
        igTextWrapped("Both effects can be enabled together. Disable both to restore the original eyes. Decorations do not affect collisions.");
        igEndTabItem();
      }
      igEndTabBar();
    }
  }
  igEnd(); igPopFont();
}
void personal_cosmetic_preview(tenv* env,float x,float y,float scale,float direction,float alpha) {
  if(native_prefs.no_mod_visuals && env->usr->gdata.curr_screen!=TITLE_SCREEN) return;
  personal_image* p=&cosmetic;
  if(!p->enabled || !p->tex) return;
  float points[8];
  cosmetic_quad(points,x,y,p->size,p->tex->size[0],p->tex->size[1],scale,direction,p->gap,p->rotate,p->angle);
  ImDrawList_AddImageQuad(igGetWindowDrawList(),(ImTextureRef){NULL,(ImTextureID)p->descriptor},
    (ImVec2){points[0],points[1]},(ImVec2){points[2],points[3]},(ImVec2){points[4],points[5]},(ImVec2){points[6],points[7]},
    (ImVec2){0,0},(ImVec2){1,0},(ImVec2){1,1},(ImVec2){0,1},igGetColorU32_Vec4((ImVec4){1,1,1,alpha}));
}
void personal_preview_bounds(float bounds[4]) {
  // Bounds relative to the preview head, in world units. Include the two body rows.
  bounds[0]=-522; bounds[1]=-16; bounds[2]=16; bounds[3]=60;
  float points[8],cord[14];
  for(int i=0;i<2;i++) {
    personal_image* p=i?&cosmetic:&tag;
    if(!p->enabled || !p->tex || (!i && ntl_tag_prefs.mode==1)) continue;
    if(i) cosmetic_quad(points,0,0,p->size,p->tex->size[0],p->tex->size[1],1,0,p->gap,p->rotate,p->angle);
    else {
      ntl_tag_look look=ntl_tag_look_for(true);
      tag_attachment_geometry(points,cord,0,0,p->size*look.size,p->tex->size[0],p->tex->size[1],1,0,0,p->gap*look.rope,p->angle);
    }
    for(int k=0;k<4;k++) {
      bounds[0]=fminf(bounds[0],points[k*2]-12);bounds[2]=fmaxf(bounds[2],points[k*2]+12);
      bounds[1]=fminf(bounds[1],points[k*2+1]-12);bounds[3]=fmaxf(bounds[3],points[k*2+1]+12);
    }
  }
  if(ntl_tag_prefs.mode==1) {
    const ntl_tag_def* d=ntl_tag_get(ntl_tag_own_local());
    if(d) {
      ntl_tag_look l=ntl_tag_look_for(true);
      tag_attachment_geometry(points,cord,0,0,fmaxf(d->w,d->h)*.285f*l.size,d->w,d->h,1,0,0,60*l.rope,0);
      for(int k=0;k<4;k++) {
        bounds[0]=fminf(bounds[0],points[k*2]-12);bounds[2]=fmaxf(bounds[2],points[k*2]+12);
        bounds[1]=fminf(bounds[1],points[k*2+1]-12);bounds[3]=fmaxf(bounds[3],points[k*2+1]+12);
      }
    }
  }
}
void personal_tag_draw_image(VkDescriptorSet picture,int tw,int th,float size,float gap,float angle,
    float x,float y,float scale,float direction,float trailing,float swing,float alpha,ntl_tag_look look) {
  float points[8],cord[14];
  alpha*=look.alpha;                                  // (the shared tag look: size, rope, opacity)
  tag_attachment_geometry(points,cord,x,y,size*look.size,tw,th,
      scale,direction,trailing+swing*.35f,gap*look.rope,angle+swing*57.2957795f);
  ImDrawList* draw=igGetWindowDrawList();
  float thickness=fmaxf(1,1.5f*scale)*look.width;
  for(int i=0;i<6 && look.width>0;i++) {
    ImVec2 a={cord[2*i],cord[2*i+1]},b={cord[2*i+2],cord[2*i+3]};
    ImDrawList_AddLine(draw,a,b,igGetColorU32_Vec4((ImVec4){0,0,0,alpha}),thickness+1);
    ImDrawList_AddLine(draw,a,b,igGetColorU32_Vec4((ImVec4){.6f,.6f,.6f,alpha}),thickness);
  }
  ImDrawList_AddImageQuad(draw,(ImTextureRef){NULL,(ImTextureID)picture},
    (ImVec2){points[0],points[1]},(ImVec2){points[2],points[3]},(ImVec2){points[4],points[5]},(ImVec2){points[6],points[7]},
    (ImVec2){0,0},(ImVec2){1,0},(ImVec2){1,1},(ImVec2){0,1},igGetColorU32_Vec4((ImVec4){1,1,1,alpha}));
}
static void draw_tag(float x,float y,float scale,float direction,float trailing,float swing,float alpha) {
  personal_tag_draw_image(tag.descriptor,tag.tex->size[0],tag.tex->size[1],tag.size,tag.gap,tag.angle,
      x,y,scale,direction,trailing,swing,alpha,ntl_tag_look_for(true));
}
// ---- sharing my image tag: its picture as a small PNG (at most 192 px across, 120 KB)
typedef struct { unsigned char* png; size_t length; char hash[17]; int item; bool tried; } image_share_cache;
static image_share_cache shared_cache[2]={{.item=-1},{.item=-1}};
typedef struct { unsigned char* data; size_t length, cap; } png_buffer;
static void png_out(void* context,void* data,int size) {
  png_buffer* b=context;
  if(b->length+size>b->cap) {
    size_t cap=b->cap?b->cap*2:65536; while(cap<b->length+size) cap*=2;
    unsigned char* grown=realloc(b->data,cap); if(!grown) return;
    b->data=grown; b->cap=cap;
  }
  memcpy(b->data+b->length,data,size); b->length+=size;
}
static int imax(int a,int b) { return a>b?a:b; }
static unsigned char* small_png(const tag_image* src,int most,size_t* length) {
  float k=fminf(1,(float)most/fmaxf(src->width,src->height));
  int w=imax(1,(int)roundf(src->width*k)),h=imax(1,(int)roundf(src->height*k));
  unsigned char* pixels=malloc((size_t)w*h*4); if(!pixels) return NULL;
  for(int y=0;y<h;y++) for(int x=0;x<w;x++) {          // (box filter over the source pixels each covers)
    int x0=x*src->width/w,x1=imax(x0+1,(x+1)*src->width/w),y0=y*src->height/h,y1=imax(y0+1,(y+1)*src->height/h);
    float sum[4]={0},n=0;
    for(int sy=y0;sy<y1;sy++) for(int sx=x0;sx<x1;sx++) {
      const unsigned char* p=src->rgba+(sy*src->width+sx)*4; float a=p[3];
      for(int c=0;c<3;c++) sum[c]+=p[c]*a;
      sum[3]+=a; n++;
    }
    unsigned char* o=pixels+(y*w+x)*4;
    for(int c=0;c<3;c++) o[c]=sum[3]>0?(unsigned char)fminf(255,roundf(sum[c]/sum[3])):0;
    o[3]=(unsigned char)roundf(sum[3]/n);
  }
  png_buffer b={0};
  int ok=stbi_write_png_to_func(png_out,&b,w,h,4,pixels,w*4);
  free(pixels);
  if(!ok) { free(b.data); return NULL; }
  *length=b.length; return b.data;
}
static bool personal_image_share(personal_image* p,int slot,share_image* out) {
  image_share_cache* cache=&shared_cache[slot];
  if(!p->enabled || !p->tex || p->library.selected<0 || p->library.selected>=p->library.count) return false;
  if(cache->item!=p->library.selected) {
    free(cache->png); cache->png=NULL; cache->length=0; cache->item=p->library.selected; cache->tried=false;
  }
  if(!cache->png && !cache->tried) {
    cache->tried=true;
    tag_image src={0};
    if(load_item(p,p->library.selected,&src)) {
      for(int most=192;most>=48 && !cache->png;most-=48) {
        cache->png=small_png(&src,most,&cache->length);
        if(cache->png && cache->length>120*1024) { free(cache->png); cache->png=NULL; }
      }
      tag_image_free(&src);
      if(cache->png) tag_share_hash(cache->png,cache->length,cache->hash);
    }
  }
  if(!cache->png) return false;
  *out=(share_image){cache->png,cache->length,"",p->size,p->gap,p->angle,slot==0?p->sway:p->rotate};
  memcpy(out->hash,cache->hash,17);
  return true;
}
bool personal_tag_share(share_image* out) { return personal_image_share(&tag,0,out); }
bool personal_cosmetic_share(share_image* out) { return personal_image_share(&cosmetic,1,out); }
void personal_tag_preview(tenv* env,float x,float y,float scale,float direction,float alpha) {
  if(native_prefs.no_mod_visuals && env->usr->gdata.curr_screen!=TITLE_SCREEN) return;
  (void)env;
  if(tag.enabled && tag.tex && ntl_tag_prefs.mode!=1) {
    float swing=tag.sway?tag_sway_update(&preview_swing,direction,igGetTime()*1000,1):0;
    draw_tag(x,y,scale,direction,direction,swing,alpha);
  } else preview_swing.valid=false;
}
void personal_tag_draw(tenv* env) {
  if(native_prefs.no_mod_visuals) return;
  game_data* game=&env->usr->gdata;
  if(game->curr_screen!=PLAYING || game->conn!=CONNECTED || !game->data.follow_view) { tag_motion.valid=false; tag_swing.valid=false; return; }
  snake* me=get_snake(game,game->data.snake_id); if(!me || me->dead) { tag_motion.valid=false; tag_swing.valid=preview_swing.valid=false; return; }
  float x=env->ctx->size[0]*0.5f+(me->xx+me->fx-game->data.view_xx)*game->data.gsc;
  float y=env->ctx->size[1]*0.5f+(me->yy+me->fy-game->data.view_yy)*game->data.gsc;
  float alpha=fminf(1,fmaxf(0,me->alive_amt));
  personal_cosmetic_preview(env,x,y,me->sc*game->data.gsc,me->ehang,alpha);
  if(!tag.enabled || !tag.tex || ntl_tag_prefs.mode==1 || ntl_tags_hidden) { tag_motion.valid=false; tag_swing.valid=preview_swing.valid=false; return; }   // (an NTL tag chosen instead)
  float trailing=tag_follow(&tag_motion,me->ehang,game->data.ctm,me->generation);
  float swing=tag.sway?tag_sway_update(&tag_swing,me->ehang,game->data.ctm,me->generation):0;
  draw_tag(x,y,me->sc*game->data.gsc,me->ehang,trailing,swing,alpha);
}
void personal_tag_toggle(void) { tag_motion.valid=false; tag_swing.valid=preview_swing.valid=false; tag.enabled=!tag.enabled; save_settings(&tag); }
void personal_cosmetic_toggle(void) { cosmetic.enabled=!cosmetic.enabled; save_settings(&cosmetic); }
void personal_tag_destroy(tenv* env) {
  for(int i=0;i<2;i++) { free(shared_cache[i].png);shared_cache[i].png=NULL; }
  personal_image* slots[]={&tag,&cosmetic};
  for(int i=0;i<2;i++) {
    personal_image* p=slots[i]; save_settings(p); tag_image_free(&p->pending);
    if(p->descriptor) igImplVulkan_RemoveTexture(p->descriptor);
    if(p->tex) destroy_texture(env->ctx,p->tex);
    p->descriptor=0; p->tex=NULL;
    for(int j=0;j<IMAGE_LIBRARY_MAX;j++) {
      if(p->thumbnail_descriptors[j]) igImplVulkan_RemoveTexture(p->thumbnail_descriptors[j]);
      if(p->thumbnails[j]) destroy_texture(env->ctx,p->thumbnails[j]);
      p->thumbnail_descriptors[j]=0; p->thumbnails[j]=NULL;
    }
  }
}
