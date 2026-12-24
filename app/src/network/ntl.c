#include "../ui/tooltips.h"
#include "../game/frame_pacer.h"
#include "../game/video_export.h"
#include "ntl.h"
#include "../ui/skin_gradient.h"
#include "server.h"
#include "network_pump.h"
#include "../game/perf_trace.h"
#include "ntl_protocol.h"
#include "team_membership.h"
#include "credential_store.h"
#include "../user.h"
#include "../ui/viewport.h"
#include "../ui/personal_tag.h"
#include "../game/native_preferences.h"
#include "../game/native_shortcuts.h"
#include "../game/death_review.h"
#include "../game/target_marker.h"
#include "../game/ntl_tags.h"
#include "../ui/team_minimap.h"
#include "../ui/team_status.h"
#include "../ui/chat_input.h"
#include "utf8_text.h"
#include "server_address.h"
#include "callback.h"
#include "../ui/toast.h"
#include "../ui/screenshot.h"
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <mmsystem.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include "../platform/display_timing.h"
static display_timing display_clock;
#else
#include "../platform/compat.h"
#include <curl/curl.h>
#include <stdlib.h>
#ifndef __APPLE__
#include <sys/random.h>
#endif
typedef CURL* HINTERNET;
#endif
#include <math.h>

static struct {
  CRITICAL_SECTION lock;
  HANDLE stop, wake, thread;
  bool enabled;
  unsigned generation, revision;
  ntl_request request;
  ntl_reply reply;
  ULONGLONG updated;
  char status[256];
  char reply_server[161];
} shared;
static ntl_reply visible, previous;
static team_status_view roster;
static team_membership membership;
static unsigned revision;
static char status[256]="Team disconnected", auth[513], team[513], prefix[9], draft[901];
static wchar_t credentials_path[32768];
static network_wait_state network_wait;
static team_profiles profiles;
static tuser_data* team_key_user;          // saved key pairs (NTL "Saved keys"), protected on disk
static char key_name[65];               // name of the pair in the boxes ("team name / key owner")
static char key_status[192];
typedef struct { char nick[257],text[2048],time[9]; } chat_line;
static chat_line history[160];
static char visible_server[161],own_identity[257];
static bool options_open,chat_at_bottom=true;
static int history_count, history_start;
static bool capture_mouse, chat_typing, active, scroll_chat, demo;
static bool sos_on;                     // NTL SOS flag (S S)
static chat_edit chat_editor;
#define panel native_prefs.team_panel
#define cap_choice native_prefs.frame_cap
#define scale_choice native_prefs.render_scale
static ULONGLONG updated;
static LARGE_INTEGER frequency;
static double next_frame, last_frame, stats_at;
static float samples[600], average, p99;
static int sample_count, sample_next, slow_frames;
static double now_ms(void) { LARGE_INTEGER q; QueryPerformanceCounter(&q); return q.QuadPart*1000.0/frequency.QuadPart; }
static void copy(char* dst, size_t cap, const char* src) { snprintf(dst,cap,"%s",src); }
static void log_line(const char* nick, const char* text) {
  if (!*text) return;
  int slot=(history_start+history_count)%160;
  if (history_count==160) { history_start=(history_start+1)%160; slot=(history_start+159)%160; }
  else history_count++;
  utf8_copy(history[slot].nick,sizeof(history[slot].nick),nick);
  utf8_copy(history[slot].text,sizeof(history[slot].text),text);
  SYSTEMTIME time; GetLocalTime(&time);
  snprintf(history[slot].time,sizeof(history[slot].time),"%02u:%02u:%02u",time.wHour,time.wMinute,time.wSecond);
  scroll_chat=true;
}

#ifdef _WIN32
// Synchronous HTTP is confined to this worker. The renderer never waits for it.
static char* fetch(HINTERNET connection, const ntl_request* input, DWORD* error) {
  char* path=calloc(32768,1); wchar_t* wide=calloc(32768,sizeof(wchar_t));
  char* body=NULL; HINTERNET request=NULL;
  *error=ERROR_INVALID_DATA;
  if (!path || !wide || !ntl_build_path(input,path,32768)) goto done;
  if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,wide,32768)) goto done;
  request=WinHttpOpenRequest(connection,L"GET",wide,NULL,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE);
  if (!request) goto failed;
  DWORD disabled=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES;
  if (!WinHttpSetOption(request,WINHTTP_OPTION_DISABLE_FEATURE,&disabled,sizeof(disabled))) goto failed;
  if (!WinHttpSendRequest(request,L"Cache-Control: no-store\r\n",-1,NULL,0,0,0) || !WinHttpReceiveResponse(request,NULL)) goto failed;
  DWORD status_code=0,size=sizeof(status_code);
  if (!WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&status_code,&size,NULL)) goto failed;
  if (status_code!=200) { *error=status_code; goto done; }
  body=calloc(1048577,1);
  if (!body) { *error=ERROR_NOT_ENOUGH_MEMORY; goto done; }
  DWORD total=0,received=0;
  ULONGLONG deadline=GetTickCount64()+6000;
  for (;;) {
    if (WaitForSingleObject(shared.stop,0)==WAIT_OBJECT_0 || GetTickCount64()>deadline) { *error=ERROR_TIMEOUT; goto bad_body; }
    if (!WinHttpReadData(request,body+total,min(16384,1048576-total),&received)) { *error=GetLastError(); goto bad_body; }
    if (!received) break;
    total+=received;
    if (total>=1048576) { *error=ERROR_INSUFFICIENT_BUFFER; goto bad_body; }
  }
  if (memchr(body,0,total)) { *error=ERROR_INVALID_DATA; goto bad_body; }
  *error=0; goto done;
failed: *error=GetLastError(); goto done;
bad_body: free(body); body=NULL;
done:
  if (request) WinHttpCloseHandle(request);
  if (path) { SecureZeroMemory(path,32768); free(path); }
  if (wide) { SecureZeroMemory(wide,32768*sizeof(wchar_t)); free(wide); }
  return body;
}
static HINTERNET http_connect(HINTERNET* session) {
  *session=WinHttpOpen(L"SlitherNative/0.1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
  if (*session) WinHttpSetTimeouts(*session,2000,2000,3000,3000);
  return *session ? WinHttpConnect(*session,L"ntl-slither.com",443,0) : NULL;
}
static void http_close(HINTERNET session,HINTERNET connection) {
  if(connection) WinHttpCloseHandle(connection);
  if(session) WinHttpCloseHandle(session);
}
#else
// The same request through libcurl (part of macOS). Redirects and cookies stay off, https only.
typedef struct { char* body; size_t total; DWORD error; } http_sink;
static size_t http_store(char* data,size_t size,size_t count,void* user) {
  http_sink* sink=user; size_t length=size*count;
  if (!sink->body) sink->body=calloc(1048577,1);
  if (!sink->body) { sink->error=ERROR_NOT_ENOUGH_MEMORY; return 0; }
  if (sink->total+length>=1048576) { sink->error=ERROR_INSUFFICIENT_BUFFER; return 0; }
  memcpy(sink->body+sink->total,data,length); sink->total+=length; return length;
}
static int http_progress(void* user,curl_off_t a,curl_off_t b,curl_off_t c,curl_off_t d) {
  (void)user; (void)a; (void)b; (void)c; (void)d;
  return WaitForSingleObject(shared.stop,0)==WAIT_OBJECT_0;           // stop at once when closing
}
static char* fetch(HINTERNET curl, const ntl_request* input, DWORD* error) {
  char* path=calloc(32768,1); char* url=calloc(32800,1);
  http_sink sink={0}; struct curl_slist* headers=NULL;
  *error=ERROR_INVALID_DATA;
  if (!path || !url || !ntl_build_path(input,path,32768)) goto done;
  snprintf(url,32800,"https://ntl-slither.com%s",path);
  headers=curl_slist_append(NULL,"Cache-Control: no-store");
  curl_easy_reset(curl);
  curl_easy_setopt(curl,CURLOPT_URL,url);
#if LIBCURL_VERSION_NUM >= 0x075500
  curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"https");
#else
  curl_easy_setopt(curl,CURLOPT_PROTOCOLS,(long)CURLPROTO_HTTPS);
#endif
  curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L);
  curl_easy_setopt(curl,CURLOPT_HTTPHEADER,headers);
  curl_easy_setopt(curl,CURLOPT_USERAGENT,"SlitherNative/0.1");
  curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
  curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT_MS,2000L);
  curl_easy_setopt(curl,CURLOPT_TIMEOUT_MS,6000L);
  curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,http_store);
  curl_easy_setopt(curl,CURLOPT_WRITEDATA,&sink);
  curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);
  curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,http_progress);
  CURLcode code=curl_easy_perform(curl);
  long status_code=0; curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status_code);
  if (code!=CURLE_OK) {
    *error=sink.error ? sink.error : code==CURLE_OPERATION_TIMEDOUT || code==CURLE_ABORTED_BY_CALLBACK ? ERROR_TIMEOUT : 12000ul+code;
    goto bad_body;
  }
  if (status_code!=200) { *error=(DWORD)status_code; goto bad_body; }
  if (!sink.body) sink.body=calloc(1,1);
  if (!sink.body) { *error=ERROR_NOT_ENOUGH_MEMORY; goto done; }
  if (memchr(sink.body,0,sink.total)) { *error=ERROR_INVALID_DATA; goto bad_body; }
  *error=0; goto done;
