#include "../app/src/network/link_probe.c"
#include <assert.h>
#include <stdio.h>
int main(void) {
  // Actual observed drop: 58 -> 38 -> 29 -> 26. Release before the outage.
  const LONG observed[]={93,58,38,29,26};
  const bool expected[]={true,true,false,false,false};
  bool applied=false;
  for(unsigned i=0;i<sizeof(observed)/sizeof(observed[0]);i++) {
    applied=tuning_allowed(true,true,observed[i],applied);
    assert(applied==expected[i]);
  }
  assert(!tuning_allowed(true,true,58,false));
  assert(!tuning_allowed(true,true,69,false));
  assert(tuning_allowed(true,true,70,false));
  assert(tuning_allowed(true,true,50,true));
  assert(!tuning_allowed(true,true,49,true));
  assert(!tuning_allowed(false,true,93,true));
  assert(!tuning_allowed(true,false,93,true));
  for(LONG q=-3;q<0;q++) assert(!tuning_allowed(true,true,q,true));
  puts("PASS: weak/unknown/disconnected Wi-Fi releases tuning; recovery uses hysteresis");
}
