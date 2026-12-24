#ifndef OEF_H
#define OEF_H

#include <thermite.h>

void time_step(tenv* env);
void oef(tenv* env);
void follow_camera(tenv* env, bool for_drawing);

#endif
