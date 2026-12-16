// From a Visual Studio x64 developer prompt in the Source folder run
// cl /nologo /O2 /Gy /Isrc tools\test_floor_selection.c /link /OPT:REF
// Then run test_floor_selection.exe. This includes the real private planner helpers.
#include "nav.c"
#include <assert.h>
int main(void){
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
 puts("8 floor selection tests passed");return 0;
}
