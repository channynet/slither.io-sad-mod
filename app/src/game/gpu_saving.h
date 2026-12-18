#ifndef GPU_SAVING_H
#define GPU_SAVING_H
#include "user_settings.h"

static inline gameplay_mode gpu_saving_visual_mode(gameplay_mode source,bool enabled) {
  if(!enabled) return source;
  source.show_shadows=false;
  source.show_boost=false;
  source.show_accessories=false;
  source.death_effect=false;
  source.food_flicker=false;
  return source;
}
#endif
