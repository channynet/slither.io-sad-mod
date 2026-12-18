#include "../app/src/network/server_labels.c"
#include <assert.h>
int main(int argc,char** argv) {
  char label[300];
  if(argc>1 && !strcmp(argv[1],"configured")) {
    server_label("127.0.0.1:4461",label,sizeof(label)); assert(strstr(label,"Bot Battle Dome"));
    server_label("127.0.0.1:4460",label,sizeof(label)); assert(!strstr(label,"Bot Battle Dome"));
    server_label("localhost:4493",label,sizeof(label)); assert(strstr(label,"Game recording replay") && !strstr(label,"Video replay"));
    server_label("localhost:4470",label,sizeof(label)); assert(strstr(label,"Gap practice"));
    puts("Configured server labels: numeric/string ports and invalid-port fallback passed");
    return 0;
  }
  server_label("127.0.0.1:4460",label,sizeof(label)); assert(strstr(label,"Bot Battle Dome"));
  server_label("localhost:4470",label,sizeof(label)); assert(strstr(label,"Gap practice"));
  server_label("127.0.0.1:4490",label,sizeof(label)); assert(strstr(label,"Video replay") && strstr(label,"Game recording replay"));
  server_label("45.76.102.107:444",label,sizeof(label)); assert(strstr(label,"Battle Dome"));
  server_label("45.76.102.107:445",label,sizeof(label)); assert(!strcmp(label,"45.76.102.107:445"));
  server_label("9.8.7.6:4460",label,sizeof(label)); assert(!strcmp(label,"9.8.7.6:4460"));
  server_label("127.0.0.1:6553",label,sizeof(label)); assert(strstr(label,"Unknown purpose"));
  local_servers[1].port=4461;
  server_label("127.0.0.1:4461",label,sizeof(label)); assert(strstr(label,"Bot Battle Dome"));
  server_label("127.0.0.1:4460",label,sizeof(label)); assert(!strstr(label,"Bot Battle Dome"));
  puts("Server labels: exact address, local ports, shared replay port and configured port passed");
}
