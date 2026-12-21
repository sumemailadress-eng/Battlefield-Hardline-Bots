// Positions are from the dedicated level's open prompts and wired button events.
typedef struct MapDoor {
    float gate[3],control[3],radius,hold,nx,nz;
    int remote,paired;
    ULONGLONG busyUntil,failedAt;
} MapDoor;
static MapDoor mapDoors[1024];
static int mapDoorCount,doorIndexLoaded;
static unsigned doorGridSerial;
// A failed breach beside a doorway cannot invalidate the doorway itself.
// Preserve only existing edges intersecting its aperture, on this floor.
static unsigned door_edges(const NavGrid *g,int node){
    float p[3];nav_node_pos(g,node,p);
    unsigned keep=0;
    for(int k=0;k<mapDoorCount;k++){
        const MapDoor *d=mapDoors+k;
        float x=p[0]-d->gate[0],z=p[2]-d->gate[2];
        if(fabsf(x)>g->cell+1.2f || fabsf(z)>g->cell+1.2f || fabsf(p[1]+1-d->gate[1])>.85f)continue;
        for(int j=0;j<8;j+=2){
            if(!(g->fences[node]&(1u<<j)))continue;
            float dx=j==0?g->cell:j==4?-g->cell:0,dz=j==2?g->cell:j==6?-g->cell:0;
            float dot=dx*d->nx+dz*d->nz;
            if(fabsf(dot)<.45f*g->cell)continue;
            float f=-(x*d->nx+z*d->nz)/dot;
            float end[]={p[0]+dx,p[1],p[2]+dz};
            if(f>=0 && f<=1 && fabsf((x+f*dx)*d->nz-(z+f*dz)*d->nx)<(d->paired?1.05f:.52f)
               && !nav_fixed_wall_blocks(p,end))keep|=1u<<j;
        }
    }
    return keep;
}
static int indexed_panel(const float *hit)
{
    for (int k=0;k<mapDoorCount;k++) {
        MapDoor *d=&mapDoors[k];
        float dx=hit[0]-d->gate[0],dz=hit[2]-d->gate[2];
        if (fabsf(hit[1]-d->gate[1])<1.3f && dx*dx+dz*dz<2.25f &&
            fabsf(dx*d->nx+dz*d->nz)<0.65f) return 1;
    }
    return 0;
}
static void door_index_reset(void)
{
    nav_clear_fixed_walls();mapDoorCount=doorIndexLoaded=0;doorGridSerial=0;
}
static void door_index_tick(void)
{
    if (!g_levelKey[0]) return;
    if (!doorIndexLoaded) {
        char key[80],path[160],line[256];
        map_key(key,sizeof key);snprintf(path,sizeof path,"Thugbot_doors\\%s.doors",key);
        FILE *f=fopen(path,"r");doorIndexLoaded=1;
        if (!f) return;
        int walls=0,controls=0;
        while (fgets(line,sizeof line,f)) {
            char *record=line;
            if (*record=='@') {
                char *space=strchr(record,' ');const char *mode=strrchr(g_levelKey,'_');
                if (!space || !mode) continue;
                *space=0;if (_stricmp(record+1,mode+1)) continue;
                record=space+1;
            }
            float ax,az,bx,bz,low,high;
            if (sscanf(record,"wall %f %f %f %f %f %f",&ax,&az,&bx,&bz,&low,&high)==6) {
                nav_add_fixed_wall(ax,az,bx,bz,low,high);walls++;continue;
            }
            MapDoor d={0};char kind[12];
            if (sscanf(record,"%11s %f %f %f %f %f %f %f %f %f %f",kind,
                d.gate,d.gate+1,d.gate+2,d.control,d.control+1,d.control+2,&d.radius,&d.hold,&d.nx,&d.nz)!=11) continue;
            d.remote=!strcmp(kind,"button");d.paired=!strcmp(kind,"double");
            if ((!d.remote && strcmp(kind,"direct") && strcmp(kind,"double")) || mapDoorCount>=1024 ||
                !(d.radius>0 && d.radius<=12 && d.hold>=0 && d.hold<=5)) continue;
            // Older indexes used the common pivot of the five stacked
            // shutter panels. The opening starts at that jamb, not its centre.
            if(d.remote && !strcmp(key,"mp_bloodout") && d.nx==0 && d.nz==0){
                if(fabsf(d.gate[0]-33.84f)<.1f && (fabsf(d.gate[2]+43.81f)<.1f || fabsf(d.gate[2]+22.03f)<.1f)){
                    d.gate[2]+=2.56f;d.nx=1;
                }else if(fabsf(d.gate[0]-42.16f)<.1f && fabsf(d.gate[2]+38.15f)<.1f){
                    d.gate[0]-=2.56f;d.nz=1;
                }
            }
            mapDoors[mapDoorCount++]=d;controls+=d.remote;
        }
        fclose(f);
        H->log("door index: %s, %d open prompts, %d wired control links, %d fixed bar spans",key,mapDoorCount-controls,controls,walls);
    }
    if (g_nav && !g_navBuilding && doorGridSerial!=g_nav->serial) {
        doorGridSerial=g_nav->serial;
        int cuts=nav_cut_fixed_walls(g_nav);
        if(cuts)H->log("door index: removed %d grid crossings through fixed bars",cuts);
    }
}

static int door_floor(const float *at,float y,float *floor)
{
    float a[3]={at[0],y+0.9f,at[2]},b[3]={at[0],y-1.0f,at[2]},normal[3];
    return ray_cast(a,b,floor,normal) && normal[1]>0.65f;
}

