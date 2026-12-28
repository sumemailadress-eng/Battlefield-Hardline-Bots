// From a Visual Studio x64 developer prompt in the Source folder run
// cl /nologo /O2 /Gy /Isrc tools\test_floor_selection.c /link /OPT:REF
// Then run test_floor_selection.exe. This includes the real private planner helpers.
#include "nav.c"
#include <assert.h>
#include "motion.h"
static void test_motion(void)
{
 float a[3]={0},v[3]={6,2,-3},zero[3]={0};
 lead_runner(a,v,180.f/900,0);
 assert(fabsf(a[0]-1.2f)<.001f && fabsf(a[1]-.4f)<.001f && fabsf(a[2]+.6f)<.001f);
 v[0]=NAN;lead_runner(a,v,.2f,.08f);
 assert(isfinite(a[0]) && fabsf(a[2]+.6f)<.001f);
 float climb[3]={0,8,0};
 lead_runner(zero,climb,.3f,.08f);assert(zero[1]==.65f);
 float start[3]={0},end[3]={4,0,0},vel[3]={0};
 track_vehicle(vel,start,end,.2f);assert(vel[0]==10);
 end[0]=50;track_vehicle(vel,start,end,.2f);assert(vel[0]==0);
 assert(burst_scale(10,1)==1 && burst_scale(90,1)<burst_scale(90,0));
 float stairs[]={0,1,1,0,3,2,0,0,3};
 assert(!same_grade(start,stairs,3));
 stairs[4]=.8f;assert(same_grade(start,stairs,3));
 puts("Motion, burst timing and target tracking tests passed");
}
static int obstruction;
static int test_stairs(const float *a,const float *b,float *hit,float *normal){
 if(a[0]!=b[0])return obstruction==2 && a[2]>.2f;
 if(obstruction==1 && a[0]>.6f && a[0]<1.2f)return 0;
 hit[1]=floorf(a[0]*5+.01f)*.18f;normal[1]=1;
 return hit[1]>=b[1] && hit[1]<=a[1];
}
int main(void){
 test_motion();
 float low[]={0,0,0},high[]={2,1.8f,0},stacked[]={0,4,0};
 assert(nav_stair_clear(test_stairs,low,high));
 assert(nav_stair_clear(test_stairs,high,low));
 assert(!nav_stair_clear(test_stairs,low,stacked));
 obstruction=1;assert(!nav_stair_clear(test_stairs,low,high));
 obstruction=2;assert(!nav_stair_clear(test_stairs,low,high));
 NavGrid g={0};g.w=3;g.h=1;g.cell=2;
 float height[3*L]={0}; unsigned char flags[3*L]={0},edges[3*L]={0};
 g.height=height;g.flags=flags;g.edges=edges;
 for(int i=0;i<3;i++) for(int j=0;j<2;j++){
  int k=i*L+j;flags[k]=NAV_WALKABLE;edges[k]=1;height[k]=j?65.4f:72.4f;
 }
 assert(nearest_node(&g,2,65.4f,0)==L+1);
 assert(nearest_node(&g,2,72.4f,0)==L);
 assert(nearest_node(&g,2,69,0)==-1);
 height[L+1]=66.7f;assert(nearest_node(&g,2,65.4f,0)!=L+1);
 flags[L+1]=0;assert(nearest_node(&g,2,65.4f,0)==1);
 flags[1]=flags[2*L+1]=0;assert(nearest_node(&g,2,65.4f,0)==-1);
 assert(nearest_node(&g,2,NAN,0)==L);
 g_pathMask=edges;assert(nearest_node(&g,2,70,0)==L);
 g_pathMask=NULL;
 NavRequest moving={0};
 moving.grid=&g;moving.state=2;moving.target[1]=72.4f;
 assert(request_same_goal(&moving,1,72.4f,0));
 assert(request_same_goal(&moving,2,72.4f,0));
 assert(!request_same_goal(&moving,3,72.4f,0));
 assert(!request_same_goal(&moving,1,73.2f,0));
 moving.mask=edges;assert(!request_same_goal(&moving,1,72.4f,0));
 moving.mask=NULL;moving.state=3;moving.n=1;
 assert(request_same_goal(&moving,2,72.4f,0));
 moving.ray=test_stairs;assert(!request_same_goal(&moving,2,72.4f,0));
 // A failed middle waypoint must not be silently restored by smoothing.
 double now=now_ms();
 g.serial=7;
 g_activeRequest=0;
 g_requests[0].grid=&g;
 g_requests[0].phase=2;
 g_requests[0].startedAt=now;
 avoidFoot[L].grid=&g;avoidFoot[L].node=L;avoidFoot[L].until=now+1000;
 assert(!straight_walkable(&g,0,2*L));
 assert(straight_walkable(&g,0,L));
 g_requests[0].startedAt=now+1001;
 assert(straight_walkable(&g,0,2*L));
 // Loop penalties also apply outside Rescue, isolated by bot and floor.
 NavRequest *q=&g_requests[0];q->serial=g.serial;q->owner=0;
 q->startedAt=now;
 avoidFoot[L].until=0;
 float middle[]={2,72.4f,0};
 nav_walk_loop(0,&g,middle);
 assert(request_foot_cost(q,L)>0 && !straight_walkable(&g,0,2*L));
 assert(request_foot_cost(q,L+1)==0);
 q->owner=1;assert(request_foot_cost(q,L)==0);
 q->owner=0;q->mask=edges;assert(request_foot_cost(q,L)==0);
 q->mask=NULL;q->startedAt=now+25000;
 assert(request_foot_cost(q,L)==0 && straight_walkable(&g,0,2*L));
 g_activeRequest=-1;
 puts("Floor selection and detour smoothing tests passed");return 0;
}
