/* Namespace switches must retain the prior SRAM when publication fails. */
#include "common_rtl.h"
#include <assert.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#define RMDIR(p) _rmdir(p)
#else
#include <unistd.h>
#define MKDIR(p) mkdir(p,0755)
#define RMDIR(p) rmdir(p)
#endif
static void expect(const char *path, int value) {
  FILE *f=fopen(path,"rb"); assert(f);
  for(int i=0;i<4;++i)assert(fgetc(f)==value);
  assert(fgetc(f)==EOF); assert(!fclose(f));
}
static void write_raw(const char *path, int value, int count) {
  FILE *f=fopen(path,"wb"); assert(f);
  for(int i=0;i<count;++i)assert(fputc(value,f)==value);
  assert(!fclose(f));
}
static void expect_absent(const char *path) {
  FILE *f=fopen(path,"rb"); assert(!f);
}
int main(void) {
  uint8 bytes[4]={1,1,1,1};g_sram=bytes;g_sram_size=4;
  RtlSetSaveRoot("sram-test");MKDIR("sram-test");
  remove("sram-test/save.srm");remove("sram-test/save.srm.bak");
  assert(RtlTryWriteSram());expect("sram-test/save.srm",1);
  expect_absent("sram-test/save.srm.bak");
  memset(bytes,2,4);assert(RtlTryWriteSram());
  expect("sram-test/save.srm",2);expect("sram-test/save.srm.bak",1);
  /* A blocked backup aborts the write with the main image untouched:
   * the previous revision is copied to .bak before the new image is
   * published, so there is never a window with no complete main. */
  remove("sram-test/save.srm.bak");MKDIR("sram-test/save.srm.bak");
  memset(bytes,3,4);
  assert(!RtlTryWriteSram());expect("sram-test/save.srm",2);
  /* The public writer must report failure and preserve the last good save,
   * never bypass failed atomic publication with a direct overwrite. */
  assert(!RtlWriteSram());expect("sram-test/save.srm",2);
  RMDIR("sram-test/save.srm.bak");
  assert(RtlWriteSram());expect("sram-test/save.srm",3);expect("sram-test/save.srm.bak",2);
  /* The explicit writer cannot follow a changed global root or live SRAM.
   * Its immutable caller image and file path are the complete write inputs. */
  uint8 image[4]={9,9,9,9};
  MKDIR("image-test");
  memset(bytes,0xee,4);
  assert(RtlWriteSramImage("image-test/save.srm",image,sizeof(image)));
  expect("image-test/save.srm",9);expect("sram-test/save.srm",3);
  memset(image,8,4);
  assert(RtlWriteSramImage("image-test/save.srm",image,sizeof(image)));
  expect("image-test/save.srm",8);expect("image-test/save.srm.bak",9);
  remove("image-test/save.srm.bak");MKDIR("image-test/save.srm.bak");
  memset(image,7,4);
  assert(!RtlWriteSramImage("image-test/save.srm",image,sizeof(image)));
  expect("image-test/save.srm",8);
  assert(!RtlWriteSramImage(NULL,image,sizeof(image)));
  assert(!RtlWriteSramImage("image-test/save.srm",NULL,4));
  expect("image-test/save.srm",8);
  RMDIR("image-test/save.srm.bak");
  remove("image-test/save.srm");remove("image-test/save.srm.bak");RMDIR("image-test");
  /* Exact-size read: main applies whole. */
  memset(bytes,0xee,4);assert(RtlReadSram());
  for(int i=0;i<4;++i)assert(bytes[i]==3);
  /* Short main: no partial overwrite; .bak (2) recovers and is
   * republished as main, with .bak itself preserved. */
  write_raw("sram-test/save.srm",0x55,2);
  memset(bytes,0xee,4);assert(RtlReadSram());
  for(int i=0;i<4;++i)assert(bytes[i]==2);
  expect("sram-test/save.srm",2);expect("sram-test/save.srm.bak",2);
  /* Oversized main is rejected the same way, never truncated in. */
  write_raw("sram-test/save.srm",0x55,8);
  memset(bytes,0xee,4);assert(RtlReadSram());
  for(int i=0;i<4;++i)assert(bytes[i]==2);
  expect("sram-test/save.srm",2);
  /* Missing main with a valid .bak recovers (crash-window state). */
  remove("sram-test/save.srm");
  memset(bytes,0xee,4);assert(RtlReadSram());
  for(int i=0;i<4;++i)assert(bytes[i]==2);
  expect("sram-test/save.srm",2);expect("sram-test/save.srm.bak",2);
  /* Both invalid / both missing: failure, live SRAM untouched. */
  write_raw("sram-test/save.srm",0x55,2);
  write_raw("sram-test/save.srm.bak",0x66,3);
  memset(bytes,0xee,4);assert(!RtlReadSram());
  for(int i=0;i<4;++i)assert(bytes[i]==0xee);
  remove("sram-test/save.srm");remove("sram-test/save.srm.bak");
  memset(bytes,0xee,4);assert(!RtlReadSram());
  for(int i=0;i<4;++i)assert(bytes[i]==0xee);
  RMDIR("sram-test");
  puts("SRAM publication, backup, failed-write preservation and "
       ".bak recovery passed");return 0;
}
