/* Android UI thread requests are consumed only on the emulation thread. */
#include "android_host.h"
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include "common_rtl.h"
#include "sound_timing.h"
static _Atomic uint32_t buttons;
static _Atomic int pause_request = -1, quit_request, slot_request = -1;
void snesrecomp_android_input(uint32_t value) {
  value &= 0xfff;
  if(value & ~atomic_exchange(&buttons,value)) SoundTimingPress();
}
void snesrecomp_android_pause(int value) {
  atomic_store(&buttons,0); atomic_store(&pause_request,!!value);
}
void snesrecomp_android_quit(void) {
  atomic_store(&buttons,0); atomic_store(&quit_request,1);
}
void snesrecomp_android_slot(int save) { atomic_store(&slot_request,!!save); }
uint32_t snesrecomp_android_buttons(void) { return atomic_load(&buttons); }
int snesrecomp_android_commands(bool *running,uint8_t *paused) {
  int pause=atomic_exchange(&pause_request,-1);
  if(pause>=0) *paused=(uint8_t)pause;
  /* Android may kill a backgrounded app without warning, and the host only
   * writes the battery save on a clean exit, so write it whenever the
   * activity leaves the foreground. */
  if(pause==1) RtlWriteSram();
  if(atomic_load(&quit_request)) { *running=false; return 0; }
  int slot=atomic_exchange(&slot_request,-1);
  if(slot>=0) RtlSaveLoad(slot ? kSaveLoad_Save : kSaveLoad_Load,0);
  return slot==0;
}

static _Atomic int64_t clock_now = -1;
void snesrecomp_android_set_clock(int64_t seconds) { atomic_store(&clock_now,seconds); }
int64_t snesrecomp_android_clock(void) { return atomic_load(&clock_now); }

#define ANDROID_QUEUE 32
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
static SnesAndroidRequest queue[ANDROID_QUEUE];
static int queue_first, queue_count, last_sequence;
static _Atomic int results[64]; /* sequence * 2 + ok */
int snesrecomp_android_post(int command,int value,const char *text) {
  int sequence=0;
  const size_t length=text ? strlen(text) : 0;
  pthread_mutex_lock(&queue_lock);
  if(queue_count<ANDROID_QUEUE && length<sizeof(queue[0].text)) {
    SnesAndroidRequest *r=&queue[(queue_first+queue_count++)%ANDROID_QUEUE];
    r->sequence=sequence=++last_sequence;
    r->command=command; r->value=value;
    memcpy(r->text,text ? text : "",length+1);
  }
  pthread_mutex_unlock(&queue_lock);
  return sequence;
}
int snesrecomp_android_result(int sequence) {
  if(sequence<=0) return 0;
  const int r=atomic_load(&results[sequence%64]);
  return r/2==sequence ? r%2 : -1;
}
bool snesrecomp_android_take(SnesAndroidRequest *out) {
  pthread_mutex_lock(&queue_lock);
  const bool any=queue_count>0;
  if(any) { *out=queue[queue_first]; queue_first=(queue_first+1)%ANDROID_QUEUE; --queue_count; }
  pthread_mutex_unlock(&queue_lock);
  return any;
}
void snesrecomp_android_finish(int sequence,bool ok) {
  atomic_store(&results[sequence%64],sequence*2+(ok?1:0));
}
