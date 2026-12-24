#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
/* sim TRACE MAPFILE(n maps of 65536 u16) -> misses per map, and the worst 1.45 ms-ish window (by share of trace) */
int main(int c, char **v){
  FILE *f=fopen(v[1],"rb"); fseek(f,0,2); long n=ftell(f)/2; rewind(f); uint16_t *t=malloc(n*2); fread(t,2,n,f); fclose(f);
  f=fopen(v[2],"rb"); uint16_t m[65536];
  while(fread(m,2,65536,f)==65536){
    uint16_t tag[128][4]; memset(tag,255,sizeof tag); long miss=0; long win=n/165, wm=0, worst=0; static long W[4000]; int wn=0;
    for(long i=0;i<n;i++){ uint16_t l=m[t[i]]>>2; uint16_t *s=tag[l&127];
      if(s[0]==l) ; else if(s[1]==l){s[1]=s[0];s[0]=l;} else if(s[2]==l){s[2]=s[1];s[1]=s[0];s[0]=l;}
      else { if(s[3]!=l){miss++;wm++;} s[3]=s[2];s[2]=s[1];s[1]=s[0];s[0]=l; }
      if((i+1)%win==0){ if(wn<4000)W[wn++]=wm; if(wm>worst)worst=wm; wm=0; } }
    /* 95th percentile window */
    for(int a=1;a<wn;a++){long x=W[a];int b=a-1;while(b>=0&&W[b]>x){W[b+1]=W[b];b--;}W[b+1]=x;}
    printf("%ld %ld %ld\n",miss,W[wn*95/100],worst); fflush(stdout);
  }
}