// Approach the control from accessible ground on this side. The actual switch can be on a wall.
static int control_stance(const MapDoor *d,const float *p,float *stance)
{
    float distance=dist2d(p,d->control);
    float eyeY=p[1]+1.15f;
    float budget=d->radius*d->radius-(eyeY-d->control[1])*(eyeY-d->control[1]);
    if (budget<=0) return 0;
    float stand=fminf(1.15f,sqrtf(budget)*0.78f);
    if(!d->remote && d->nx*d->nx+d->nz*d->nz>.9f){
        float side=(p[0]-d->gate[0])*d->nx+(p[2]-d->gate[2])*d->nz;
        float off=copysignf(fminf(1.48f,sqrtf(budget)*.76f),side);
        float q[]={d->gate[0]+off*d->nx,p[1],d->gate[2]+off*d->nz};
        if(door_floor(q,p[1],stance) && dist2d(stance,d->control)<sqrtf(budget)-.08f &&
           foot_connector(p,stance))return 1;
    }
    if (distance<=stand) { memcpy(stance,p,12);return 1; }
    float u=(distance-stand)/distance;
    float towards[3]={p[0]+u*(d->control[0]-p[0]),p[1],p[2]+u*(d->control[2]-p[2])};
    return door_floor(towards,p[1],stance) && foot_connector(p,stance);
}

// A switch around a corner may require a short foot route. Test candidate
// stances at interaction height and let the normal planner verify the walk.
static int routed_control_stance(const MapDoor *d,const float *p,float *stance)
{
    float yaw=atan2f(p[0]-d->control[0],p[2]-d->control[2]),best=1e9f;
    for(int j=0;j<16;j++) {
        float angle=yaw+j*0.392699f;
        float ring=fminf(1.2f,d->radius*0.7f);
        float q[3]={d->control[0]+sinf(angle)*ring,p[1],d->control[2]+cosf(angle)*ring},floor[3];
        if(!door_floor(q,p[1],floor) &&
           (!d->remote || !door_floor(q,d->control[1]-1.25f,floor) || fabsf(floor[1]-p[1])>1.55f))continue;
        float eye[3]={floor[0],floor[1]+1.15f,floor[2]},hit[3];
        if (ring*ring+(eye[1]-d->control[1])*(eye[1]-d->control[1])>d->radius*d->radius) continue;
        if (ray_cast(eye,d->control,hit,NULL) && dist2d(hit,d->control)>0.3f) continue;
        // A switch attached to the frame needs a stance offset from the wall,
        // on the reachable side. Nearest Euclidean point can be inside the shutter.
        float score=dist2d(p,floor);
        if(!foot_connector(p,floor))score+=40;
        if(d->remote){
            float side=(p[0]-d->gate[0])*d->nx+(p[2]-d->gate[2])*d->nz;
            float offset=(floor[0]-d->gate[0])*d->nx+(floor[2]-d->gate[2])*d->nz;
            if(offset*side<0)score+=8;
        }
        if (score<best) {best=score;memcpy(stance,floor,12);}
    }
    return best<1e9f;
}

static int door_visible(const MapDoor *d,const float *floor)
{
    float eye[3]={floor[0],floor[1]+1.15f,floor[2]},hit[3];
    return !ray_cast(eye,d->control,hit,NULL) || dist2d(hit,d->control)<=0.30f;
}

// Indoor controls may be in an aisle narrower than the route grid.
// Keep both shoulders clear and reject unsupported steps and fixed bars.
static int door_walk(const float *p,const float *q)
{
    float len=dist2d(p,q);
    if(len<.08f)return fabsf(p[1]-q[1])<.2f;
    if(fabsf(p[1]-q[1])>.24f+.72f*len || nav_fixed_wall_blocks(p,q))return 0;
    for(int i=-1;i<=1;i++){
        float x=(p[2]-q[2])*.34f*i/len,z=(q[0]-p[0])*.34f*i/len;
        for(int k=0;k<2;k++){
            float h=k?1.35f:.46f;
            float a[3]={p[0]+x,p[1]+h,p[2]+z},b[3]={q[0]+x,q[1]+h,q[2]+z};
            if(ray_cast(a,b,NULL,NULL))return 0;
        }
    }
    return floor_continuous(p,q);
}

// The paired sliding panels share a switch. The centre seam and the
// ordinary shoulder rays miss the resting leaves on this level.
static int vault_gate(const MapDoor *d){
    return d->remote && strstr(g_levelKey,"mp_bank") &&
        fabsf(d->control[0]-36.12f)<.12f && fabsf(d->control[2]+11.12f)<.12f;
}
static int vault_blocked(const MapDoor *d){
    int leaves=0;
    for(int i=-1;i<=1;i+=2){
        float a[]={d->gate[0]+d->nx+.5f*i*d->nz,d->gate[1]-.45f,d->gate[2]+d->nz-.5f*i*d->nx};
        float z[]={a[0]-2*d->nx,a[1],a[2]-2*d->nz};
        if(ray_cast(a,z,NULL,NULL))leaves++;
    }
    return leaves==2;
}

