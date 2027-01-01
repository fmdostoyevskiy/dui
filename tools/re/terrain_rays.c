/* Rays through the real terrain triangles against height grids of several spacings, in the terms of the LoS tool.
 *   python3 terrain_mesh.py MAP.dat m_NAME; clang -O2 terrain_rays.c -o terrain_rays -lm; ./terrain_rays NAME [RAYS]
 * RAYS: lines of eye x y z, target x y z and the distance the game gave (the [los] check=1 details in dui.log). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
typedef struct { float v[9]; } tri;
typedef struct { tri *t; int n; int *start,*list,W,H; } mesh;
#define CELL 2048.0f
static mesh load(const char *p){ mesh m={0}; FILE*f=fopen(p,"rb"); if(!f) return m; fseek(f,0,2); m.n=ftell(f)/36; rewind(f); m.t=malloc(m.n*36); if(fread(m.t,36,m.n,f)!=(size_t)m.n) exit(1); fclose(f);
 m.W=2+(int)(2621440*1.3/CELL); m.H=m.W; m.start=calloc(m.W*m.H+2,4);
 for(int pass=0;pass<2;pass++){ for(int i=0;i<m.n;i++){ float*v=m.t[i].v; float x0=fminf(v[0],fminf(v[3],v[6])),x1=fmaxf(v[0],fmaxf(v[3],v[6])),y0=fminf(v[1],fminf(v[4],v[7])),y1=fmaxf(v[1],fmaxf(v[4],v[7]));
   int a=(int)((x0-1)/CELL),b=(int)((x1+1)/CELL),c=(int)((y0-1)/CELL),d=(int)((y1+1)/CELL); if(a<0)a=0; if(c<0)c=0;
   for(int y=c;y<=d;y++)for(int x=a;x<=b;x++){ int k=y*m.W+x; if(!pass) m.start[k+2]++; else m.list[m.start[k+1]++]=i; } }
  if(!pass){ for(int k=2;k<m.W*m.H+2;k++) m.start[k]+=m.start[k-1]; m.list=malloc(4*(size_t)m.start[m.W*m.H+1]); } }
 return m; }
/* topmost surface, as the game's batch: -1 if none */
static float top(const mesh*m,float x,float y){ float best=-1; int cx=(int)(x/CELL),cy=(int)(y/CELL); if(cx<0||cy<0||cx>=m->W||cy>=m->H) return -1; int k=cy*m->W+cx;
 for(int q=m->start[k];q<m->start[k+1];q++){ const float*v=m->t[m->list[q]].v; double ax=v[3]-v[0],ay=v[4]-v[1],bx=v[6]-v[0],by=v[7]-v[1],det=ax*by-ay*bx; if(fabs(det)<1e-3) continue; double px=x-v[0],py=y-v[1],s=(px*by-py*bx)/det,t=(ax*py-ay*px)/det; if(s<-1e-6||t<-1e-6||s+t>1+1e-6) continue; float z=v[2]+s*(v[5]-v[2])+t*(v[8]-v[2]); if(z>best) best=z; } return best; }
/* first hit distance fraction along a->b, or 2 */
static double hit(const mesh*m,const float*a,const float*b){ double best=2; double dx=b[0]-a[0],dy=b[1]-a[1],dz=b[2]-a[2]; int cx=(int)(a[0]/CELL),cy=(int)(a[1]/CELL),ex=(int)(b[0]/CELL),ey=(int)(b[1]/CELL);
 int sx=dx>0?1:-1,sy=dy>0?1:-1; double tx=dx?(((cx+(dx>0))*CELL)-a[0])/dx:1e9,ty=dy?(((cy+(dy>0))*CELL)-a[1])/dy:1e9,ddx=dx?fabs(CELL/dx):1e9,ddy=dy?fabs(CELL/dy):1e9;
 for(int guard=0;guard<5000;guard++){ if(cx>=0&&cy>=0&&cx<m->W&&cy<m->H){ int k=cy*m->W+cx; for(int q=m->start[k];q<m->start[k+1];q++){ const float*v=m->t[m->list[q]].v;
   double e1x=v[3]-v[0],e1y=v[4]-v[1],e1z=v[5]-v[2],e2x=v[6]-v[0],e2y=v[7]-v[1],e2z=v[8]-v[2]; double px=dy*e2z-dz*e2y,py=dz*e2x-dx*e2z,pz=dx*e2y-dy*e2x,det=e1x*px+e1y*py+e1z*pz; if(fabs(det)<1e-6) continue; double tx_=a[0]-v[0],ty_=a[1]-v[1],tz_=a[2]-v[2]; double u=(tx_*px+ty_*py+tz_*pz)/det; if(u<0||u>1) continue; double qx=ty_*e1z-tz_*e1y,qy=tz_*e1x-tx_*e1z,qz=tx_*e1y-ty_*e1x; double w=(dx*qx+dy*qy+dz*qz)/det; if(w<0||u+w>1) continue; double t=(e2x*qx+e2y*qy+e2z*qz)/det; if(t>=0&&t<=1&&t<best) best=t; } }
   double lim=fmin(tx,ty); if(best<=lim||(cx==ex&&cy==ey)) break; if(tx<ty){tx+=ddx;cx+=sx;} else {ty+=ddy;cy+=sy;} if(lim>1) break; } return best; }
