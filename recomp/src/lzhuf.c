/* LZHUF decoder (Okumura/Yoshizaki 1988: LZSS with a 4 KB window + adaptive Huffman).
   The DOS version of The Chaos Engine packs every file in CHAOS.DAT with it:
   4-byte little-endian unpacked size, then the bit stream (MSB first). */
#include "lzhuf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define N 4096
#define F 60
#define THRESHOLD 2
#define N_CHAR (256 - THRESHOLD + F)
#define T (N_CHAR * 2 - 1)
#define R (T - 1)
#define MAX_FREQ 0x8000
static unsigned freq[T + 1]; static int prnt[T + N_CHAR], son[T];
static unsigned char text_buf[N + F - 1];
static const unsigned char *in; static size_t inpos, inlen;
static unsigned getbuf; static unsigned getlen;
static int gb(void){ return inpos<inlen? in[inpos++] : 0; }
static int GetBit(void){ while(getlen<=8){ getbuf|=gb()<<(8-getlen); getlen+=8;} int i=getbuf; getbuf=(getbuf<<1)&0xffff; getlen--; return (i>>15)&1; }
static int GetByte(void){ while(getlen<=8){ getbuf|=gb()<<(8-getlen); getlen+=8;} unsigned i=getbuf; getbuf=(getbuf<<8)&0xffff; getlen-=8; return (i>>8)&0xff; }
static unsigned char d_code[256], d_len[256];
static void make_tables(void){ /* code count/length groups of the original LZHUF tables */
 static const int grp[][3]={{0,32,3},{1,16,4},{2,16,4},{3,16,4},{4,8,5},{5,8,5},{6,8,5},{7,8,5},{8,8,5},{9,8,5},{10,8,5},{11,8,5}};
 int p=0; for(int g=0;g<12;g++) for(int k=0;k<grp[g][1];k++){ d_code[p]=grp[g][0]; d_len[p++]=grp[g][2]; }
 for(int c=12;c<24;c++) for(int k=0;k<4;k++){ d_code[p]=c; d_len[p++]=6; }
 for(int c=24;c<48;c++) for(int k=0;k<2;k++){ d_code[p]=c; d_len[p++]=7; }
 for(int c=48;c<64;c++){ d_code[p]=c; d_len[p++]=8; } }
static void StartHuff(void){ int i,j; for(i=0;i<N_CHAR;i++){freq[i]=1;son[i]=i+T;prnt[i+T]=i;} i=0;j=N_CHAR;
 while(j<=R){freq[j]=freq[i]+freq[i+1];son[j]=i;prnt[i]=prnt[i+1]=j;i+=2;j++;} freq[T]=0xffff; prnt[R]=0; }
static void reconst(void){ int i,j,k; unsigned f,l; j=0;
 for(i=0;i<T;i++) if(son[i]>=T){freq[j]=(freq[i]+1)/2;son[j]=son[i];j++;}
 for(i=0,j=N_CHAR;j<T;i+=2,j++){ k=i+1; f=freq[j]=freq[i]+freq[k]; for(k=j-1;f<freq[k];k--); k++; l=(j-k)*2;
  memmove(&freq[k+1],&freq[k],l); freq[k]=f; memmove(&son[k+1],&son[k],l); son[k]=i; }
 for(i=0;i<T;i++){ if((k=son[i])>=T) prnt[k]=i; else prnt[k]=prnt[k+1]=i; } }
static void update(int c){ int i,j,k,l; if(freq[R]==MAX_FREQ) reconst(); c=prnt[c+T];
 do{ k=++freq[c]; if((unsigned)k>freq[l=c+1]){ while((unsigned)k>freq[++l]); l--; freq[c]=freq[l]; freq[l]=k;
   i=son[c]; prnt[i]=l; if(i<T) prnt[i+1]=l; j=son[l]; son[l]=i; prnt[j]=c; if(j<T) prnt[j+1]=c; son[c]=j; c=l; } }
 while((c=prnt[c])!=0); }
static int DecodeChar(void){ unsigned c=son[R]; while(c<T){ c+=GetBit(); c=son[c]; } c-=T; update(c); return c; }
static int DecodePosition(void){ unsigned i,j,c; i=GetByte(); c=(unsigned)d_code[i]<<6; j=d_len[i]; j-=2; while(j--) i=(i<<1)+GetBit(); return c|(i&0x3f); }
long lzhuf_decode(const unsigned char *src, size_t n, unsigned char **out) {
 if (n < 4) { *out = NULL; return -1; }
 in=src; inlen=n; inpos=4; getbuf=0; getlen=0;
 long size=src[0]|src[1]<<8|src[2]<<16|(long)src[3]<<24; if (size < 0 || size > (64L << 20)) { *out = NULL; return -1; }
 unsigned char *o=malloc(size?size:1); *out=o; if(!o) return -1; if(!size) return 0;
 make_tables(); StartHuff(); memset(text_buf,' ',N-F); int r=N-F; long count=0;
 while(count<size){ int c=DecodeChar(); if(c<256){ o[count++]=c; text_buf[r++]=c; r&=N-1; }
  else { int i=(r-DecodePosition()-1)&(N-1); int j=c-255+THRESHOLD; for(int k=0;k<j && count<size;k++){ c=text_buf[(i+k)&(N-1)]; o[count++]=c; text_buf[r++]=c; r&=N-1; } } }
 return size; }