// Keep the exit lane and the operator's approach clear. Leave combat,
// other door users and bots already crossing alone.
static int vault_yield(Bot *b,void *soldier,const float *p,ULONGLONG t){
    if(b->doorId || b->openingUntil>t || !strstr(g_levelKey,"mp_bank") ||
       fabsf(p[1]-65.45f)>.65f || p[0]<25 || p[0]>40 || p[2]<-16 || p[2]>-6)return 0;
    for(int i=0;i<H->botCount;i++){
        Bot *other=g_bot+i;
        if(other==b || !other->player || other->player!=H->bots[i] || other->doorId<1 ||
           other->doorId>mapDoorCount || other->doorUntil<=t)continue;
        MapDoor *d=mapDoors+other->doorId-1;
        if(!vault_gate(d))continue;
        float dx=p[0]-d->gate[0],dz=p[2]-d->gate[2];
        float along=dx*d->nx+dz*d->nz,side=dx*d->nz-dz*d->nx;
        int lane=fabsf(along)<1.75f && fabsf(side)<.82f;
        int room=dist2d(p,d->control)<1.8f && !other->doorStandby;
        if(!lane && !room)continue;
        for(int j=0;j<2;j++){
            float sign=(side<0?-1.f:1.f)*(j?-1.f:1.f);
            float q[]={d->gate[0]+(along<0?-1.85f:1.85f)*d->nx+sign*d->nz*1.1f,p[1],
                       d->gate[2]+(along<0?-1.85f:1.85f)*d->nz-sign*d->nx*1.1f},floor[3];
            if(room){q[0]=38.5f;q[2]=j?-10.8f:-9.3f;}
            if(door_floor(q,p[1],floor) && door_walk(p,floor)){
                if(t>=b->doorLookAt){H->log("vault: %s yielding to %s",(char*)b->player+OFF_PLAYER_NAME,(char*)other->player+OFF_PLAYER_NAME);b->doorLookAt=t+2000;}
                b->why="clearing vault lane";b->buttons|=BTN_USE_RELEASE;
                steer_towards(b,soldier,floor);return 1;
            }
        }
    }
    return 0;
}
static int gate_clear(const MapDoor *d,const float *a,const float *z){
    return (!vault_gate(d) || !vault_blocked(d)) && foot_connector(a,z);
}
// A single open leaf can leave the centre seam blocked.
static int open_leaf(const MapDoor *d,float *a,float *z){
    if(d->remote)return 0;
    for(int j=0;j<(d->paired?7:3);j++){
        static const float offsets[]={0,.18f,-.18f,.48f,-.48f,.7f,-.7f};
        float off=offsets[j];
        float dx=off*d->nz,dz=-off*d->nx;
        // Sample the threshold itself. The pavement can be a step lower
        // than the lobby and the leaves can swing across the outer approach.
        float p[]={a[0]+dx,a[1],a[2]+dz},q[]={z[0]+dx,z[1],z[2]+dz},u[3],v[3];
        if(door_floor(p,a[1],u) && door_floor(q,z[1],v) && door_walk(u,v)){
            memcpy(a,u,12);memcpy(z,v,12);return 1;
        }
        float l[]={p[0]+.15f*(q[0]-p[0]),p[1],p[2]+.15f*(q[2]-p[2])};
        float r[]={q[0]+.15f*(p[0]-q[0]),q[1],q[2]+.15f*(p[2]-q[2])};
        if(door_floor(l,p[1],u) && door_floor(r,q[1],v) && door_walk(u,v) &&
           door_walk(v,q) && door_walk(p,u)){
            memcpy(a,u,12);memcpy(z,q,12);return 1;
        }
    }
    return 0;
}
// Approach from inside the control room, away from the overlapping
// entrance prompt. Move along the panel if someone occupies the spot.
static int vault_stance(const MapDoor *d,const float *p,float *goal,int retry){
    for(int j=0;j<3;j++){
        int k=(j+retry)%3;
        float q[]={36.65f+.32f*k,65.45f,-10.1f-.24f*k};
        if(door_walk(p,q) && door_visible(d,q)){memcpy(goal,q,12);return 1;}
    }
    return 0;
}
// Bounded local search, once per switch trip. Follow the floor from the
// previous step, never snap onto an overlapping ceiling or basement.
static int door_detour(Bot *b,const MapDoor *d,const float *p)
{
    enum { W=47, M=W*W, START=M/2 };
    typedef struct {float pos[3],cost,rank;int parent,seen;} Step;
    Step steps[M]={0};
    memcpy(steps[START].pos,p,12);steps[START].seen=1;
    const float *target=b->doorReturning?b->doorNear:d->control;
    for(int count=0;count<320;count++){
        int i=-1;float best=1e9f;
        for(int j=0;j<M;j++)if(steps[j].seen==1 && steps[j].rank<best){best=steps[j].rank;i=j;}
        if(i<0)break;
        Step *s=steps+i;s->seen=2;
        float gap=dist2d(s->pos,target),dy=s->pos[1]+1.15f-target[1];
        if(b->doorReturning ? (gap<2 && door_walk(s->pos,target)) :
           (gap*gap+dy*dy<(d->radius-.2f)*(d->radius-.2f) && door_visible(d,s->pos))){
            int chain[321],n=0;
            for(int j=i;j!=START;j=steps[j].parent)chain[n++]=j;
            int used=0;
            const float *from=p;
            while(n){
                int k=0;
                while(k<n-1 && !door_walk(from,steps[chain[k]].pos))k++;
                if(used==16)return 0;
                from=steps[chain[k]].pos;
                memcpy(b->doorPath+3*used++,from,12);n=k;
            }
            if(!b->doorReturning){
                memcpy(b->doorStance,s->pos,12);
                if(vault_gate(d))vault_stance(d,s->pos,b->doorStance,0);
            }
            b->doorPathN=used;b->doorWp=0;b->doorRouted=used>0;
            return 1;
        }
        for(int z=-1;z<=1;z++)for(int x=-1;x<=1;x++){
            int j=i+z*W+x;
            if(j<0 || j>=M || i%W+x<0 || i%W+x>=W || steps[j].seen==2)continue;
            Step *a=steps+j;float cost=s->cost+(x&&z?.71f:.5f);
            if(a->seen && cost>=a->cost)continue;
            float q[3]={s->pos[0]+.5f*x,s->pos[1],s->pos[2]+.5f*z},floor[3];
            if(!door_floor(q,q[1],floor) || !door_walk(s->pos,floor))continue;
            memcpy(a->pos,floor,12);a->parent=i;a->seen=1;
            a->cost=cost+.4f*fabsf(floor[1]-q[1]);a->rank=a->cost+1.35f*dist2d(floor,target);
        }
    }
    return 0;
}

