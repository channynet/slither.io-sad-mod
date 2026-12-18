#include "../app/src/user.h"
#include "../app/src/network/callback.h"
#include <stdio.h>

int main(void) {
  tuser_data* usr=calloc(1,sizeof(*usr));
  tenv env={.usr=usr};
  struct mg_connection current={.id=2,.fn_data=&env};
  struct mg_connection previous={.id=1,.fn_data=&env};
  usr->gdata.connection=&current;
  usr->gdata.conn=CONNECTED;
  server_callback(&previous,MG_EV_CLOSE,NULL);
  if(usr->gdata.closed || usr->gdata.connection!=&current) {
    fputs("FAIL: closing an old connection ended the current game\n",stderr);
    free(usr); return 1;
  }
  free(usr);
  puts("PASS: closing an old connection preserves the current game");
  return 0;
}