static mesh M,O;
static float topboth(float x,float y){ float a=top(&M,x,y),b=O.n?top(&O,x,y):-1; return a>b?a:b; }
/* grid of heights, lazily */
typedef struct { float step; int w,h; float *z; int objects; } grid;
static grid mk(float step,int objects){ grid g={step,(int)(1310720/step)+2,(int)(1966080/step)+2,0,objects}; g.z=malloc(4*(size_t)g.w*g.h); for(long i=0;i<(long)g.w*g.h;i++) g.z[i]=-2; return g; }
static float node(grid*g,int x,int y){ if(x<0)x=0;if(y<0)y=0;if(x>=g->w)x=g->w-1;if(y>=g->h)y=g->h-1; float*z=&g->z[(long)y*g->w+x]; if(*z==-2){ float X=fminf(x*g->step,1310720),Y=fminf(y*g->step,1966080); *z=g->objects?topboth(X,Y):top(&M,X,Y); if(*z<0)*z=0; } return *z; }
/* crossing both line families, as the tracer */
static int ghit(grid*g,const float*a,const float*b){ double dx=b[0]-a[0],dy=b[1]-a[1],dz=b[2]-a[2]; for(int ax=0;ax<2;ax++){ double d=ax?dy:dx,s=a[ax]/g->step,e=b[ax]/g->step; if(fabs(d)<1e-6) continue; int lo=(int)ceil(fmin(s,e)),hi=(int)floor(fmax(s,e)); for(int i=lo;i<=hi;i++){ double t=(i*(double)g->step-a[ax])/d; if(t<=0||t>=1) continue; double o=(ax?a[0]+dx*t:a[1]+dy*t)/g->step; int j=(int)floor(o); double f=o-j; double z=ax?node(g,j,i)*(1-f)+node(g,j+1,i)*f:node(g,i,j)*(1-f)+node(g,i,j+1)*f; if(z>a[2]+dz*t) return 1; } } return 0; }
int main(int c,char**v){ char p[200]; sprintf(p,"m_%s.terrainonly",v[1]); M=load(p); sprintf(p,"m_%s.objectsonly",v[1]); O=load(p);
 float step[]={512,256,128,64}; grid g[5]; for(int i=0;i<4;i++) g[i]=mk(step[i],1); g[4]=mk(512,0);
 if(c>2){ FILE*f=fopen(v[2],"r"); float a[3],b[3],r; while(fscanf(f,"%f%f%f%f%f%f%f",a,a+1,a+2,b,b+1,b+2,&r)==7){ double L=sqrt(pow(b[0]-a[0],2)+pow(b[1]-a[1],2)+pow(b[2]-a[2],2)); double h=hit(&M,a,b),h2=hit(&O,a,b); printf("game %.1f | mesh %.1f objects %.1f | grids %d%d%d%d\n",r,h<=1?h*L:-1,h2<=1?h2*L:-1,ghit(&g[0],a,b),ghit(&g[1],a,b),ghit(&g[2],a,b),ghit(&g[3],a,b)); } }
 srand(5); long n=0,hid=0,bad[5]={0},og[5]={0},obj=0; double err[5]={0},worst[5]={0};
 for(int e=0;e<40;e++){ float a[3]; do { a[0]=rand()/(float)RAND_MAX*1310720; a[1]=rand()/(float)RAND_MAX*1966080; a[2]=topboth(a[0],a[1]); } while(a[2]<0); a[2]+=520; if(e==0&&c>2){a[0]=944222.81;a[1]=1556621.75;a[2]=41475.82;}
  for(int k=0;k<3000;k++){ double R=260000*sqrt(rand()/(double)RAND_MAX),A=6.2831853*rand()/RAND_MAX; float b[3]={a[0]+R*cos(A),a[1]+R*sin(A)}; float z=topboth(b[0],b[1]); if(z<0) continue; b[2]=z+520; double m=hit(&M,a,b),o=hit(&O,a,b); int H=m<=1||o<=1; n++; hid+=H; obj+=(o<=1&&m>1);
   for(int i=0;i<5;i++){ int G=ghit(&g[i],a,b); if(G!=H){bad[i]++; og[i]+=G;} } } }
 printf("%s: %ld rays, hidden %.1f%%, only by objects %ld\n",v[1],n,100.*hid/n,obj); for(int i=0;i<5;i++) printf("  grid %4.0f%s: differ %.3f%%  (grid hides wrongly %.3f%%, misses %.3f%%)\n",g[i].step,g[i].objects?"":" no objects",100.*bad[i]/n,100.*og[i]/n,100.*(bad[i]-og[i])/n); }