// A control room can have its own ordinary door. Only use an entrance
// whose inside landing actually sees the switch and whose outside is reachable.
static int control_room(Bot *b,const MapDoor *d,const float *p,ULONGLONG t)
{
    for(int k=0;k<mapDoorCount;k++){
        MapDoor *e=mapDoors+k;
        if(e->remote || e->busyUntil>t || dist2d(e->gate,d->control)>4 ||
           fabsf(e->gate[1]-d->control[1])>1)continue;
        for(int sign=-1;sign<=1;sign+=2){
            float a[3]={e->gate[0]+sign*1.1f*e->nx,e->gate[1]-1.15f,e->gate[2]+sign*1.1f*e->nz};
            float z[3]={e->gate[0]-sign*1.1f*e->nx,a[1],e->gate[2]-sign*1.1f*e->nz};
            float outside[3],inside[3];
            if(!door_floor(a,a[1],outside) || !door_floor(z,z[1],inside) ||
               !door_visible(d,inside) || !door_visible(e,outside) || nav_fixed_wall_blocks(outside,inside) ||
               door_walk(outside,inside))continue;
            MapDoor approach=*e;
            memcpy(approach.control,outside,12);approach.control[1]+=1.15f;
            approach.radius=.67f;
            if(!door_detour(b,&approach,p))continue;
            b->doorAccess=k+1;e->busyUntil=t+16000;
            memcpy(b->accessIn,inside,12);memcpy(b->accessOut,outside,12);
            return 1;
        }
    }
    return 0;
}

static int button_route(Bot *b,const MapDoor *d,const float *p,ULONGLONG t)
{
    if(control_room(b,d,p,t) || door_detour(b,d,p))return (int)(d-mapDoors);
    for(int k=0;k<mapDoorCount;k++){
        MapDoor *e=mapDoors+k;
        if(e!=d && e->remote && e->busyUntil<=t && dist2d(e->gate,d->gate)<.35f &&
           fabsf(e->gate[1]-d->gate[1])<1.6f &&
           (control_room(b,e,p,t) || door_detour(b,e,p)))return k;
    }
    return (int)(d-mapDoors);
}

// A closed security gate can isolate its own control room. Ask an idle
// teammate with a clear walk on the switch side to perform the interaction.
static int door_assist(Bot *b,const float *p,ULONGLONG t)
{
    if(b->doorId || b->openingUntil>t || b->doorCheck>t || !mapDoorCount)return 0;
    for(int i=0;i<H->botCount;i++){
        Bot *caller=g_bot+i;
        if(!caller->doorWait || caller->doorWait<=t || caller->doorId<1 || caller->doorId>mapDoorCount ||
           caller==b || !caller->player || H->bots[i]!=caller->player ||
           FIELD(caller->player,OFF_PLAYER_TEAM,int)!=FIELD(b->player,OFF_PLAYER_TEAM,int))continue;
        MapDoor *d=mapDoors+caller->doorId-1;
        if(dist2d(p,d->control)>10 || fabsf(p[1]+1.15f-d->control[1])>1.3f ||
           gate_clear(d,caller->doorNear,caller->doorFar))continue;
        b->doorReturning=b->doorAccess=b->doorRouted=b->doorRetry=b->doorBackN=0;
        b->doorPathN=b->doorWp=0;
        if(vault_gate(d)){
            if(!vault_stance(d,p,b->doorStance,0)){
                // Keep the search on the corridor side of the locked panels.
                if(p[2]>-12.45f && p[0]<35.8f)continue;
                b->doorCheck=t+1200;
                button_route(b,d,p,t);
                if(!b->doorPathN)continue;
            }
        }else if(!control_stance(d,p,b->doorStance) || !door_visible(d,b->doorStance))continue;
        b->doorId=caller->doorId;b->doorHelper=1;b->doorStandby=0;b->doorWait=0;
        b->doorStable=b->doorPressed=b->doorCheck=0;
        memcpy(b->doorNear,caller->doorNear,12);memcpy(b->doorFar,caller->doorFar,12);
        caller->doorWait=0;caller->doorUntil=b->doorUntil=t+16000;
        H->log("door index: %s taking switch for %s",(char*)b->player+OFF_PLAYER_NAME,(char*)caller->player+OFF_PLAYER_NAME);
        return 1;
    }
    return 0;
}

