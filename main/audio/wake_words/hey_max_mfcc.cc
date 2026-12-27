#include "hey_max_mfcc.h"
#include <math.h>
namespace {
constexpr size_t N=1024, B=513, M=40, C=10, F=49, S=44100, H=882;
constexpr float PI=3.14159265358979323846f;
struct Complex { float r,i; };
static float melw[B][M], mfcc[F][C];
static Complex fft[N];
static bool ready=false;
float hzmel(float hz) {
  // TensorFlow linear_to_mel_weight_matrix uses the HTK convention.
  return 1127.0f * logf(1.0f + hz / 700.0f);
}
void make_mel() {
  float edge[M+2]; float lo=hzmel(20), hi=hzmel(8000);
  for(size_t i=0;i<M+2;i++) edge[i]=lo+(hi-lo)*float(i)/float(M+1);
  // TensorFlow excludes the DC bin, builds triangles in mel space, and
  // leaves each filter with a peak weight of 1.0 (no Slaney area scaling).
  for(size_t b=0;b<B;b++) {
    if (b==0) { for(size_t m=0;m<M;m++) melw[b][m]=0.0f; continue; }
    float hz=22050.0f*float(b)/512.0f;
    float mel=hzmel(hz);
    for(size_t m=0;m<M;m++) {
      float lower=(mel-edge[m])/(edge[m+1]-edge[m]);
      float upper=(edge[m+2]-mel)/(edge[m+2]-edge[m+1]);
      melw[b][m]=fmaxf(0.0f,fminf(lower,upper));
    }
  }
  ready=true;
}
void fft1024() {
  for(size_t i=1,j=0;i<N;i++) {
    size_t bit=N>>1; for(;j&bit;bit>>=1) j^=bit; j^=bit;
    if(i<j){Complex t=fft[i];fft[i]=fft[j];fft[j]=t;}
  }
  for(size_t len=2;len<=N;len<<=1) {
    float a=-2*PI/float(len), wr0=cosf(a), wi0=sinf(a);
    for(size_t base=0;base<N;base+=len) {
      float wr=1,wi=0;
      for(size_t j=0;j<len/2;j++) {
        Complex u=fft[base+j],v=fft[base+j+len/2];
        float vr=v.r*wr-v.i*wi,vi=v.r*wi+v.i*wr;
        fft[base+j]={u.r+vr,u.i+vi}; fft[base+j+len/2]={u.r-vr,u.i-vi};
        float nw=wr*wr0-wi*wi0; wi=wr*wi0+wi*wr0; wr=nw;
      }
    }
  }
}
}
extern "C" bool heymax_mfcc_quantize(const int16_t *pcm,size_t count,float scale,
 int32_t zero,int8_t *out,size_t out_count) {
  if(!pcm||!out||count!=S||out_count!=F*C||scale<=0) return false;
  if(!ready) make_mel();
  int32_t peak=0; for(size_t i=0;i<S;i++){int32_t v=pcm[i];if(v<0)v=-v;if(v>peak)peak=v;}
  float gain=0.9f/fmaxf(float(peak)/32768.0f,1.0e-3f);
  for(size_t f=0;f<F;f++) {
    for(size_t n=0;n<N;n++) {
      float w=0.5f-0.5f*cosf(2*PI*float(n)/float(N));
      float x=(float(pcm[f*H+n])/32768.0f)*gain*w; fft[n]={x,0};
    }
    fft1024(); float lm[M];
    for(size_t m=0;m<M;m++) {
      float e=0; for(size_t b=0;b<B;b++){float p=fft[b].r*fft[b].r+fft[b].i*fft[b].i;e+=p*melw[b][m];}
      lm[m]=logf(e+1.0e-6f);
    }
    for(size_t c=0;c<C;c++){float sum=0;for(size_t m=0;m<M;m++)sum+=lm[m]*cosf(PI*float(c)*(2*float(m)+1)/(2*float(M)));mfcc[f][c]=2*sum;}
  }
  float mean=0;for(size_t f=0;f<F;f++)for(size_t c=0;c<C;c++)mean+=mfcc[f][c];mean/=float(F*C);
  float var=0;for(size_t f=0;f<F;f++)for(size_t c=0;c<C;c++){float d=mfcc[f][c]-mean;var+=d*d;}var/=float(F*C);
  float sd=sqrtf(var)+1.0e-6f;size_t k=0;
  for(size_t f=0;f<F;f++)for(size_t c=0;c<C;c++){float v=(mfcc[f][c]-mean)/sd;v=fmaxf(-3,fminf(3,v));float q=nearbyintf(v/scale+float(zero));q=fmaxf(-128,fminf(127,q));out[k++]=int8_t(q);}
  return true;
}
