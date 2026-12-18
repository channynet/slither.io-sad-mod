#include "../app/src/user.h"
#include "../app/src/imgui_setup.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

int main(void) {
  igCreateContext(NULL);
  ImGuiStyle before=*igGetStyle();
  imgui_no_mod_begin(false);
  assert(!memcmp(&before,igGetStyle(),sizeof(before)));
  imgui_no_mod_end(false);
  for(int i=0;i<3;i++) {
    imgui_no_mod_begin(true);
    assert(igGetStyle()->Colors[ImGuiCol_Button].y>igGetStyle()->Colors[ImGuiCol_Button].x);
    assert(igGetStyle()->FrameRounding==5);
    assert(igGetStyle()->ItemSpacing.x==before.ItemSpacing.x && igGetStyle()->FramePadding.y==before.FramePadding.y);
    imgui_no_mod_end(true);
    assert(!memcmp(&before,igGetStyle(),sizeof(before)));
  }
  igDestroyContext(NULL);
  puts("No mod theme: main-menu bypass, palette, unchanged layout and exact restoration passed");
}