static int select_map_door(Bot *b,const float *p,const float *aim,ULONGLONG t)
{
    float dx=aim[0]-p[0],dz=aim[2]-p[2],len=hypotf(dx,dz);
    if (len<0.35f) return 0;
    dx/=len;dz/=len;
    float best=1e9f;int chosen=-1,routed=0;
    for(int k=0;k<mapDoorCount;k++) {
        MapDoor *d=&mapDoors[k];
        if (d->busyUntil>t || fabsf(d->gate[1]-(p[1]+1.15f))>1.55f) continue;
        float x=d->gate[0]-p[0],z=d->gate[2]-p[2],along=x*dx+z*dz;
        if(along<0.05f || along>fminf(d->remote?7.0f:4.5f,len+1.15f) || fabsf(z*dx-x*dz)>(d->remote?1.85f:1.0f)) continue;
        float nx=d->nx,nz=d->nz;
        if (nx*nx+nz*nz<0.5f) {nx=dx;nz=dz;}
        if(nx*x+nz*z<0) {nx=-nx;nz=-nz;}
        if(nx*dx+nz*dz<0.35f) continue;
        if(d->remote && strstr(g_levelKey,"mp_bloodout") &&
           (d->control[0]-d->gate[0])*nx+(d->control[2]-d->gate[2])*nz>.08f)continue;
        float nearPt[3]={d->gate[0]-0.9f*nx,p[1],d->gate[2]-0.9f*nz};
        float farPt[3]={d->gate[0]+0.95f*nx,p[1],d->gate[2]+0.95f*nz};
        float nearFloor[3],farFloor[3],stance[3];
        if (!door_floor(nearPt,p[1],nearFloor) || !door_floor(farPt,p[1],farFloor) ||
            nav_fixed_wall_blocks(nearFloor,farFloor) || gate_clear(d,nearFloor,farFloor)) continue;
        if(vault_gate(d) && !vault_blocked(d))continue;
        // A wall beside a door must not trigger the door. Check the approach on our side.
        if (!foot_connector(p,nearFloor)) continue;
        int direct=control_stance(d,p,stance) && door_visible(d,stance);
        if (!direct && !routed_control_stance(d,p,stance))continue;
        if(!direct)direct=foot_connector(p,stance);
        // Prefer the switch on this side of the shutter, even if the other is closer.
        int otherSide=d->remote && !direct && (d->control[0]-d->gate[0])*nx+(d->control[2]-d->gate[2])*nz>0.1f;
        float score=(otherSide?8:0)+dist2d(p,stance)+fabsf(z*dx-x*dz)+along+(direct?0:4);
        if(score>=best)continue;
        best=score;chosen=k;routed=!direct;memcpy(b->doorNear,nearFloor,12);memcpy(b->doorFar,farFloor,12);
        memcpy(b->doorStance,stance,12);
    }
    if(chosen<0)return 0;
    b->doorReturning=b->doorRetry=0;b->doorRouted=routed;
    b->doorPathN=b->doorWp=0;
    b->doorAccess=0;
    MapDoor *selected=mapDoors+chosen;
    int vault=vault_gate(selected);
    // Only the north hall has access to the control-room door. A bot
    // inside either sealed space must call someone on the outside.
    int sealed=vault && (p[0]<27.9f || (p[0]<35.65f && p[1]<67 && p[2]>-12.08f));
    if(vault && !sealed && vault_stance(selected,p,b->doorStance,0))b->doorRouted=routed=0;
    if(!sealed && routed && mapDoors[chosen].remote){
        // Anchor the indoor search on this side of the gate. A moving
        // start otherwise shifts every sample in a narrow stair or aisle.
        const MapDoor *d=mapDoors+chosen;
        float a[3]={b->doorNear[0]+(b->doorNear[0]-d->gate[0])*.556f,b->doorNear[1],
                    b->doorNear[2]+(b->doorNear[2]-d->gate[2])*.556f},anchor[3];
        int anchored=door_floor(a,a[1],anchor) && door_walk(p,anchor);
        chosen=button_route(b,d,anchored?anchor:p,t);
        if(anchored && b->doorPathN && dist2d(p,anchor)>.32f && !door_walk(p,b->doorPath)){
            memmove(b->doorPath+3,b->doorPath,b->doorPathN*12);
            memcpy(b->doorPath,anchor,12);b->doorPathN++;
        }
    }
    if(mapDoors[chosen].remote)H->log("switch route: %s from %.1f %.1f %.1f to %.1f %.1f %.1f via %d entrance %d",
        (char*)b->player+OFF_PLAYER_NAME,p[0],p[1],p[2],b->doorStance[0],b->doorStance[1],b->doorStance[2],b->doorPathN,b->doorAccess);
    b->doorBackN=0;b->doorClearAt=0;b->doorStandby=b->doorHelper=0;b->doorWait=0;
    if(b->doorAccess){
        memcpy(b->doorBack,p,12);
        memcpy(b->doorBack+3,b->doorPath,b->doorPathN*12);
        b->doorBackN=1+b->doorPathN;
        memcpy(b->doorBack+3*b->doorBackN++,b->accessOut,12);
        memcpy(b->doorBack+3*b->doorBackN++,b->accessIn,12);
    }
    b->doorId=chosen+1;b->doorUntil=t+(routed?16000:8500);b->doorPressed=0;b->doorCheck=0;
    b->doorStable=0;
    if(vault && (sealed || (routed && !b->doorPathN))){
        b->doorStandby=1;b->doorWait=b->doorUntil=t+21000;
    }
    // Both sides or a shared switch on two leaves must not issue competing pulses.
    for(int k=0;k<mapDoorCount;k++) {
        if ((dist2d(mapDoors[k].gate,mapDoors[chosen].gate)<0.35f && fabsf(mapDoors[k].gate[1]-mapDoors[chosen].gate[1])<1.6f) ||
            (dist2d(mapDoors[k].control,mapDoors[chosen].control)<0.25f && fabsf(mapDoors[k].control[1]-mapDoors[chosen].control[1])<0.5f))
            mapDoors[k].busyUntil=b->doorUntil;
    }
    return 1;
}

