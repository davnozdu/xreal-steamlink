/* Frames through the client's own encrypt/decrypt; also a damaged one, which must be refused. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdbool.h>
#include "session/session_pri.h"
#include "session/frame.h"
#include "ihs_buffer.h"
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e3+t.tv_nsec/1e6;}
int main(void){ IHS_Session *s=calloc(1,sizeof *s); s->info.sessionKeyLen=32; for(int i=0;i<32;i++)s->info.sessionKey[i]=i*7+1;
 static uint8_t in[300000],enc[300100]; int ok=0,refused=0; double t37=0,t200=0; srand(3); for(size_t i=0;i<sizeof in;i++)in[i]=rand()>>6;
 for(int k=0;k<600;k++){ size_t n=k%3==0?37500:k%3==1?200000:(size_t)(rand()%5000); size_t el=sizeof enc; if(IHS_SessionFrameEncrypt(s,in,n,enc,&el,k)){puts("encrypt failed");return 1;}
  int damage=k%3==2&&k%2; if(damage)enc[16+rand()%(el-16)]^=4;
  IHS_Buffer a,b; memset(&a,0,sizeof a); memset(&b,0,sizeof b); IHS_BufferInit(&a,el,400000); IHS_BufferAppendMem(&a,enc,el); IHS_BufferInit(&b,1024,400000); uint64_t q=0; double t0=now(); int r=IHS_SessionFrameDecrypt(s,&a,&b,k,&q); double d=now()-t0; if(k%3==0)t37+=d; if(k%3==1)t200+=d;
  if(damage)refused+=r!=IHS_SessionFrameDecryptOK; else if(r==IHS_SessionFrameDecryptOK&&b.size==n&&!memcmp(IHS_BufferPointerAt(&b,0),in,n)&&q==(uint64_t)k)ok++; else{printf("FAIL k=%d r=%d\n",k,r);return 1;}
  IHS_BufferClear(&a,true); IHS_BufferClear(&b,true); }
 printf("%d frames whole, %d of 100 damaged refused; 37.5 KB frame %.2f ms, 200 KB key frame %.2f ms\n",ok,refused,t37/200,t200/200); return refused==100?0:1; }
