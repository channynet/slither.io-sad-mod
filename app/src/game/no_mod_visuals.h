#ifndef NO_MOD_VISUALS_H
#define NO_MOD_VISUALS_H
#include "user_settings.h"

static inline gameplay_mode no_mod_visual_mode(gameplay_mode source,bool enabled) {
  if(!enabled) return source;
  source.render_mode=0;
  source.uniform_food_color=false;
  source.food_type=0;
  source.food_scale=1;
  source.const_food_scale=false;
  source.food_flicker=true;
  source.boost_type=0;
  source.boost_strength=1;
  source.show_boost=true;
  source.show_shadows=true;
  source.show_background=true;
  source.bg_scale=1;
  source.death_effect=true;
  return source;
}
#endif
