/* Hardware test for csrc/cam.c. Needs the BRIO; writes no frames.
 *   clang -std=c11 -g -fsanitize=address,undefined tests/cam_hw.c -o /tmp/cam_hw
 *   cam_hw /dev/video3           open, busy, timeout, wrong size, wrong id, fd leaks
 *   cam_hw /dev/video3 unplug    pull the cable when told, then plug it back in
 */
#include "../csrc/cam.c"
#undef NDEBUG
#include <assert.h>
#include <dirent.h>
static int nfds(void){int n=0;DIR*d=opendir("/proc/self/fd");while(readdir(d))n++;closedir(d);return n;}
#define VID 0x046d
#define PID 0x085e
#define WAIT_MS 300000 /* time allowed for each cable step */
static uint8_t buf[340*340];
static int op(const char*p,uint64_t*h){return kindred_cam_open((const uint8_t*)p,strlen(p),VID,PID,340,340,h);}
static int unplug(const char*p){
  uint64_t h,t; uint32_t s; int before=nfds(),r; struct stat st; char link[64],usb[PATH_MAX];
  assert(op(p,&h)==0);
  assert(fstat(((struct cam*)(uintptr_t)h)->fd,&st)==0);
  snprintf(link,sizeof link,"/sys/dev/char/%u:%u/device/..",major(st.st_rdev),minor(st.st_rdev));
  assert(realpath(link,usb));
  puts("STREAMING: unplug the camera now"); fflush(stdout);
  int64_t end=now_ms()+WAIT_MS,call;
  do { call=now_ms(); r=kindred_cam_next(h,buf,sizeof buf,1000,&s,&t); } while(r==0 && now_ms()<end);
  if(r==0){puts("no unplug seen");kindred_cam_close(h);return 2;}
  int64_t took=now_ms()-call; printf("capture failed: %d after %lld ms\n",r,(long long)took); assert(took<1500);
  assert(kindred_cam_close(h)==0); assert(nfds()==before);
  /* Independent proof: the USB device itself must leave sysfs. */
  int gone=0;
  for(end=now_ms()+3000;!gone && now_ms()<end;usleep(50000)) gone=access(usb,F_OK)<0 && errno==ENOENT;
  if(!gone){printf("FAIL: capture failed but %s is still connected\n",usb);return 1;}
  puts("UNPLUGGED: plug it back in"); fflush(stdout);
  for(end=now_ms()+WAIT_MS;now_ms()<end;usleep(300000)) for(int i=0;i<16;i++){
    char q[32]; snprintf(q,sizeof q,"/dev/video%d",i);
    if(op(q,&h)==0){ assert(kindred_cam_next(h,buf,sizeof buf,3000,&s,&t)==0); kindred_cam_close(h);
      assert(nfds()==before); printf("PASS: reopened as %s\n",q); return 0; }
  }
  puts("FAIL: did not come back"); return 1;
}
int main(int argc,char**argv){
  if(argc<2)return 2;
  if(argc>2)return unplug(argv[1]);
  const uint8_t*p=(const uint8_t*)argv[1]; size_t n=strlen(argv[1]); uint64_t h,t; uint32_t s; 
  int before=nfds();
  for(int i=0;i<4;i++){
    assert(kindred_cam_open(p,n,0x046d,0x085e,340,340,&h)==0);
    uint64_t h2; int r2=kindred_cam_open(p,n,0x046d,0x085e,340,340,&h2);
    assert(r2==-EBUSY && h2==0);
    assert(kindred_cam_next(h,buf,sizeof buf-1,100,&s,&t)==-EINVAL);
    for(int k=0;k<6;k++) assert(kindred_cam_next(h,buf,sizeof buf,3000,&s,&t)==0);
    assert(kindred_cam_close(h)==0);
  }
  assert(kindred_cam_open(p,n,0x046d,0x0001,340,340,&h)==-ENODEV);
  int r=kindred_cam_open(p,n,0x046d,0x085e,640,480,&h); printf("wrong size: %d\n",r); assert(r==-EPROTO);
  /* An empty pipe never becomes readable, so this timeout is deterministic. */
  int fds[2]; assert(pipe(fds)==0); struct cam idle={.fd=fds[0],.width=340,.height=340};
  int64_t t0=now_ms(); assert(kindred_cam_next((uint64_t)(uintptr_t)&idle,buf,sizeof buf,100,&s,&t)==-ETIMEDOUT);
  t0=now_ms()-t0; assert(t0>=99 && t0<1000); close(fds[0]); close(fds[1]);
  assert(kindred_cam_next(0,buf,sizeof buf,1,&s,&t)==-EBADF);
  printf("fds before=%d after=%d\n",before,nfds()); assert(before==nfds()); puts("PASS");
}
