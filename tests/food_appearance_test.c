#include "../app/src/rendering/fd_renderer.h"
#include "../app/src/game/native_preferences.h"
#include <assert.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
native_preferences native_prefs;
// GPU initialization is outside this CPU-side submission test.
VkShaderModule tcontext_create_shader(tcontext* c,const char* f) { abort(); }
tdbuffer* tdbuffer_create(tcontext* c,const void* d,VkDeviceSize s,VkBufferUsageFlags u) { abort(); }
void tdbuffer_destroy(tcontext* c,tdbuffer* b) { abort(); }
VKAPI_ATTR VkResult VKAPI_CALL vkCreateGraphicsPipelines(VkDevice d,VkPipelineCache c,uint32_t n,const VkGraphicsPipelineCreateInfo* i,const VkAllocationCallbacks* a,VkPipeline* p) { abort(); }
VKAPI_ATTR void VKAPI_CALL vkDestroyShaderModule(VkDevice d,VkShaderModule m,const VkAllocationCallbacks* a) { abort(); }
VKAPI_ATTR void VKAPI_CALL vkCmdBindPipeline(VkCommandBuffer c,VkPipelineBindPoint b,VkPipeline p) { abort(); }
VKAPI_ATTR void VKAPI_CALL vkCmdBindVertexBuffers(VkCommandBuffer c,uint32_t f,uint32_t n,const VkBuffer* b,const VkDeviceSize* o) { abort(); }
VKAPI_ATTR void VKAPI_CALL vkCmdDraw(VkCommandBuffer c,uint32_t v,uint32_t i,uint32_t f,uint32_t s) { abort(); }
VKAPI_ATTR void VKAPI_CALL vkDestroyPipeline(VkDevice d,VkPipeline p,const VkAllocationCallbacks* a) { abort(); }
int main(void) {
  fd_instance regular[2],moving[2];
  fd_renderer r={.instances=regular,.p_instances=moving,.max_instances=2,.max_p_instances=2};
  fd_instance source={.circle={100,200,20},.color={.2f,.4f,.8f,.7f},.flicker=.3f};
  fd_renderer_push(&r,&source);
  assert(!memcmp(regular,&source,sizeof(source)));
  native_prefs.food_size=2;native_prefs.food_brightness=.5f;
  for(int style=1;style<=3;style++) {
    native_prefs.food_style=style;r.num_instances=r.num_p_instances=0;
    fd_renderer_push(&r,&source);fd_renderer_push_p(&r,&source);
    assert(r.num_instances==1 && r.num_p_instances==1);
    assert(!memcmp(regular,moving,sizeof(source)));
    assert(regular[0].circle.x+regular[0].circle.z*.5f==110);
    assert(regular[0].circle.y+regular[0].circle.z*.5f==210);
    assert(regular[0].circle.z==40 && regular[0].style==style);
    assert(regular[0].color.a==source.color.a && regular[0].flicker==source.flicker);
    for(int c=0;c<3;c++) assert(regular[0].color.raw[c]==source.color.raw[c]*.5f);
  }
  native_prefs.food_custom_color=true;
  native_prefs.food_tint[0]=1;native_prefs.food_tint[1]=.5f;native_prefs.food_tint[2]=.25f;
  r.num_instances=2;r.num_p_instances=0;
  fd_renderer_push_p(&r,&source); // Moving food keeps its style even when regular food is full.
  assert(moving[0].color.r==.5f && moving[0].color.g==.25f && moving[0].color.b==.125f);
  assert(moving[0].style==3 && r.num_instances==2);
  fd_renderer_push(&r,&source);assert(r.num_instances==2);
  native_preferences kept=native_prefs;
  native_prefs.no_mod_visuals=true;
  r.num_instances=r.num_p_instances=0;
  fd_renderer_push(&r,&source);fd_renderer_push_p(&r,&source);
  assert(!memcmp(regular,&source,sizeof(source)) && !memcmp(moving,&source,sizeof(source)));
  native_prefs.no_mod_visuals=false;
  assert(!memcmp(&native_prefs,&kept,sizeof(kept)));
  r.num_instances=0;fd_renderer_push(&r,&source);
  assert(regular[0].style==3 && regular[0].circle.z==40);
  puts("Food appearance: original, three styles, center/alpha preserved, color/brightness, moving food and capacity passed");
}
