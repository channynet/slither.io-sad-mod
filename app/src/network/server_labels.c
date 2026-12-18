#include "server_labels.h"
#include "server_address.h"
#include "../external/mongoose.h"
#include "../platform/compat.h"
#include <stdlib.h>

static struct { const char* key; const char* name; int port; } local_servers[] = {
  {"main", "Battle Dome", 4444}, {"botdome", "Bot Battle Dome", 4460},
  {"classic", "Classic", 4450}, {"gaps", "Gap practice", 4470},
  {"replay", "Video replay", 4490}, {"record", "Game recording replay", 4490}
};

static void refresh(void) {
  static ULONGLONG checked;
  ULONGLONG now=GetTickCount64();
  if(checked && now-checked<5000) return;
  checked=now;
  FILE* file=fopen("../../slither-server/runtime/server-gui.json","rb");
  if(!file) return;
  char json[65536]; size_t length=fread(json,1,sizeof(json)-1,file);
  bool ok=!ferror(file) && feof(file); fclose(file);
  if(!ok) return;
  json[length]=0;
  struct mg_str root=mg_str_n(json,length);
  for(size_t i=0;i<sizeof(local_servers)/sizeof(*local_servers);i++) {
    char path[80]; snprintf(path,sizeof(path),"$.%s.port",local_servers[i].key);
    double port;
    if(!mg_json_get_num(root,path,&port)) {
      char* value=mg_json_get_str(root,path);
      if(!value) continue;
      char* end; port=strtod(value,&end);
      bool valid=end!=value && !*end;
      free(value); if(!valid) continue;
    }
    if(port>=1 && port<=65535 && port==(int)port) local_servers[i].port=(int)port;
  }
}

void server_label(const char* address,char* output,size_t capacity) {
  char clean[MAX_IPV4_LEN+1], purpose[180]="";
  if(!address) address="";
  if(server_address_clean(address,clean)) {
    bool local=!strncmp(clean,"127.0.0.1:",10) || !strncmp(clean,"localhost:",10);
    if(local) {
      refresh();
      int port=atoi(strrchr(clean,':')+1);
      for(size_t i=0;i<sizeof(local_servers)/sizeof(*local_servers);i++) if(local_servers[i].port==port) {
        if(*purpose) strncat(purpose," / ",sizeof(purpose)-strlen(purpose)-1);
        strncat(purpose,local_servers[i].name,sizeof(purpose)-strlen(purpose)-1);
      }
      if(!*purpose) strcpy(purpose,"Local server · Unknown purpose");
    } else if(!strcmp(clean,"45.76.102.107:444")) strcpy(purpose,"Battle Dome");
  }
  snprintf(output,capacity,"%s%s%s",address,*purpose?" · ":"",purpose);
}