bad_body: if (sink.body) { SecureZeroMemory(sink.body,sink.total); free(sink.body); } sink.body=NULL;
done:
  curl_slist_free_all(headers);
  if (path) { SecureZeroMemory(path,32768); free(path); }
  if (url) { SecureZeroMemory(url,32800); free(url); }
  return sink.body;
}
static HINTERNET http_connect(HINTERNET* session) { *session=NULL; return curl_easy_init(); }
static void http_close(HINTERNET session,HINTERNET connection) { (void)session; if (connection) curl_easy_cleanup(connection); }
#endif
static DWORD WINAPI worker(void* unused) {
  (void)unused;
  HINTERNET session=NULL, connection=http_connect(&session);
  ntl_reply* reply=calloc(1,sizeof(*reply));
  HANDLE events[]={shared.stop,shared.wake}; DWORD delay=INFINITE; unsigned failures=0;
  while (WaitForMultipleObjects(2,events,FALSE,delay)!=WAIT_OBJECT_0) {
    ntl_request request; unsigned generation; bool enabled;
    EnterCriticalSection(&shared.lock);
    enabled=shared.enabled; generation=shared.generation; request=shared.request;
    // Consume once, even if the response is lost: never replay a chat automatically.
    SecureZeroMemory(shared.request.message,sizeof(shared.request.message));
    shared.request.target[0]=0;
    LeaveCriticalSection(&shared.lock);
    if (!enabled) { SecureZeroMemory(&request,sizeof(request)); delay=INFINITE; failures=0; continue; }
    DWORD error=ERROR_NOT_READY;
    char* body=connection && reply ? fetch(connection,&request,&error) : NULL;
    int parsed=body ? ntl_parse(body,request.nick,reply) : 2;
    EnterCriticalSection(&shared.lock);
    if (shared.enabled && generation==shared.generation) {
      if (body && parsed==0) {
        shared.reply=*reply; shared.updated=GetTickCount64(); failures=0;
        copy(shared.reply_server,sizeof(shared.reply_server),request.playing ? request.server : "");
        copy(shared.status,sizeof(shared.status),reply->own_echo ? "NTL connection verified · Refreshes every 4 seconds" : "Response received · Waiting for presence confirmation");
        if (request.message[0]) {
          bool echo=false;
          for(int i=0;i<reply->count;i++) if (!strcmp(reply->rows[i].nick,request.nick) && strstr(reply->rows[i].message,request.message)) echo=true;
          copy(shared.status,sizeof(shared.status),echo ? "Chat message confirmed on server" : "Chat request completed · Delivery unconfirmed");
        }
      } else if (body && parsed==1) {
        shared.enabled=false;
        SecureZeroMemory(&shared.request,sizeof(shared.request));
        copy(shared.status,sizeof(shared.status),"Team key rejected · Check both keys");
      } else {
        failures++;
        snprintf(shared.status,sizeof(shared.status),request.message[0] ? "Delivery uncertain (%lu) · No automatic resend" : "NTL response error (%lu) · Reconnecting",error);
      }
      shared.revision++;
    }
    bool still_enabled=shared.enabled;
    LeaveCriticalSection(&shared.lock);
    if (body) { SecureZeroMemory(body,strlen(body)); free(body); }
    SecureZeroMemory(&request,sizeof(request));
    delay=still_enabled ? min(30000,4000*(1+failures)) : INFINITE;
  }
  free(reply);
  http_close(session,connection);
  return 0;
}
void ntl_init(void) {
  game_network_wait_init(&network_wait);
  if(credential_store_path(credentials_path,32768) && credential_store_load_profiles(credentials_path,&profiles) && profiles.count) {
    const team_profile* p=&profiles.items[profiles.selected>=0 ? profiles.selected : 0];
    copy(auth,sizeof(auth),p->auth); copy(team,sizeof(team),p->team); copy(key_name,sizeof(key_name),p->name);
    snprintf(key_status,sizeof(key_status),"%d saved team keys · '%s' selected",profiles.count,p->name);
  }
  InitializeCriticalSection(&shared.lock);
  shared.stop=CreateEventW(NULL,TRUE,FALSE,NULL);
  shared.wake=CreateEventW(NULL,FALSE,FALSE,NULL);
  unsigned char bytes[8];
#ifdef _WIN32
  bool random_ok=BCryptGenRandom(NULL,bytes,8,BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0;
#elif defined(__APPLE__)
  arc4random_buf(bytes,8); bool random_ok=true;
#else
  bool random_ok=getrandom(bytes,8,0)==8;
#endif
  if (random_ok) {
    const char alphabet[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    for(int i=0;i<8;i++) prefix[i]=alphabet[bytes[i]%62];
  }
#ifndef _WIN32
  curl_global_init(CURL_GLOBAL_DEFAULT);              // before the worker thread uses curl
#endif
  if(shared.stop && shared.wake && prefix[0]) shared.thread=CreateThread(NULL,0,worker,NULL,0,NULL);
  if(!shared.thread) copy(status,sizeof(status),"Could not start NTL network worker");
  QueryPerformanceFrequency(&frequency);
#ifdef _WIN32
  timeBeginPeriod(1);
#endif
}
void ntl_destroy(void) {
  game_network_wait_destroy(&network_wait);
  if(shared.stop) SetEvent(shared.stop);
  if(shared.thread) { WaitForSingleObject(shared.thread,INFINITE); CloseHandle(shared.thread); }
  if(shared.stop) CloseHandle(shared.stop);
  if(shared.wake) CloseHandle(shared.wake);
  DeleteCriticalSection(&shared.lock);
  SecureZeroMemory(&shared,sizeof(shared)); SecureZeroMemory(auth,sizeof(auth)); SecureZeroMemory(team,sizeof(team));
  SecureZeroMemory(&profiles,sizeof(profiles));
#ifdef _WIN32
  display_timing_close(&display_clock);
  timeEndPeriod(1);
#else
  curl_global_cleanup();
#endif
}
bool ntl_mouse_captured(void) { return capture_mouse || native_settings_open; }
bool ntl_chat_typing(void) { return chat_typing && panel && !native_settings_open && !options_open; }
bool ntl_is_teammate(tenv* env,int sid) {
  if(sid<0 || sid>65535 || !active || !updated || GetTickCount64()-updated>10000 || strcmp(visible_server,env->usr->usrs.ipv4)) return false;
  return team_membership_has(&membership,sid);
}
int ntl_teammate_tag(tenv* env,int sid) {
  if(!ntl_is_teammate(env,sid)) return -2;
  for(int i=0;i<visible.count;i++) {
    const ntl_member* m=&visible.rows[i];
    if(m->sid==sid && !strcmp(m->server,env->usr->usrs.ipv4) && strcmp(m->nick,own_identity)) return m->tag;
  }
  return -2;
}
// My name on the NTL team server: my id, then my nickname. With no nickname NTL's server leaves
// me out of the team, so then a stand-in name goes instead (teammates see "NoName").
static void team_identity(const char* nickname,char* out,size_t cap) {
  const char* n=nickname; while(*n==' ') n++;
  snprintf(out,cap,"%s%s",prefix,*n ? nickname : "NoName");
}
const char* ntl_own_identity(tenv* env) {
  static char identity[257];
  team_identity(env->usr->usrs.nickname,identity,sizeof(identity));
  return identity;
}
void ntl_lightweight_settings(user_settings* settings) {
  for(int i=0;i<2;i++) {
    gameplay_mode* m=&settings->modes[i];
    m->food_float=false; m->food_flicker=false; m->show_shadows=false;
    m->show_boost=false; m->show_accessories=false; m->death_effect=false;
  }
}
static int float_compare(const void* a,const void* b) { float x=*(const float*)a,y=*(const float*)b; return (x>y)-(x<y); }
static void update_stats(void) {
  double t=now_ms();
  if(last_frame && t-last_frame<2000) { samples[sample_next++]=(float)(t-last_frame); sample_next%=600; if(sample_count<600) sample_count++; }
  last_frame=t;
  if(t-stats_at>1000 && sample_count) {
    float sorted[600],sum=0; slow_frames=0;
    memcpy(sorted,samples,sample_count*sizeof(float));
    for(int i=0;i<sample_count;i++) { sum+=sorted[i]; if(sorted[i]>33.34f) slow_frames++; }
    qsort(sorted,sample_count,sizeof(float),float_compare);
    average=sum/sample_count; p99=sorted[(sample_count-1)*99/100]; stats_at=t;
  }
}
// A teammate's name as shown: their NTL nick without its 8-letter id ("이름 없음" when they have none).
static void member_name(const char* nick,char* out,size_t cap) {
  ntl_plain(strlen(nick)>=8?nick+8:nick,out,cap);
  if(!out[0]) copy(out,cap,"Unnamed");
}
static void read_snapshot(tenv* env) {
  if(!TryEnterCriticalSection(&shared.lock)) return;
  active=shared.enabled;
  if(revision!=shared.revision) {
    revision=shared.revision;
    if(!demo) { visible=shared.reply; updated=shared.updated; copy(visible_server,sizeof(visible_server),shared.reply_server); }
    copy(status,sizeof(status),shared.status);
  }
  LeaveCriticalSection(&shared.lock);
  for(int i=0;i<visible.count;) {             // me under the name I had before renaming (until NTL forgets it): not a teammate
    if(prefix[0] && !strncmp(visible.rows[i].nick,prefix,8) && strcmp(visible.rows[i].nick,own_identity)) {
      memmove(&visible.rows[i],&visible.rows[i+1],sizeof(visible.rows[0])*(size_t)(visible.count-i-1)); visible.count--;
    } else i++;
  }
  for(int i=0;i<visible.count;i++) {
    ntl_member* m=&visible.rows[i]; const char* old="";
    for(int j=0;j<previous.count;j++) if(!strcmp(m->nick,previous.rows[j].nick)) { old=previous.rows[j].message; break; }
    if(strcmp(m->message,old) && m->message[0]) {
      const char* delta=!strncmp(m->message,old,strlen(old)) ? m->message+strlen(old) : m->message;
      char plain[2048],name[257]; ntl_plain(delta,plain,sizeof(plain)); member_name(m->nick,name,sizeof(name)); log_line(name,plain);
    }
  }
  team_membership_build(&membership,&visible,own_identity,visible_server);
  team_status_build(&roster,&visible,own_identity,visible_server);
  if(active && updated && GetTickCount64()-updated<=10000 && !strcmp(visible_server,env->usr->usrs.ipv4)) {
    const char* current=visible_server;
    for(int i=0;i<visible.count;i++) if(!strcmp(visible.rows[i].nick,own_identity)) current=visible.rows[i].server;
    for(int i=0;i<visible.count;i++)
      if(!strcmp(visible.rows[i].server,current)) target_marker_receive(env,visible.rows[i].target);
  }
  for(int i=0;i<visible.count;i++) {          // a teammate turned SOS on: tell the player
    const ntl_member* m=&visible.rows[i];
    if(!m->sos || !strcmp(m->nick,own_identity) || strlen(m->nick)<=8) continue;
    bool before=false;
    for(int j=0;j<previous.count;j++) if(!strcmp(m->nick,previous.rows[j].nick)) { before=previous.rows[j].sos; break; }
    if(!before) {
      char name[257],text[400]; member_name(m->nick,name,sizeof(name));
      bool here=!strcmp(m->server,env->usr->usrs.ipv4);
      snprintf(text,sizeof(text),"SOS · %s%s",name,here ? " (same server)" : m->server[0] ? " (different server)" : "");
      toast_show(text,1,.4f,.35f,5);
    }
  }
  // This copy is performed only when an NTL snapshot changed (see caller).
  previous=visible;
}
static void strip_spaces(char* text) {
  char* out=text; for(char* c=text;*c;c++) if(*c!=' ' && *c!='\t' && *c!='\r' && *c!='\n') *out++=*c; *out=0;
}
static void trim(char* text) {
  size_t n=strlen(text); while(n && text[n-1]==' ') text[--n]=0;
  size_t lead=strspn(text," "); if(lead) memmove(text,text+lead,strlen(text+lead)+1);
}
static void fill_from_profile(int index) {
  if(index<0 || index>=profiles.count) { auth[0]=team[0]=key_name[0]=0; return; }
  copy(auth,sizeof(auth),profiles.items[index].auth); copy(team,sizeof(team),profiles.items[index].team);
  copy(key_name,sizeof(key_name),profiles.items[index].name);
}
static bool write_profiles(void) {
  return credentials_path[0] && credential_store_save_profiles(credentials_path,&profiles);
}
// NTL "Save": the boxes become a saved pair under their name (a pair with that name is replaced).
static bool save_team_keys(void) {
  strip_spaces(auth); strip_spaces(team); trim(key_name);
  if(strlen(auth)<16 || strlen(team)<16) {
    copy(key_status,sizeof(key_status),"Enter both authentication key and team ID before saving. Pasting is recommended.");
    return false;
  }
  if(!strchr(team,'-') && strchr(auth,'-')) {      // pasted the other way round (the team ID has '-')
    char swap[513]; copy(swap,sizeof(swap),auth); copy(auth,sizeof(auth),team); copy(team,sizeof(team),swap);
    SecureZeroMemory(swap,sizeof(swap));
  }
  int index=-1;
  for(int i=0;i<profiles.count;i++) if(key_name[0] && !strcmp(profiles.items[i].name,key_name)) index=i;
  if(index<0) {
    if(profiles.count>=TEAM_PROFILE_MAX) { snprintf(key_status,sizeof(key_status),"At most %d team keys can be saved. Delete one first.",TEAM_PROFILE_MAX); return false; }
    index=profiles.count++;
    if(!key_name[0]) snprintf(key_name,sizeof(key_name),"Team key %d",index+1);
  }
  team_profile* p=&profiles.items[index];
  copy(p->name,sizeof(p->name),key_name); copy(p->auth,sizeof(p->auth),auth); copy(p->team,sizeof(p->team),team);
  profiles.selected=index;
  if(write_profiles()) snprintf(key_status,sizeof(key_status),"'%s' saved · %d saved team keys",key_name,profiles.count);
  else copy(key_status,sizeof(key_status),"Could not save team key. The entered key was not saved.");
  return true;
}
static void delete_team_keys(void) {
  int index=-1;
  for(int i=0;i<profiles.count;i++) if(!strcmp(profiles.items[i].name,key_name)) index=i;
  if(index<0) { copy(key_status,sizeof(key_status),"Select a team key to delete."); return; }
  char removed[65]; copy(removed,sizeof(removed),profiles.items[index].name);
  memmove(&profiles.items[index],&profiles.items[index+1],(size_t)(profiles.count-index-1)*sizeof(team_profile));
  profiles.count--; SecureZeroMemory(&profiles.items[profiles.count],sizeof(team_profile));
  profiles.selected=profiles.count ? (index<profiles.count ? index : profiles.count-1) : -1;
  fill_from_profile(profiles.selected);
  if(write_profiles()) snprintf(key_status,sizeof(key_status),"'%s' deleted · %d team keys remaining",removed,profiles.count);
  else copy(key_status,sizeof(key_status),"Could not update the team key file");
}
static void choose_profile(int index) {
  fill_from_profile(index);
  if(index>=0 && index<profiles.count && profiles.selected!=index) { profiles.selected=index; write_profiles(); }
  if(index>=0 && index<profiles.count) snprintf(key_status,sizeof(key_status),"'%s' selected",profiles.items[index].name);
}
static void connect_team(tuser_data* usr) {
  if(!shared.thread) return;
  strip_spaces(auth); strip_spaces(team);
  if(strlen(auth)<16 || strlen(team)<16) { copy(status,sizeof(status),"Authentication key and team ID are required"); return; }   // (no nickname needed: see team_identity)
  save_team_keys();
  EnterCriticalSection(&shared.lock);
  copy(shared.request.auth,sizeof(shared.request.auth),auth); copy(shared.request.team,sizeof(shared.request.team),team);
  team_identity(usr->usrs.nickname,own_identity,sizeof(own_identity));
  copy(shared.request.nick,sizeof(shared.request.nick),own_identity);
  shared.enabled=true; shared.generation++; shared.updated=0; memset(&shared.reply,0,sizeof(shared.reply));
  LeaveCriticalSection(&shared.lock);
  active=true; memset(&visible,0,sizeof(visible)); memset(&previous,0,sizeof(previous)); memset(&roster,0,sizeof(roster)); updated=0; history_count=history_start=0;
  SecureZeroMemory(auth,sizeof(auth)); SecureZeroMemory(team,sizeof(team)); copy(status,sizeof(status),"Checking connection"); SetEvent(shared.wake);
}
static void disconnect_team(void) {
  EnterCriticalSection(&shared.lock); shared.enabled=false; shared.generation++; SecureZeroMemory(&shared.request,sizeof(shared.request)); LeaveCriticalSection(&shared.lock);
  target_marker_clear_team(); active=demo=sos_on=false; visible.count=previous.count=0; memset(&roster,0,sizeof(roster)); updated=0; history_count=history_start=0; copy(status,sizeof(status),"Team disconnected"); SetEvent(shared.wake);
  fill_from_profile(profiles.selected);
}
static void team_key_list(const char* label) {
  const char* preview=profiles.selected>=0 && profiles.selected<profiles.count ? profiles.items[profiles.selected].name : "No saved team keys";
  igSetNextItemWidth(260);
  if(igBeginCombo(label,preview,0)) {
    for(int i=0;i<profiles.count;i++) {
      igPushID_Int(i);
      if(igSelectable_Bool(profiles.items[i].name,i==profiles.selected,0,(ImVec2){0})) {
        if(active && !demo) { disconnect_team(); choose_profile(i); connect_team(team_key_user); }
        else choose_profile(i);
      }
      igPopID();
    }
    if(!active && igSelectable_Bool("+ Add team key",false,0,(ImVec2){0})) {
      auth[0]=team[0]=key_name[0]=0; copy(key_status,sizeof(key_status),"Enter a name, authentication key and team ID, then save.");
    }
    if(!profiles.count) igTextDisabled("Saved keys appear here");
    igEndCombo();
  }
}
static void send_chat(void) {
  char encoded[5401];
  if(!ntl_encode_chat(draft,encoded,sizeof(encoded))) { copy(status,sizeof(status),"Check the message (maximum 900 bytes)"); return; }
  if(demo) { log_line("Me (demo)",draft); draft[0]=0; return; }
  EnterCriticalSection(&shared.lock);
  if(shared.enabled) {
    size_t pending=strlen(shared.request.message),length=strlen(encoded);
    if(pending+length+(pending?4:0)<sizeof(shared.request.message)) {
      if(pending) strcat(shared.request.message,"<br>");
      strcat(shared.request.message,encoded); draft[0]=0;
      copy(status,sizeof(status),"Sending message"); SetEvent(shared.wake);
    } else copy(status,sizeof(status),"Wait for the previous message to finish sending.");
  }
  LeaveCriticalSection(&shared.lock);
}
static void queue_message(const char* text) {
  char encoded[5401]; if(!ntl_encode_chat(text,encoded,sizeof(encoded))) return;
  EnterCriticalSection(&shared.lock);
  if(shared.enabled) {
    size_t pending=strlen(shared.request.message),length=strlen(encoded);
    if(pending+length+(pending?4:0)<sizeof(shared.request.message)) {
      if(pending) strcat(shared.request.message,"<br>");
      strcat(shared.request.message,encoded); SetEvent(shared.wake);
    }
  }
  LeaveCriticalSection(&shared.lock);
}
bool ntl_sos(void) { return sos_on; }
void ntl_clear_chat(void) { history_count=history_start=0; chat_at_bottom=true; }
void ntl_toggle_sos(void) {
  if(!active && !demo) { toast_show("Connect to a team before sending SOS (Team settings).",1,.75f,.4f,3); return; }
  sos_on=!sos_on;
  if(sos_on && native_prefs.sos_chat) queue_message("Help me!");     // NTL sends the same line
  toast_show(sos_on ? "SOS active · Teammates see you in red (double-press S to stop)" : "SOS off",sos_on ? 1 : .8f,sos_on ? .4f : .8f,sos_on ? .35f : .8f,2.5);
  EnterCriticalSection(&shared.lock); SetEvent(shared.wake); LeaveCriticalSection(&shared.lock);
}
static void draw_team_minimap(tenv* env) {
  if(death_review.frozen) return;
  tuser_data* usr=env->usr; game_data* game=&usr->gdata;
  if(game->curr_screen!=PLAYING || game->conn!=CONNECTED ||
     usr->r->global.minimap_opacity<=0 || (!active && !demo)) return;
  if(!demo && (!updated || strcmp(visible_server,usr->usrs.ipv4))) return;
  uint64_t age=demo ? 0 : GetTickCount64()-updated;
  const char* server=demo ? "demo" : usr->usrs.ipv4;
  for(int i=0;i<visible.count;i++)
    if(!strcmp(visible.rows[i].nick,own_identity)) { server=visible.rows[i].server; break; }
  const float* circle=usr->r->global.minimap_circ;
  ImDrawList* draw=igGetBackgroundDrawList(igGetMainViewport());
  const ntl_member* hovered=NULL;
  ImVec2 mouse=igGetIO_Nil()->MousePos;
  for(int i=0;i<visible.count;i++) {
    ntl_member* member=&visible.rows[i]; float point[2];
    if(!team_minimap_point(member,server,own_identity,age,circle[0],circle[1],circle[2],
        game->data.grd,game->data.flux_grd,point)) continue;
    ImVec2 p={point[0],point[1]};
    ImDrawList_AddCircleFilled(draw,p,4.7f,0xff101010,12);
    ImDrawList_AddCircleFilled(draw,p,3.2f,member->sos ? 0xff6363ff : 0xff9ce978,12);
    if(member->sos) ImDrawList_AddCircle(draw,p,6.5f,0xff6363ff,16,1.2f);
    if((mouse.x-p.x)*(mouse.x-p.x)+(mouse.y-p.y)*(mouse.y-p.y)<81) hovered=member;
  }
  if(hovered) {
    char name[257]; member_name(hovered->nick,name,sizeof(name));
    ImFont* font=usr->imgui_data.regular_font[FONT_SIZE_SMALL]; igPushFont(font,font->LegacySize);
    ui_set_tooltip("%s%s\nScore %d · %llu seconds ago%s",name,hovered->sos ? " · SOS" : "",hovered->score,
      (unsigned long long)(age/1000),demo ? " · Demo position" : "");
    igPopFont();
  }
}
static bool fresh_roster(void) {
  return !demo && active && updated && GetTickCount64()-updated<=10000;
}
// A teammate's server as an address the client can connect to (NTL sends "IP:port" or a name).
static bool joinable(const char* server,char out[MAX_IPV4_LEN+1]) {
  if(!server[0] || !strcmp(server,"_GAME_MENU_") || strlen(server)>MAX_IPV4_LEN) return false;
  for(const char* c=server;*c;c++) if((unsigned char)*c<=' ') return false;
  if(server_address_clean(server,out)) return true;
  if(!strchr(server,'.')) return false;
  snprintf(out,MAX_IPV4_LEN+1,"%s",server); return true;
}
bool ntl_join_server(tenv* env,const char* address) {
  game_data* game=&env->usr->gdata; user_settings* settings=&env->usr->usrs;
  char clean[MAX_IPV4_LEN+1];
  if(!joinable(address,clean) || game->conn==CONNECTING) return false;
  if(game->conn==CONNECTED && game->connection) {
    // Same path as the restart key: the game closes, then connects again to the new address.
    server_note_end("join teammate's server %s",clean);
    snprintf(settings->ipv4,sizeof(settings->ipv4),"%s",clean);
    game->connection->is_closing=true;
    game->restart_req=true;
  } else {
    snprintf(settings->ipv4,sizeof(settings->ipv4),"%s",clean);
    game->conn=CONNECTING; game->curr_screen=PLAYING;
    glfwSetTime(0);
    server_connect(env);
  }
  return true;
}
int ntl_team_servers(ntl_team_server* out,int capacity) {
  if(!fresh_roster() || capacity<=0) return 0;
  int n=0;
  for(int i=0;i<roster.count;i++) {
    const team_status_row* row=&roster.rows[i];
    char address[MAX_IPV4_LEN+1];
    if(row->self || row->menu || !joinable(row->server,address)) continue;
    int k=0; while(k<n && strcmp(out[k].address,address)) k++;
    if(k==n) { if(n==capacity) continue; memset(&out[n],0,sizeof(out[n])); snprintf(out[n].address,sizeof(out[n].address),"%s",address); n++; }
    size_t used=strlen(out[k].names);
    if(used+strlen(row->name)+3<sizeof(out[k].names)) snprintf(out[k].names+used,sizeof(out[k].names)-used,"%s%s",used?", ":"",row->name);
    out[k].count++;
  }
  for(int i=1;i<n;i++) for(int j=i;j>0 && out[j].count>out[j-1].count;j--) { ntl_team_server t=out[j]; out[j]=out[j-1]; out[j-1]=t; }
  return n;
}
// FPS and ping at the bottom centre, above the safe-wall label while playing.
static __attribute__((unused)) void draw_net_stats(tenv* env) {
  if(!native_prefs.net_stats) return;
  game_data* game=&env->usr->gdata;
  bool playing=game->curr_screen==PLAYING && game->conn==CONNECTED;
  int fps=average>0 ? (int)lroundf(1000/average) : 0;
  int ping=playing && game->data.ping>0 ? game->data.ping : -1;
  char fps_text[24],ping_text[32];
  snprintf(fps_text,sizeof(fps_text),"%d FPS",fps);
  if(ping>=0) snprintf(ping_text,sizeof(ping_text),"Ping %d ms",ping); else snprintf(ping_text,sizeof(ping_text),"Ping —");
  ImVec4 fps_color=fps>=55?(ImVec4){.55f,.95f,.6f,.95f}:fps>=30?(ImVec4){1,.85f,.35f,.95f}:(ImVec4){1,.45f,.4f,.95f};
  ImVec4 ping_color=ping<0?(ImVec4){1,1,1,.45f}:ping<80?(ImVec4){.55f,.95f,.6f,.95f}:ping<150?(ImVec4){1,.85f,.35f,.95f}:(ImVec4){1,.45f,.4f,.95f};
  ImFont* font=env->usr->imgui_data.regular_font[FONT_SIZE_SMALL];
  float size=font->LegacySize; ImVec2 a,b; const char* gap="   ";
  igPushFont(font,size);
  igCalcTextSize(&a,fps_text,NULL,false,-1); igCalcTextSize(&b,ping_text,NULL,false,-1);
  ImVec2 g; igCalcTextSize(&g,gap,NULL,false,-1);
  igPopFont();
  float width=a.x+g.x+b.x, x=env->ctx->size[0]/2.0f-width/2;
  float y=env->ctx->size[1]-10-a.y-(playing ? a.y+6 : 0);
  ImDrawList* draw=igGetForegroundDrawList_ViewportPtr(NULL);
  ImU32 shadow=igColorConvertFloat4ToU32((ImVec4){0,0,0,.7f});
  ImDrawList_AddText_FontPtr(draw,font,size,(ImVec2){x+1,y+1},shadow,fps_text,NULL,0,NULL);
  ImDrawList_AddText_FontPtr(draw,font,size,(ImVec2){x,y},igColorConvertFloat4ToU32(fps_color),fps_text,NULL,0,NULL);
  float px=x+a.x+g.x;
  ImDrawList_AddText_FontPtr(draw,font,size,(ImVec2){px+1,y+1},shadow,ping_text,NULL,0,NULL);
  ImDrawList_AddText_FontPtr(draw,font,size,(ImVec2){px,y},igColorConvertFloat4ToU32(ping_color),ping_text,NULL,0,NULL);
}
static void draw_team_status(tenv* env) {
  if(!native_prefs.team_status) return;
  igSetNextWindowPos((ImVec2){12,100},ImGuiCond_FirstUseEver,(ImVec2){0});
  igSetNextWindowSize((ImVec2){fminf(650,env->ctx->size[0]-24),250},ImGuiCond_FirstUseEver);
  igSetNextWindowSizeConstraints((ImVec2){320,120},(ImVec2){fmaxf(320,env->ctx->size[0]-24),fmaxf(120,env->ctx->size[1]-48)},NULL,NULL);
  igSetNextWindowBgAlpha(.76f);
  bool open=igBegin("Team status",&native_prefs.team_status,ImGuiWindowFlags_NoDocking);
  if(open) {
    bool stale=!demo && (!active || !updated || GetTickCount64()-updated>10000);
    if(demo) igTextColored((ImVec4){1,.8f,.35f,1},"Offline demo · Not real teammates or measurements");
    else if(!active) igTextDisabled("Team disconnected · Press F8 and open connection settings.");
    else if(!updated) igTextDisabled("Waiting for teammate information.");
    else igTextColored(stale?(ImVec4){1,.65f,.3f,1}:(ImVec4){.6f,.9f,.75f,1},
      "%d members · %d playing · %d servers · Updated %llu seconds ago%s",roster.count,roster.playing,roster.servers,
      (unsigned long long)((GetTickCount64()-updated)/1000),stale?" · Stale information":"");
    if(!active && !demo && igSmallButton("Team connection")) options_open=true;
    if(igBeginTable("team-status-table",5,ImGuiTableFlags_RowBg|ImGuiTableFlags_BordersInnerH|ImGuiTableFlags_Resizable|ImGuiTableFlags_ScrollX|ImGuiTableFlags_ScrollY,
        (ImVec2){0,-igGetTextLineHeightWithSpacing()},0)) {
      igTableSetupColumn("Teammate",ImGuiTableColumnFlags_WidthFixed,130,0);
      igTableSetupColumn("Score",ImGuiTableColumnFlags_WidthFixed,65,0);
      igTableSetupColumn("FPS",ImGuiTableColumnFlags_WidthFixed,50,0);
      igTableSetupColumn("Ping (ms)",ImGuiTableColumnFlags_WidthFixed,70,0);
      igTableSetupColumn("Server / status",ImGuiTableColumnFlags_WidthStretch,1,0);
      igTableSetupScrollFreeze(0,1); igTableHeadersRow();
      int count=(active||demo)?roster.count:0;
      bool same_context=demo || (env->usr->gdata.conn==CONNECTED && !strcmp(visible_server,env->usr->usrs.ipv4));
      for(int i=0;i<count;i++) {
        const team_status_row* row=&roster.rows[i];
        igTableNextRow(0,0); igTableSetColumnIndex(0);
        ImVec4 color=stale?(ImVec4){.6f,.6f,.6f,1}:row->sos?(ImVec4){1,.45f,.4f,1}:row->same_server&&same_context?(ImVec4){.55f,.94f,.73f,1}:(ImVec4){.9f,.9f,.9f,1};
        igTextColored(color,"%s%s%s",row->name,row->self?" (me)":"",row->sos?" · SOS":"");
        if(igIsItemHovered(0)) ui_set_tooltip("%s%s",row->name,row->same_server&&same_context?" · Same game server":"");
        igTableSetColumnIndex(1); igText("%d",row->score);
        igTableSetColumnIndex(2); if(!stale && row->fps>=0) igText("%d",row->fps); else igTextDisabled("—");
        igTableSetColumnIndex(3); if(!stale && row->ping>=0) igText("%d",row->ping); else igTextDisabled("—");
        igTableSetColumnIndex(4);
        char address[MAX_IPV4_LEN+1];
        bool here=env->usr->gdata.conn==CONNECTED && joinable(row->server,address) && !strcmp(address,env->usr->usrs.ipv4);
        if(!demo && !stale && !row->self && !row->menu && !here && joinable(row->server,address)) {
          igPushID_Int(i);
          igBeginDisabled(env->usr->gdata.conn==CONNECTING);
          if(igSmallButton("Join")) ntl_join_server(env,row->server);
          igEndDisabled();
          if(igIsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ui_set_tooltip(env->usr->gdata.conn==CONNECTED ? "Leave this game and join %s" : "Join %s",address);
          igPopID();
          igSameLine(0,-1);
        }
        igTextColored(color,"%s%s",row->menu?"Menu / idle":row->server,here&&!row->self?" · Same server":"");
        if(igIsItemHovered(0)) ui_set_tooltip("%s",row->menu?"Not in a game, or on the menu":row->server);
      }
      igEndTable();
    }
    igTextDisabled("— Unknown / stale · Green: same server · Join: switch to teammate's server · Drag to move or resize");
  }
  capture_mouse|=igIsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
  igEnd();
}
// Colored spans share a line and wrap back to the full left edge, as in NTL.
static void draw_chat_line(ImFont* font,const chat_line* line) {
  ImVec2 origin,space; igGetCursorScreenPos(&origin); igGetContentRegionAvail(&space);
  float width=fmaxf(30,space.x),x=0,y=0,size=igGetFontSize(),line_height=size+3;
  const char* spans[]={line->time," ",line->nick," ",line->text};
  const ImU32 colors[]={0xffff901e,0xffffffff,0xe60000ff,0xffffffff,0xe6ffff00};
  ImDrawList* draw=igGetWindowDrawList();
  for(int i=0;i<5;i++) {
    const char* begin=spans[i]; const char* end=begin+strlen(begin);
    while(begin<end) {
      if(*begin=='\n') { x=0; y+=line_height; begin++; continue; }
      if(width-x<1) { x=0; y+=line_height; }
      const char* stop=ImFont_CalcWordWrapPosition(font,size,begin,end,width-x);
      const char* newline=memchr(begin,'\n',end-begin);
      if(newline && stop>newline) stop=newline;
      if(stop<=begin) {
        if(x>0) { x=0; y+=line_height; continue; }
        stop=begin+1; while(stop<end && ((unsigned char)*stop&0xc0)==0x80) stop++;
      }
      ImVec2 measured; igCalcTextSize(&measured,begin,stop,false,-1);
      if(x>0 && measured.x>width-x) { x=0; y+=line_height; continue; }
      ImDrawList_AddText_FontPtr(draw,font,size,(ImVec2){origin.x+x,origin.y+y},colors[i],begin,stop,0,NULL);
      x+=measured.x; begin=stop;
      if(begin<end && *begin!='\n') { x=0; y+=line_height; while(begin<end && *begin==' ') begin++; }
    }
  }
  igDummy((ImVec2){width,y+line_height});
  if(igBeginPopupContextItem("copy-message",ImGuiPopupFlags_MouseButtonRight)) {
    if(igMenuItem_Bool("Copy message",NULL,false,true)) igSetClipboardText(line->text);
    if(igMenuItem_Bool("Copy nickname and message",NULL,false,true)) {
      char text[2400]; snprintf(text,sizeof(text),"%s %s %s",line->time,line->nick,line->text); igSetClipboardText(text);
    }
    igEndPopup();
  }
}
static void draw_chat(tenv* env) {
  float width=fminf(320,env->ctx->size[0]-32),height=fminf(260,env->ctx->size[1]*.4f);
  igSetNextWindowPos((ImVec2){16,fminf(320,env->ctx->size[1]-height-120)},ImGuiCond_FirstUseEver,(ImVec2){0});
  igSetNextWindowSize((ImVec2){width,height},ImGuiCond_FirstUseEver);
  igSetNextWindowSizeConstraints((ImVec2){220,100},(ImVec2){fmaxf(220,env->ctx->size[0]-8),fmaxf(100,env->ctx->size[1]-40)},NULL,NULL);
  igSetNextWindowBgAlpha(.58f);
  ImFont* font=env->usr->imgui_data.regular_font[FONT_SIZE_SMALL]; igPushFont(font,18);
  igPushStyleVar_Float(ImGuiStyleVar_WindowRounding,14);
  igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding,(ImVec2){12,12});
  igPushStyleVar_Vec2(ImGuiStyleVar_ItemSpacing,(ImVec2){6,4});
  igBegin("##ntl_chat",NULL,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoDocking);
  igPushStyleColor_Vec4(ImGuiCol_ChildBg,(ImVec4){0,0,0,0});
  igBeginChild_Str("##team_messages",(ImVec2){0,-igGetFrameHeightWithSpacing()},0,0);
  igPopStyleColor(1);
  if(!history_count) {
    igTextColored((ImVec4){.12f,.56f,1,1},"# %s",active?"Waiting for team messages.":"Team disconnected · Open settings with the button below");
    igTextDisabled("Click to type · Enter sends · Esc returns");
  }
  for(int i=0;i<history_count;i++) {
    int slot=(history_start+i)%160;
    igPushID_Int(slot); draw_chat_line(font,&history[slot]); igPopID();
  }
  if(scroll_chat && chat_at_bottom) igSetScrollHereY(1);
  scroll_chat=false; chat_at_bottom=igGetScrollY()>=igGetScrollMaxY()-8;
  igEndChild();
  igBeginDisabled(!active && !demo);
  igSetNextItemWidth(-38);
  bool typing=false;
  bool send=chat_input(&chat_editor,draft,sizeof(draft),&typing);
  chat_typing=typing;
  if(send) { send_chat(); if(!draft[0]) igSetWindowFocus_Str(NULL); }
  if(typing && igIsKeyPressed_Bool(ImGuiKey_Escape,false)) igSetWindowFocus_Str(NULL);
  igEndDisabled();
  igSameLine(0,6);
  if(igButton("…",(ImVec2){32,0})) igOpenPopup_Str("chat-options",0);
  if(igIsItemHovered(0)) ui_set_tooltip("%s",status);
  if(igBeginPopup("chat-options",0)) {
    igTextWrapped("%s",status);
    if(igMenuItem_Bool("Team connection",NULL,false,true)) options_open=true;
    if(igMenuItem_Bool("Team status",NULL,native_prefs.team_status,true)) native_prefs.team_status=!native_prefs.team_status;
    if(igMenuItem_Bool("Hide chat","F8 / H H",false,true)) panel=false;
    igEndPopup();
  }
  capture_mouse|=typing || igIsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
  igEnd(); igPopStyleVar(3); igPopFont();
}

void ntl_frame(tenv* env) {
  tuser_data* usr=env->usr; game_data* game=&usr->gdata;
  update_stats(); capture_mouse=false; chat_typing=false;
  bool renamed=false;
  if(TryEnterCriticalSection(&shared.lock)) {
    bool changed=revision!=shared.revision;
    ntl_request* r=&shared.request;
    snake* me=game->conn==CONNECTED && game->data.follow_view ? get_snake(game,game->data.snake_id) : NULL;
    r->playing=me && !me->dead;
    r->fps=average>0 ? (int)fminf(10000,roundf(1000/average)) : -1;
    r->ping=r->playing && game->data.ping>0 ? game->data.ping : -1;
    {                                                // NTL: highest ping of the last 10 s
      static ULONGLONG peak_since; static int peak;
      ULONGLONG now=GetTickCount64();
      if(r->ping<0) peak=-1;
      else if(peak<0 || now-peak_since>10000) { peak=r->ping; peak_since=now; }
      else if(r->ping>peak) peak=r->ping;
      r->ping_peak=peak;
    }
    r->sos=sos_on; r->bot=usr->usrs.hotkeys[HOTKEY_BOT].active;
    {                                                // my nickname changed: teammates see the new one (once it has
      static char typed[257]; static ULONGLONG since;  //  stayed the same for a second, not every letter typed;
      char identity[257]; team_identity(usr->usrs.nickname,identity,sizeof(identity));   //  even while a text box has the keyboard)
      ULONGLONG now=GetTickCount64();
      if(strcmp(identity,typed)) { copy(typed,sizeof(typed),identity); since=now; }
      if(shared.enabled && !demo && prefix[0] && strcmp(identity,own_identity) && now-since>=1000) {
        copy(own_identity,sizeof(own_identity),identity); copy(r->nick,sizeof(r->nick),identity); renamed=true;
      }
    }
    if(r->playing) {
      r->x=me->xx; r->y=me->yy; r->sid=me->ntl_id; r->score=game->data.score; r->rank=game->data.rank; r->tag=ntl_tag_own();
      copy(r->server,sizeof(r->server),usr->usrs.ipv4);
      if(shared.enabled && !r->target[0]) target_marker_report(env,r->target,sizeof(r->target));
    }
    else r->target[0]=0;
    LeaveCriticalSection(&shared.lock);
    if(changed) read_snapshot(env);
    if(renamed) SetEvent(shared.wake);
  }
  if(!native_settings_open) draw_team_minimap(env);
  if(sos_on && game->curr_screen==PLAYING) {      // own SOS: a red badge at the top
    ImFont* f=usr->imgui_data.regular_font[FONT_SIZE_SMALL]; const char* t="SOS active · Double-press S to stop";
    ImVec2 ts; igPushFont(f,f->LegacySize); igCalcTextSize(&ts,t,NULL,false,-1); igPopFont();
    float x=env->ctx->size[0]/2.0f-ts.x/2, y=14;
    ImDrawList* d=igGetForegroundDrawList_ViewportPtr(NULL);
    float pulse=.75f+.25f*sinf((float)game_time()*5);
    ImDrawList_AddRectFilled(d,(ImVec2){x-10,y-4},(ImVec2){x+ts.x+10,y+ts.y+4},igColorConvertFloat4ToU32((ImVec4){.8f,.1f,.1f,.85f*pulse}),6,0);
    ImDrawList_AddText_FontPtr(d,f,f->LegacySize,(ImVec2){x,y},0xffffffff,t,NULL,0,NULL);
  }
  toast_draw(env);
  screenshot_frame(env);
  if(native_settings_open) return;
  ImFont* font=usr->imgui_data.regular_font[FONT_SIZE_SMALL];
  igPushFont(font,font->LegacySize);
  draw_team_status(env);
  if(usr->usrs.hotkeys[HOTKEY_HUD].active) {
    igSetNextWindowPos((ImVec2){12,12},ImGuiCond_Always,(ImVec2){0});
    igSetNextWindowBgAlpha(0.65f);
    igBegin("Performance",NULL,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoSavedSettings);
    igText("%.0f FPS  |  Slowest 1%% %.1f ms  |  Ping %d ms",average>0 ? 1000/average : 0,p99,game->conn==CONNECTED ? game->data.ping : 0);
    if(igButton(panel ? "F8 · Close chat" : "F8 · Team chat",(ImVec2){0})) panel=!panel;
    capture_mouse|=igIsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
    igEnd();
  }
  if(panel) draw_chat(env);
  if(options_open) {
    igSetNextWindowPos((ImVec2){12,90},ImGuiCond_FirstUseEver,(ImVec2){0});
    igSetNextWindowSize((ImVec2){470,min(760,env->ctx->size[1]-110)},ImGuiCond_Always);
    if(igBegin("Team connection",&options_open,ImGuiWindowFlags_NoDocking)) {
      igTextWrapped("%s",status);
      if(updated) igText("Last response: %llu seconds ago%s",(GetTickCount64()-updated)/1000,GetTickCount64()-updated>10000 ? " · Stale position" : "");
      team_key_user=usr;
      if(!active && !demo) {
        igSeparatorText("Team keys");
        team_key_list("Saved team keys");
        igSetNextItemWidth(260);
        igInputTextWithHint("Name","Team name / key owner",key_name,sizeof(key_name),0,NULL,NULL);
        igSetNextItemWidth(260);
        igInputText("Authentication key",auth,sizeof(auth),ImGuiInputTextFlags_Password,NULL,NULL);
        igSetNextItemWidth(260);
        igInputText("Team ID",team,sizeof(team),ImGuiInputTextFlags_Password,NULL,NULL);
#ifdef _WIN32
        igTextWrapped("Encrypted for this Windows account. Saving with the same name replaces that team key.");
#else
        igTextWrapped("Stored in a file readable only by this account. Saving with the same name replaces that team key.");
#endif
        if(igButton("Save",(ImVec2){0})) save_team_keys();
        igSameLine(0,-1);
        igBeginDisabled(!profiles.count);
        if(igButton("Delete",(ImVec2){0})) delete_team_keys();
        igEndDisabled();
        igSameLine(0,-1);
        if(igButton("Connect team",(ImVec2){0})) connect_team(usr);

      } else {
        if(!demo && profiles.selected>=0 && profiles.selected<profiles.count) {
          igText("Connected team key: %s",profiles.items[profiles.selected].name);
          if(profiles.count>1) { team_key_list("Switch team key"); ui_set_item_tooltip("Selecting a key disconnects the current team and connects with the selected key."); }
        }
        if(igButton(demo ? "End demo" : "Disconnect team",(ImVec2){0})) disconnect_team();
      }
      if(key_status[0]) igTextWrapped("%s",key_status);
      capture_mouse|=igIsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
    }
    igEnd();
  }
  igPopFont();
}

void ntl_display_settings(tenv* env) {
  tuser_data* usr=env->usr;
  igCheckbox("No mod visuals",&native_prefs.no_mod_visuals);
  igTextWrapped("Use base-game body textures, food effects, backgrounds and panel decoration. The main menu, controls, recording, replay and helper information remain available. Turning this off restores your appearance settings.");
  igSeparatorText("Appearance");
  if(igCollapsingHeader_TreeNodeFlags("Name colors",0)) {
    igCheckbox("Uniform name colors · Ctrl+F11",&native_prefs.uniform_names);
    igBeginDisabled(!native_prefs.uniform_names);
    igSetNextItemWidth(180);
    igColorEdit3("Default name color",native_prefs.name_color,ImGuiColorEditFlags_NoInputs);
    igTextWrapped("Teammate colors are configured in the Team tab. Settings are saved automatically.");
    float* base=native_prefs.name_color;
    igTextColored((ImVec4){base[0],base[1],base[2],1},"Player 10.0K");
    igEndDisabled();
  }
  igCheckbox("Highlight snake outlines · Ctrl+F10",&native_prefs.snake_outline);
  igCheckbox("Head reference point · Ctrl+F12",&native_prefs.head_point);
  ui_set_item_tooltip("Mark the center in front of your head. This does not show the server's exact collision boundary.");
  igSeparatorText("Border display");
  igCheckbox("Border status colors",&native_prefs.wall_semaphore);
  ui_set_item_tooltip("Dynamic border colors: red while shrinking, orange while stopped, green while expanding.\nServers without a moving border keep the normal border color.");
  igCheckbox("Translucent border",&native_prefs.glass_border);
  ui_set_item_tooltip("Draw the border and the area outside it with reduced opacity.");
  igSeparatorText("Camera and screenshots");
  igSetNextItemWidth(200);
  igSliderFloat("Starting zoom",&native_prefs.start_zoom,.2f,3,"%.2f",ImGuiSliderFlags_AlwaysClamp);
  ui_set_item_tooltip("Start every game at this zoom (1.00 is default; lower values zoom out).\nPress X to restore it. The wheel and M/N still adjust zoom manually.");
  igCheckbox("Threat zoom while holding Q",&native_prefs.threat_zoom);
  ui_set_item_tooltip("Zoom in for nearby threats and out for threats from several directions. Release Q to restore your zoom.\nManual wheel, M/N or X input pauses automatic zoom for 3 seconds. Applies only while playing directly.");
#ifdef _WIN32
  igTextWrapped("Z or Ctrl+Shift+S: Copy the game window to the clipboard and save a PNG in the screenshots folder.");
#else
  igTextWrapped("Z or Ctrl+Shift+S: Save a PNG in the screenshots folder.");
#endif
  igSeparatorText("Snake graphics (double-press 7 to cycle)");
  igCheckbox("Hide food, including moving food",&native_prefs.hide_food);
  ui_set_item_tooltip("Hide food rendering. The green Battle Dome border remains visible. Eating and game rules are unchanged.");
  if(igCollapsingHeader_TreeNodeFlags("Food appearance",0)) {
    if(native_prefs.hide_food) igTextWrapped("Food is hidden. Disable Hide food to see these effects.");
    const char* food_styles[]={"Original","Gem","Neon","Pastel"};
    igSetNextItemWidth(230);
    igCombo_Str_arr("Style##food_style",&native_prefs.food_style,food_styles,4,-1);
    igBeginDisabled(native_prefs.food_style==0);
    igCheckbox("Custom food color",&native_prefs.food_custom_color);
    if(native_prefs.food_custom_color) igColorEdit3("Color##food_tint",native_prefs.food_tint,ImGuiColorEditFlags_None);
    else igTextWrapped("Use each food item's original color.");
    igSetNextItemWidth(200);
    igSliderFloat("Size##food_size",&native_prefs.food_size,.25f,3,"%.2fx",ImGuiSliderFlags_AlwaysClamp);
    igSetNextItemWidth(200);
    igSliderFloat("Brightness##food_brightness",&native_prefs.food_brightness,.25f,3,"%.2fx",ImGuiSliderFlags_AlwaysClamp);
    igEndDisabled();
    if(igButton("Reset food appearance",(ImVec2){0})) {
      native_prefs.food_style=0; native_prefs.food_custom_color=false;
      native_prefs.food_size=native_prefs.food_brightness=1;
      native_prefs.food_tint[0]=.4f;native_prefs.food_tint[1]=.85f;native_prefs.food_tint[2]=1;
    }
    igTextWrapped("Applies to ordinary and moving food. Size multiplies the mode's food scale. The Battle Dome border and eating range are unchanged.");
  }
  igCheckbox("Opponent record colors",&native_prefs.duel_skin);
  ui_set_item_tooltip("Nickname-based encounters from this session. After at least 3 encounters, more deaths means red; more kills means green.\nIntensity = |kills - deaths| / (kills + deaths). Ties, fewer than 3 encounters and unnamed snakes appear gray.\nApplies to opponent bodies and boost glow. Your skin is unchanged. Identical nicknames cannot be distinguished.");
  { static const char* modes[]={"Original skins","Solid colors","High-contrast skins"};
    igSetNextItemWidth(200); igCombo_Str_arr("Snake graphics",&native_prefs.skin_mode,modes,3,-1); }
  ui_set_item_tooltip("Solid colors replace each snake's pattern with a single color.\nHigh contrast makes skin patterns brighter and clearer.");
  igCheckbox("Keep my original skin",&native_prefs.keep_own_skin);
  igSetNextItemWidth(200);
  igSliderFloat("Opponent opacity",&native_prefs.others_opacity,.15f,1,"%.2f",ImGuiSliderFlags_AlwaysClamp);
  ui_set_item_tooltip("1.00 is fully opaque. Lower values make other snakes translucent, revealing food and bodies behind them.");

}

void ntl_gameplay_settings(tenv* env) {
  game_data* game=&env->usr->gdata;
  igCheckbox("Freeze on death · Ctrl+F4",&native_prefs.death_freeze);
  ui_set_item_tooltip("Hold the last game frame before the death notification. Overrides automatic restart. R restarts; Esc returns to the menu.");

  igCheckbox("Disable Space boost",&native_prefs.disable_space_boost);
  ui_set_item_tooltip("Ignore Space for boosting during manual play and autopilot. Left click, Up Arrow and Shift still work. You can still type spaces in chat.");

  igSeparatorText("Safewall");
  igCheckbox("Enable Safewall",&native_prefs.safe_wall);
  ui_set_item_tooltip("Near the border, pointing outside the map steers toward a safe circle inside the border.\nPoint inside the map or almost directly outward (within 9 degrees) to retain manual steering.\nWhen the bot is enabled, it handles border avoidance. The indicator turns orange while following the border.");
  igBeginDisabled(!native_prefs.safe_wall);
  igText("Method"); igSameLine(0,-1);
  if(igRadioButton_Bool("1 · Mouse position",native_prefs.safe_wall_script==1)) native_prefs.safe_wall_script=1;
  ui_set_item_tooltip("Method 1: if the point 78 percent of the way from head to mouse is outside the border, steer toward the nearest border-circle point.\nActive within 50 units of the border.");
  igSameLine(0,-1);
  if(igRadioButton_Bool("2 · Speed, angle and size (default)",native_prefs.safe_wall_script==2)) native_prefs.safe_wall_script=2;
  ui_set_item_tooltip("Method 2: anticipate turns using speed, turning radius and approach angle.\nChoose the look-ahead intersection with the safe circle closest to the mouse. Active within 500 units of the border.");
  igCheckbox("Custom border distance",&native_prefs.safe_wall_tight);
  ui_set_item_tooltip("Follow the border at the distance below with either method. When disabled, use the border offset.");
  igBeginDisabled(!native_prefs.safe_wall_tight);
  igSetNextItemWidth(200);
  igSliderFloat("Border distance",&native_prefs.safe_wall_distance,0,20,"%.1f",ImGuiSliderFlags_AlwaysClamp);
  ui_set_item_tooltip("Distance of the head center inside the border. Default 1 follows closely and may look overlapped.\nLower values hug the border. Increase this if high ping causes deaths. Offsets -10, 0 and 10 roughly correspond to distances 3, 7 and 11.\nCtrl-click to enter a number.");
  igEndDisabled();
  igBeginDisabled(native_prefs.safe_wall_tight);
  igSetNextItemWidth(160);
  igSliderInt("Border offset",&native_prefs.safe_wall_offset,-10,10,"%d",ImGuiSliderFlags_AlwaysClamp);
  igEndDisabled();
  ui_set_item_tooltip("Border assist offset (default 0, method 2).\nIncrease to stay farther from the border; decrease for a tighter path with low ping.\nOffsets -10, 0 and 10 roughly correspond to distances 3, 7 and 11 inside the border.");
  igEndDisabled();
  igSeparatorText("Body following (hold E)");
  igSetNextItemWidth(200);
  igSliderFloat("Collision boundary gap",&native_prefs.hug_gap,0,30,"%.1f",ImGuiSliderFlags_AlwaysClamp);
  ui_set_item_tooltip("Hold E to follow the nearest opponent's body, excluding teammates, in your current direction.\nThe nose must enter the opponent's body radius for a collision. Side-by-side bodies may therefore look overlapped.\nThis value is the nose-to-body gap (default 1). Turn back at the tail; continue along the head's side at the other end.\nSafewall takes priority near the border. Disabled while the bot is active. Ctrl-click to enter a number.");
  igSeparatorText("Autopilot (double-press T)");
  igCheckbox("Smart autopilot · Double-press B",&native_prefs.bot_smart);
  ui_set_item_tooltip("Grow by eating until the target length, then coil and follow your own body.\nWhen disabled, start circling immediately regardless of length.");
  igSetNextItemWidth(140);
  if(igInputInt("Target length",&native_prefs.bot_length,100,1000,0)) native_prefs.bot_length=native_prefs.bot_length<100?100:native_prefs.bot_length>50000?50000:native_prefs.bot_length;
  ui_set_item_tooltip("Length at which smart autopilot stops growing and starts circling (default 2000).");
  igCheckbox("Reconnect on a slow route",&native_prefs.path_retry);
  if(igIsItemHovered(0)) ui_set_tooltip("After connecting, retry if round-trip time is over 12 ms slower than the fastest observed for this server (up to 3 attempts).\nAdditional connections may trigger server limits. Disabled by default.");
  igCheckbox("Pause Wi-Fi scanning during play",&native_prefs.wifi_low_latency);
  if(igIsItemHovered(0)) ui_set_tooltip("Reduce periodic ping spikes caused by scanning nearby Wi-Fi channels.\nAllow scans again when signal quality is weak. Apply only while playing and restore scanning in menus or on exit.\nHas no effect on wired connections or unsupported adapters.");
  igTextWrapped("Target: double-press Backspace, then type the head's number or letter. Shared with teammates on the same server about every 4 seconds. Delete clears your marker and relay. Team targets expire 5 minutes after the last sighting.");
  if(!death_review.frozen && game->conn==CONNECTED && game->data.follow_view && igButton("Select target",(ImVec2){0})) {
    target_marker_input(env,true); native_settings_open=false; options_open=false;
  }

}


void ntl_performance_settings(tenv* env) {
  tuser_data* usr=env->usr;
  if(igCheckbox("Strict VSync", &usr->usrs.vsync)) {
    env->config.vsync=usr->usrs.vsync;
    twindow_request_refresh(env->wnd);
  }
  ui_set_item_tooltip("Unchecked favors low latency without tearing. Checked favors steady presentation.");
  igSeparatorText("Performance and resolution");
  igCheckbox("GPU saving mode (reduced effects, 60 FPS)",&native_prefs.gpu_saving);
  ui_set_item_tooltip("Reduce outlines, shadows, boost glow, skin and image decorations, death effects and food sparkle.\nKeep resolution, bodies, eyes, skin colors, backgrounds, controls and recording.\nMaintain 60 frames per second even when another window has focus. Turning this off restores your effects and frame limit.");
  const char* choices[]={"60 FPS","120 FPS","Unlimited"};
  igTextUnformatted(env->ctx->present_mode==VK_PRESENT_MODE_MAILBOX_KHR ? "Tear-free presentation · Low latency" : "Tear-free presentation · Synchronized",NULL);
  igBeginDisabled(native_prefs.gpu_saving);
  igSetNextItemWidth(200); igCombo_Str_arr("FPS · Ctrl+F5",&cap_choice,choices,3,-1);
  igEndDisabled();
  if(native_prefs.gpu_saving) igTextUnformatted("GPU saving mode: 60 frames per second",NULL);
  const char* scales[]={"100% · Sharp","75% · Default","50% · Lightweight"};
  igSetNextItemWidth(200);
  if(igCombo_Str_arr("Render resolution · Ctrl+F6",&scale_choice,scales,3,-1)) {
    const float factors[]={1,0.75f,0.5f}; usr->render_scale=factors[scale_choice];
  }
  if(igButton("Lightweight graphics · Ctrl+F7",(ImVec2){0})) ntl_lightweight_settings(&usr->usrs);
  igText("Frames above 33 ms in the last %d frames: %d",sample_count,slow_frames);
  igPlotLines_FloatPtr("##frametimes",samples,sample_count,sample_count==600 ? sample_next : 0,"Frame time (ms)",0,70,(ImVec2){-1,60},sizeof(float));

}

void ntl_team_settings(tenv* env) {
  game_data* game=&env->usr->gdata;
  if(igButton("Connection settings",(ImVec2){0})) options_open=true;
  igSeparatorText("Teammate appearance");
  igCheckbox("Show team status",&native_prefs.team_status);
    igCheckbox("Highlight teammate names · Ctrl+F3",&native_prefs.team_name_emphasis);
    ui_set_item_tooltip("Show a dark background and team-colored outlines and markers on teammate names. Scores and opponent names are unchanged.");
  igBeginDisabled(!native_prefs.uniform_names);
    igSetNextItemWidth(180);
    igColorEdit3("Teammate name color",native_prefs.team_name_color,ImGuiColorEditFlags_NoInputs);
  igEndDisabled();
  igTextWrapped("Enable uniform name colors in Display to use the teammate name color.");
  igCheckbox("Use one skin for teammates (local display)",&native_prefs.team_skin_enabled);
  if(native_prefs.team_skin_enabled) {
    igSetNextItemWidth(230);
    igSliderInt("Teammate skin",&native_prefs.team_skin,0,NUM_DEFAULT_SKINS-1,"%d",ImGuiSliderFlags_AlwaysClamp);
    const uint8_t* colors=env->usr->gdata.default_skins[native_prefs.team_skin];
    ImVec2 pos;igGetCursorScreenPos(&pos);
    for(int part=0;part<24 && colors[0];part++) {
      vec3s color=env->usr->gdata.cg_colors[colors[1+part%colors[0]]];
      ImDrawList_AddCircleFilled(igGetWindowDrawList(),(ImVec2){pos.x+10+part*8,pos.y+10},9,
          igColorConvertFloat4ToU32((ImVec4){color.r,color.g,color.b,1}),12);
    }
    igDummy((ImVec2){212,24});
    igTextWrapped("Applies to connected team members. Your skin is unchanged. Teammate skin overrides opponent record colors.");
  }
  igSeparatorText("SOS (double-press S during play)");
  igText("Status: %s",sos_on ? "Sending SOS" : "Off"); igSameLine(0,-1);
  igBeginDisabled(!active && !demo);
  if(igButton(sos_on ? "Stop SOS" : "Send SOS",(ImVec2){0})) ntl_toggle_sos();
  igEndDisabled();
  igCheckbox("Send \"Help me!\" in chat when enabling SOS",&native_prefs.sos_chat);
  ui_set_item_tooltip("Teammates see you in red during SOS.\nA teammate's SOS displays a notification and a red circle on the map.");
  igSeparatorText("Team tools");
  if(!active && !demo) {
    if(igButton("Offline display demo",(ImVec2){0})) {
      demo=true; memset(&visible,0,sizeof(visible)); memset(&previous,0,sizeof(previous));
      ntl_parse("[{\"nick\":\"TEST0001 Teammate\",\"srv\":\"demo\",\"valx\":18000,\"valy\":19000,\"dt\":\"FPS: 60 @ 42(70) ms\",\"msg\":\"Hello&nbsp;position&nbsp;test\"}]","",&visible);
      float c=game->data.grd>0 ? game->data.grd : 21600;
      float r=game->data.flux_grd>0 ? game->data.flux_grd : c;
      visible.rows[0].x=c+r*.3f; visible.rows[0].y=c-r*.2f;
      visible.rows[1]=visible.rows[0]; strcpy(visible.rows[1].nick,"TEST0002 Help requested");
      visible.rows[1].x=c-r*.35f; visible.rows[1].y=c+r*.25f; visible.rows[1].sos=true;
      visible.rows[1].fps=120; visible.rows[1].ping=85;
      visible.rows[2]=visible.rows[0]; strcpy(visible.rows[2].nick,"TEST0003 Other server"); strcpy(visible.rows[2].server,"example.invalid:444");
      visible.rows[2].fps=75; visible.rows[2].ping=160;
      visible.rows[3]=visible.rows[0]; strcpy(visible.rows[3].nick,"TEST0004 Idle"); strcpy(visible.rows[3].server,"_GAME_MENU_");
      visible.rows[3].fps=visible.rows[3].ping=-1;
      visible.count=4; team_status_build(&roster,&visible,"","demo"); native_prefs.team_status=true;
      updated=GetTickCount64(); log_line("Teammate","Hello · Offline display test with no network transmission"); copy(status,sizeof(status),"Offline demo · Not connected to a real team");
    }  } else if(demo && igButton("End demo",(ImVec2){0})) disconnect_team();
  if(igCollapsingHeader_TreeNodeFlags("Team members",0)) for(int i=0;i<visible.count;i++) {
    ntl_member* m=&visible.rows[i]; char name[257]; member_name(m->nick,name,sizeof(name));
    igTextWrapped("%s · %d · %s",name,m->score,m->server);
  }
}

// Waits about `ms` (fractions too). Windows: a high-resolution waitable timer (Windows 10 1803+),
// else Sleep at the 1 ms timer period set in ntl_init. Elsewhere: nanosleep.
#define PACE_SPIN_MS 0.35
static void pace_nap(double ms) {
  if(ms<=0) return;
#ifdef _WIN32
  if(network_wait.timer) {
    LARGE_INTEGER due; due.QuadPart=-(LONGLONG)(ms*10000.0);     // relative, 100 ns units
    if(SetWaitableTimer(network_wait.timer,&due,0,NULL,NULL,FALSE) && WaitForSingleObject(network_wait.timer,50)==WAIT_OBJECT_0) return;
  }
  Sleep(ms>=1 ? (DWORD)ms : 1);
#else
  struct timespec t={(time_t)(ms/1000),(long)(fmod(ms,1000)*1e6)};
  nanosleep(&t,NULL);
#endif
}
void ntl_pace(tenv* env) {
  double pace_start=perf_now();
  game_data* game=&env->usr->gdata;
  // Rendering can span an input deadline or a reply. Service the socket before
  // the first nap (or the next event loop for uncapped play), on the game thread.
  if(game->curr_screen==PLAYING && game->conn==CONNECTED && !game->closed &&
     game->connection && !game->connection->is_closing &&
     (game->connection->send.len || pace_start-game->network_polled_at>=1.0 ||
      (game->ping_tracker.pending && game_pending_bytes(game->connection)))) {
    server_service(env);
  }
  int limit=native_prefs.gpu_saving ? 60 : frame_limit_fps(cap_choice); double now=now_ms();
  if(!limit) { next_frame=now; perf_mark(); return; }
  double remaining=frame_pacer_next(&next_frame,now,1000.0/limit);
#ifdef _WIN32
  static unsigned phase_frame;
  if (limit==60 && env->config.fullscreen && env->ctx->present_mode==VK_PRESENT_MODE_FIFO_KHR &&
      game->curr_screen==PLAYING && game->conn==CONNECTED && !game->data.replay_mode &&
      !death_review.frozen && remaining>1 && (++phase_frame & 3)==0 &&
      glfwGetWindowAttrib(env->wnd->handle,GLFW_FOCUSED)) {
    HMONITOR monitor=MonitorFromWindow(glfwGetWin32Window(env->wnd->handle),MONITOR_DEFAULTTONULL);
    double lead=display_lead_ms(&display_clock,monitor,env->ctx->size[1]);
    now=now_ms();
    next_frame+=frame_phase_delay(lead,next_frame-now);
    remaining=next_frame-now;
  }
  bool checked_events=false;
#endif
  // Browser sockets are serviced independently of requestAnimationFrame.
  // Keep our socket and input responsive while maintaining the selected cap.
  // Short naps on a precise timer, then a short spin for the last fraction of a millisecond:
  // the spin used to be up to 1 ms every frame (about 6% of a CPU core at 60 FPS).
  while(remaining>PACE_SPIN_MS) {
#ifdef _WIN32
    // Drain one pending batch inside the frame budget. The regular poll
    // still collects late input before rendering. Never resize the GPU here.
    if(!checked_events && remaining<=7.0 && remaining>=1.0 &&
       game->curr_screen==PLAYING && game->conn==CONNECTED && !game->closed) {
      checked_events=true;
      if(HIWORD(GetQueueStatus(QS_INPUT|QS_POSTMESSAGE|QS_SENDMESSAGE))) {
        double event_start=perf_now();
        glfwPollEvents();
        perf_add(PERF_EVENTS,event_start);
        server_service(env);
        remaining=next_frame-now_ms();
        continue;
      }
    }
#endif
    double nap=fmin(remaining-PACE_SPIN_MS*.8,3), before=now_ms();
    bool waiting=game->curr_screen==PLAYING && game->conn==CONNECTED &&
                 !game->closed && game_wait_network(&network_wait,game->connection,nap);
    if(!waiting) pace_nap(nap);
    perf_add_duration(PERF_OVERSLEEP,fmax(0,now_ms()-before-nap));   // the system woke us later than asked
    server_service(env);
    remaining=next_frame-now_ms();
  }
  while(now_ms()<next_frame) SwitchToThread();
  perf_add(PERF_PACING,pace_start);
  perf_mark();
}