static int mapped_door_tick(Bot *b,void *soldier,const float *p,const float *aim,ULONGLONG t)
{
    if (!b->doorId) {
        if (t<b->doorCheck || !mapDoorCount) return 0;
        b->doorCheck=t+350+b->seed%100;
        if(!select_map_door(b,p,aim,t))return 0;
    }
    if(b->doorId<1 || b->doorId>mapDoorCount){b->doorId=0;return 0;}
    MapDoor *d=&mapDoors[b->doorId-1];
    // Swinging leaves and players can obstruct the full-width clearance
    // probes even when the centre is open. Confirm actual passage by side.
    if(!d->remote && !b->doorAccess && b->doorPressed && !vault_gate(d) &&
       fabsf(p[1]-b->doorFar[1])<.8f && dist2d(p,d->gate)<(b->doorRetry==2?4.f:2.5f)){
        float dx=b->doorFar[0]-b->doorNear[0],dz=b->doorFar[2]-b->doorNear[2];
        float along=(p[0]-d->gate[0])*dx+(p[2]-d->gate[2])*dz;
        if(along>.25f*hypotf(dx,dz) && dist2d(p,b->doorFar)<(b->doorRetry==2?3.f:1.65f)){
            if(b->doorRetry==2 && dist2d(p,b->doorFar)>1.4f){
                H->log("door index: %s passed double door at %.1f %.1f",(char*)b->player+OFF_PLAYER_NAME,p[0],p[2]);
                b->doorId=0;d->busyUntil=t;return 0;
            }
            memcpy(b->openingNear,p,12);memcpy(b->openingFar,b->doorFar,12);
            b->openingIn=1;b->openingUntil=t+2500;b->doorCross=1;b->doorId=0;
            d->busyUntil=t;
            H->log("door index: %s crossed threshold at %.1f %.1f",(char*)b->player+OFF_PLAYER_NAME,p[0],p[2]);
            return 0;
        }
    }
    // A closed double door may accept the normal breach interaction
    // even when the indexed control is obscured. Release the indexed
    // steering, keep watching the crossing and keep a real timeout.
    if(d->paired && !d->remote && !b->doorAccess && b->doorPressed &&
       b->doorRetry && t<b->doorUntil && t-b->doorPressed>(ULONGLONG)(d->hold*1000)+650 &&
       (b->doorRetry==2 || dist2d(p,d->gate)<.85f)){
        if(b->doorRetry!=2){
            memcpy(b->doorProbe,p,12);b->doorRetry=2;b->doorUntil=t+6000;
            b->npts=b->wp=0;b->planAt=0;nav_cancel_path((int)(b-g_bot));
            H->log("door index: %s trying local interaction at %.1f %.1f",(char*)b->player+OFF_PLAYER_NAME,d->gate[0],d->gate[2]);
        }
        d->busyUntil=t+500;
        if(!b->brStage && dist2d(p,d->gate)<1.7f)breach_start(b,p,b->doorFar,t);
        return 0;
    }
    // At the seam a second activation can close the leaf on the bot.
    // Hold the current side through the frame, with a bounded deadline.
    if(d->paired && !d->remote && !b->doorAccess && b->doorPressed &&
       t<b->doorUntil && t-b->doorPressed>(ULONGLONG)(d->hold*1000)+380 &&
       (b->doorRetry || t-b->doorPressed<(ULONGLONG)(d->hold*1000)+1650) &&
       dist2d(p,d->gate)<.85f && fabsf(p[1]-b->doorFar[1])<1.1f){
        float side=(p[0]-d->gate[0])*d->nz-(p[2]-d->gate[2])*d->nx;
        // Test both leaves for a body-width opening.
        side=side<0?-.94f:.94f;
        float exitPoint[]={b->doorFar[0]+side*d->nz,b->doorFar[1],b->doorFar[2]-side*d->nx};
        float threshold[]={d->gate[0]+side*d->nz,p[1],d->gate[2]-side*d->nx};
        if(!door_walk(threshold,exitPoint)){
            side=-side;
            threshold[0]=d->gate[0]+side*d->nz;threshold[2]=d->gate[2]-side*d->nx;
            exitPoint[0]=b->doorFar[0]+side*d->nz;exitPoint[2]=b->doorFar[2]-side*d->nx;
            if(!door_walk(threshold,exitPoint)){
                // The wings may still be swinging across both probes.
                // Move along the near face instead of pushing into the seam.
                float nearSign=(b->doorNear[0]-d->gate[0])*d->nx+(b->doorNear[2]-d->gate[2])*d->nz;
                float back=nearSign<0?-.44f:.44f;
                side=-side;
                float slip[]={d->gate[0]+side*d->nz+back*d->nx,p[1],d->gate[2]-side*d->nx+back*d->nz};
                if(door_walk(p,slip) && !nav_fixed_wall_blocks(p,slip)){
                    steer_towards(b,soldier,slip);b->buttons|=BTN_USE_RELEASE;
                    b->why="stepping clear of door swing";return 1;
                }
                memcpy(exitPoint,b->doorFar,12);memcpy(threshold,b->doorFar,12);
            }
        }
        if(dist2d(p,threshold)>.48f && door_walk(p,threshold))memcpy(exitPoint,threshold,12);
        if(!nav_fixed_wall_blocks(p,exitPoint)){
            b->buttons|=BTN_USE_RELEASE;b->progressAt=t;
            steer_towards(b,soldier,exitPoint);b->why="clearing double door";return 1;
        }
    }
    if(t>=b->doorUntil) {
        b->doorId=0;b->doorCheck=t+1500;b->npts=b->wp=0;b->planAt=0;
        d->busyUntil=t+3500;
        if(!d->remote && b->doorPressed){
            // A teammate can try the other side once. Repeated failures
            // call for a temporary route around this gate, never a permanent cut.
            if(d->failedAt && t-d->failedAt<24000){
                int i=(int)(b-g_bot);
                d->busyUntil=t+15000;d->failedAt=0;
                if(g_nav && !g_navBuilding){
                    nav_avoid_foot_point(g_nav,b->doorNear);
                    nav_avoid_foot_point(g_nav,b->doorFar);
                }
                b->fixedDetourUntil=t+12000;b->trailRetryAt=t+12000;
                b->route=b->lroute=-1;
                nav_cancel_path(i);resume_drop(i);
                H->log("door index: detouring around %.1f %.1f after two failed interactions",d->gate[0],d->gate[2]);
            }else d->failedAt=t;
        }
        if(d->remote)b->doorCheck=t+8000;
        if(!d->remote)H->log("door index: %s timeout %.1f %.1f from %.1f %.1f pressed %d",(char*)b->player+OFF_PLAYER_NAME,d->gate[0],d->gate[2],p[0],p[2],b->doorPressed!=0);
        if(d->remote)H->log("door index: linked gate %.1f %.1f timed out, pressed %d returning %d",d->gate[0],d->gate[2],b->doorPressed!=0,b->doorReturning);
        return 0;
    }
    if (d->busyUntil<t+500) {
        for(int k=0;k<mapDoorCount;k++) {
            if ((dist2d(mapDoors[k].gate,d->gate)<0.35f && fabsf(mapDoors[k].gate[1]-d->gate[1])<1.6f) ||
                (dist2d(mapDoors[k].control,d->control)<0.25f && fabsf(mapDoors[k].control[1]-d->control[1])<0.5f))
                mapDoors[k].busyUntil=t+1200;
        }
    }
    b->buttons|=BTN_USE_RELEASE;b->progressAt=t;memcpy(b->progressPos,p,12);
    if(t>=b->doorCheck) {
        b->doorCheck=t+160;
        int open=gate_clear(d,b->doorNear,b->doorFar) || open_leaf(d,b->doorNear,b->doorFar);
        // The original approach may be behind the moving leaf. Check the
        // remaining crossing from the actual feet before toggling again.
        if(!open && !d->remote && b->doorPressed && t-b->doorPressed>300 &&
           dist2d(p,b->doorNear)<1.6f && fabsf(p[1]-b->doorFar[1])<.65f &&
           !nav_fixed_wall_blocks(p,b->doorFar) && door_walk(p,b->doorFar)){
            memcpy(b->doorNear,p,12);open=1;
        }
        if(!open)b->doorStable=0;
        else if(vault_gate(d) && !b->doorReturning){
            if(!b->doorStable)b->doorStable=t;
            if(t-b->doorStable<550){b->fwd=b->strafe=0;return 1;}
        }
        if(open) {
            d->failedAt=0;
            b->doorClearAt=t;b->doorWait=0;b->doorStandby=0;
            if(b->doorHelper){b->brNext=t+3500;b->doorId=0;b->doorCheck=t+1500;b->planAt=0;return 0;}
            if(d->remote && !b->doorReturning) {
                b->doorAccess=0;b->doorReturning=1;b->doorUntil=t+18000;b->doorPathN=b->doorWp=0;
                memcpy(b->doorStance,b->doorNear,12);
                b->doorRouted=!door_walk(p,b->doorNear);
                if(b->doorRouted && b->doorBackN && b->doorPressed){
                    // Retrace the access doorway before returning to the shutter.
                    for(int j=b->doorBackN-1;j>=0;j--){
                        const float *q=b->doorBack+3*j;
                        if(dist2d(p,q)<.25f)continue;
                        memcpy(b->doorPath+3*b->doorPathN++,q,12);
                    }
                }else if(b->doorRouted)door_detour(b,d,p);
                H->log("door index: %s linked passage clear; returning from switch",(char*)b->player+OFF_PLAYER_NAME);
            }
            int through=b->doorReturning && dist2d(p,b->doorNear)<2.2f && foot_connector(p,b->doorFar);
            if (!b->doorReturning || through || dist2d(p,b->doorNear)<0.75f) {
            memcpy(b->openingNear,b->doorNear,12);memcpy(b->openingFar,b->doorFar,12);
            b->openingIn=through || dist2d(p,b->doorNear)<.38f || door_walk(p,b->doorFar);b->openingUntil=t+6500;b->doorCross=1;b->doorId=0;
            H->log("door index: %s passage clear at %.1f %.1f %.1f after %s",(char*)b->player+OFF_PLAYER_NAME,
                   d->gate[0],d->gate[1],d->gate[2],b->doorPressed?(d->remote?"linked button":"open prompt"):"external opening");
            return 0;
            }
        } else if(b->doorReturning && t-b->doorClearAt>1200) {
            b->doorUntil=t;return 1;
        }
    }
    if(b->doorStable && !b->doorReturning && vault_gate(d)){b->fwd=b->strafe=0;return 1;}
    if(b->doorStandby){
        b->why="waiting for teammate at door control";b->fwd=b->strafe=b->turn=0;
        if(dist2d(p,b->doorNear)>1 && door_walk(p,b->doorNear))steer_towards(b,soldier,b->doorNear);
        return 1;
    }
    if(b->doorAccess){
        if(b->doorAccess>mapDoorCount){b->doorUntil=t;return 1;}
        MapDoor *entry=mapDoors+b->doorAccess-1;
        if(door_walk(b->accessOut,b->accessIn) && (dist2d(p,b->accessOut)<1 || dist2d(b->doorStance,b->accessIn)<.1f)){
            b->doorPressed=0;b->doorRetry=0;
            if(dist2d(p,b->accessOut)<1 && door_walk(p,b->accessIn)){
                b->doorPathN=b->doorWp=0;b->doorRouted=0;
                memcpy(b->doorStance,b->accessIn,12);
            }
            if(dist2d(p,b->accessIn)<.55f && fabsf(p[1]-b->accessIn[1])<.6f){
                b->doorAccess=0;b->doorUntil=t+13500;
                if(!door_detour(b,d,p)){b->doorUntil=t;return 1;}
            }else{steer_towards(b,soldier,b->doorWp<b->doorPathN?b->doorPath+3*b->doorWp:b->doorStance);return 1;}
        }else d=entry;
    }
    b->why=d->remote?"walking to door button":"lining up at door";
    b->fwd=b->strafe=b->turn=0;
    if(b->doorReturning)b->why="returning to open door";
    int panel=vault_gate(d) && !b->doorReturning;
    if(!d->remote && (!b->doorRetry || (d->paired && b->doorRetry==1)) && !b->doorPressed && dist2d(p,b->doorStance)<.6f &&
       dist2d(p,d->control)<d->radius-.2f && dist2d(p,d->gate)>1.1f && door_visible(d,p))
        memcpy(b->doorStance,p,12);
    if(panel && !b->doorPressed && dist2d(p,b->doorStance)<.55f && door_visible(d,p) && dist2d(p,d->control)<1.72f)
        memcpy(b->doorStance,p,12);
    if((b->doorReturning || !b->doorPressed) && (dist2d(p,b->doorStance)>0.32f || fabsf(p[1]-b->doorStance[1])>.55f)) {
        const float *goal=b->doorStance;
        if(b->doorRouted) {
            if(!g_nav || g_navBuilding){b->doorUntil=t;return 1;}
            if(!b->doorPathN) {
                int owner=(int)(b-g_bot);
                nav_set_path_owner(owner);
                b->doorPathN=nav_find_path(g_nav,ray_cast,p[0],p[1],p[2],goal[0],goal[1],goal[2],b->doorPath,16);
                int deferred=nav_last_deferred();
                nav_set_path_owner(-1);
                if(b->doorPathN<=0 || !door_walk(b->doorPath+3*(b->doorPathN-1),goal)){
                    b->doorPathN=0;
                    if(deferred)return 1;
                    if(d->remote && !b->doorReturning){
                        b->doorStandby=1;b->doorWait=b->doorUntil=t+5500;
                    }else b->doorUntil=t;
                    return 1;
                }
            }
            while(b->doorWp<b->doorPathN && dist2d(p,b->doorPath+3*b->doorWp)<0.38f &&
                  fabsf(p[1]-b->doorPath[3*b->doorWp+1])<0.8f) b->doorWp++;
            // A teammate may have pushed us past a narrow corner. Only skip
            // to another point on the same landing with a clear walk.
            if(b->doorWp<b->doorPathN && t>=b->doorLookAt){
                b->doorLookAt=t+260;
                int last=b->doorPathN-1;
                if(last>b->doorWp+3)last=b->doorWp+3;
                for(int j=last;j>b->doorWp;j--){
                    const float *next=b->doorPath+3*j;
                    if(fabsf(p[1]-next[1])<.55f && door_walk(p,next)){
                        b->doorWp=j;break;
                    }
                }
            }
            if(b->doorWp<b->doorPathN) goal=b->doorPath+3*b->doorWp;
        }
        steer_towards(b,soldier,goal);return 1;
    }
    if(b->doorReturning)return 1;
    float dx=d->control[0]-p[0],dz=d->control[2]-p[2];
    // Keep the first press centred. A failed seam interaction gets a
    // second line of sight from one leaf instead of the same position.
    if(d->paired && !d->remote && b->doorRetry){
        float side=((p[0]-d->gate[0])*d->nz-(p[2]-d->gate[2])*d->nx)<0?-.42f:.42f;
        dx+=side*d->nz;dz-=side*d->nx;
    }
    float dy=d->control[1]-(p[1]+1.15f),want=atan2f(dx,dz);
    if(dx*dx+dz*dz+dy*dy>d->radius*d->radius) {
        if(!control_stance(d,p,b->doorStance))b->doorUntil=t;
        b->doorPathN=b->doorWp=0;
        return 1;
    }
    b->turn=turn_input(soldier_yaw(soldier),want,3);
    float pitch=view_elevation(soldier);
    float targetPitch=atan2f(d->control[1]-p[1]-1.55f,fmaxf(0.4f,hypotf(dx,dz)));
    if(isfinite(pitch))b->pitch=fmaxf(-1,fminf(1,g_pvUp*(targetPitch-pitch)*3));
    // Step through after the interaction finishes. Do not turn back to
    // toggle the door while standing in its threshold.
    if(!d->remote && !panel && !b->doorAccess && b->doorPressed &&
       t-b->doorPressed>(ULONGLONG)(d->hold*1000)+320 &&
       t-b->doorPressed<(ULONGLONG)(d->hold*1000)+1700 &&
       dist2d(p,d->gate)<2.25f && fabsf(p[1]-b->doorFar[1])<(d->paired?1.25f:.85f) &&
       !nav_fixed_wall_blocks(p,b->doorFar)){
        const float *through=b->doorFar;
        float leaf[3];
        if(d->paired && dist2d(p,d->gate)<1.65f){
            float lateral=(p[0]-d->gate[0])*d->nz-(p[2]-d->gate[2])*d->nx;
            float side=lateral<0?-.94f:.94f;
            leaf[0]=b->doorFar[0]+side*d->nz;leaf[1]=b->doorFar[1];leaf[2]=b->doorFar[2]-side*d->nx;
            if(door_walk(p,leaf))through=leaf;
        }
        steer_towards(b,soldier,through);b->why="stepping through opened door";return 1;
    }
    // Retry once only while the passage is still physically closed.
    if(b->doorPressed && !b->doorRetry && t-b->doorPressed>(ULONGLONG)(d->hold*1000)+(panel?3400:d->remote?7500:1750)
       && !gate_clear(d,b->doorNear,b->doorFar)){
        if(!d->remote && !panel && !b->doorAccess){
            for(int k=0;k<2;k++){
                float side=((k+b->seed)&1)?.46f:-.46f;
                float offset[]={p[0]+side*d->nz,p[1],p[2]-side*d->nx},v[3];
                if(d->paired){
                    // Clear the swing arc before operating the other leaf.
                    float dir=(b->doorNear[0]-d->gate[0])*d->nx+(b->doorNear[2]-d->gate[2])*d->nz;
                    float back=dir<0?-1.16f:1.16f;
                    float current=(p[0]-d->gate[0])*d->nz-(p[2]-d->gate[2])*d->nx;
                    side=(current<0?.49f:-.49f)*(k?-1:1);
                    offset[0]=d->gate[0]+back*d->nx+side*d->nz;
                    offset[2]=d->gate[2]+back*d->nz-side*d->nx;
                }
                if(door_floor(offset,p[1],v) && fabsf(v[1]-p[1])<(d->paired?.65f:.35f) &&
                   dist2d(v,d->control)<d->radius-.1f && door_walk(p,v) && door_visible(d,v)){
                    memcpy(b->doorStance,v,12);b->doorRetry=1;b->doorPressed=0;
                    b->doorUntil=t+(d->paired?4200:2500);return 1;
                }
            }
        }
        if(panel){vault_stance(d,p,b->doorStance,1);b->doorPathN=b->doorRouted=0;}
        b->doorRetry=1;b->doorPressed=0;
    }
    if(!b->doorPressed && (fabsf(wrap_pi(want-soldier_yaw(soldier)))>0.30f ||
        (d->remote && isfinite(pitch) && fabsf(targetPitch-pitch)>0.38f)))return 1;
    if(!b->doorPressed) {
        if(panel && !vault_blocked(d))return 1;
        float eye[3]={p[0],p[1]+1.15f,p[2]}, hit[3];
        float pressPoint[]={p[0]+dx,d->control[1],p[2]+dz};
        if (ray_cast(eye,pressPoint,hit,NULL) && dist2d(hit,pressPoint)>0.30f) {
            b->doorUntil=t;return 1;
        }
        H->log("door index: %s operating %s at %.1f %.1f %.1f for passage %.1f %.1f %.1f",
               (char*)b->player+OFF_PLAYER_NAME,d->remote?"wired button":"open prompt",
               d->control[0],d->control[1],d->control[2],d->gate[0],d->gate[1],d->gate[2]);
        b->doorPressed=t;b->doorUntil=t+(ULONGLONG)(d->hold*1000)+(b->doorAccess?15000:d->remote?12000:3200);}
    if(t-b->doorPressed<(panel?65:(ULONGLONG)(d->hold*1000)+180)) {
        b->buttons&=~BTN_USE_RELEASE;b->buttons|=BTN_INTERACT;
    }
    b->why=d->remote?"using door button":"using door open prompt";
    return 1;
}
