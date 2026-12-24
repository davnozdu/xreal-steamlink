/* Random comparison with mbedTLS and the table CRC, then the speed of one video frame's work. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <stdbool.h>
#include <mbedtls/aes.h>
#include <mbedtls/md.h>
#include "crypto.h"
#include "crc32c.h"
#include "hw_aes.h"
#include "md5_fast.h"
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
static uint8_t in[1<<16],a[1<<16],b[1<<16];
int main(void){ srand(7); for(size_t i=0;i<sizeof in;i++)in[i]=rand()>>7; int bad=0;
 for(int t=0;t<20000&&!bad;t++){ int kl=16+8*(rand()%3); size_t len=16*(rand()%70), off=rand()%17; uint8_t key[32],iv[16],iv2[16]; for(int i=0;i<32;i++)key[i]=rand()>>5; for(int i=0;i<16;i++)iv[i]=rand()>>5; memcpy(iv2,iv,16);
  mbedtls_aes_context c; mbedtls_aes_init(&c); mbedtls_aes_setkey_dec(&c,key,kl*8); mbedtls_aes_crypt_cbc(&c,0,len,iv2,in+off,a); memset(b,0x55,len+8);
  if(t&1){memcpy(b,in+off,len); bad=hw_aes_cbc_decrypt(key,kl,iv,b,b,len);} else bad=hw_aes_cbc_decrypt(key,kl,iv,in+off,b,len);
  bad|=memcmp(a,b,len)!=0; size_t cl=rand()%1500; bad|=IHS_CRC32C(in+off,cl)!=hw_crc32c(in+off,cl); uint8_t h1[16],h2[16]; size_t hk=rand()%65; mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_MD5),in+100,hk,in+off,cl,h1); bad|=hmac_md5_fast(in+100,hk,in+off,cl,h2)||memcmp(h1,h2,16); }
 puts(bad?"FAIL":"20000 random cases: identical"); if(bad)return 1;
 uint8_t key[32]={1},iv[16]={2},h[16]; size_t n=32000,ol; int N=400; double t0;
 t0=now(); for(int i=0;i<N;i++){ol=sizeof a;IHS_CryptoSymmetricDecryptWithIV(in,n,iv,16,key,32,a,&ol);} printf("client's AES-CBC now   %7.1f MB/s\n",n*(double)N/1e6/(now()-t0));
 t0=now(); for(int i=0;i<N;i++)hw_aes_cbc_decrypt(key,32,iv,in,a,n); printf("AES-CBC 4 blocks       %7.1f MB/s\n",n*(double)N/1e6/(now()-t0));
 t0=now(); for(int i=0;i<N;i++)mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_MD5),key,32,in,n,h); printf("HMAC-MD5               %7.1f MB/s\n",n*(double)N/1e6/(now()-t0));
 t0=now(); for(int i=0;i<N;i++)hmac_md5_fast(key,32,in,n,h); printf("HMAC-MD5 unrolled      %7.1f MB/s\n",n*(double)N/1e6/(now()-t0));
 volatile uint32_t s=0; t0=now(); for(int i=0;i<N;i++)s+=IHS_CRC32C(in,n); printf("CRC32C table           %7.1f MB/s\n",n*(double)N/1e6/(now()-t0));
 t0=now(); for(int i=0;i<N*4;i++)s+=hw_crc32c(in,n); printf("CRC32C instruction     %7.1f MB/s\n",n*4.0*N/1e6/(now()-t0)); return 0;}
