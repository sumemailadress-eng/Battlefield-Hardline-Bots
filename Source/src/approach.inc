// Main-thread foot planning. The current planning context is copied into
// queued searches. Cached paths and live A* consult the same team memory.
typedef struct {
    unsigned serial;
    int owner,team,side;
    float x,z,ux,uz,len,width;
    double at;
} Approach;
static Approach currentApproach;
typedef struct {
    unsigned serial;
    int x,z;
    float y;
    int owner[2];
    double until[2],danger;
} Lane;
static Lane lanes[2][4096];

static Lane *lane_cell(int team,unsigned serial,float x,float y,float z,int write)
{
    int ix=(int)floorf(x*.125f),iz=(int)floorf(z*.125f);
    unsigned h=((unsigned)ix*73856093u ^ (unsigned)iz*19349663u)&4095u;
    Lane *cell=&lanes[team-1][h];
    if(cell->serial!=serial || cell->x!=ix || cell->z!=iz || fabsf(cell->y-y)>1.8f){
        if(!write)return NULL;
        *cell=(Lane){.serial=serial,.x=ix,.z=iz,.y=y,.owner={-1,-1}};
    }
    return cell;
}

void nav_note_loss(const NavGrid *g,int team,const float *p)
{
    if(!g || team<1 || team>2 || !p || !isfinite(p[0]+p[1]+p[2]))return;
    Lane *c=lane_cell(team,g->serial,p[0],p[1],p[2],1);
    double t=now_ms();
    c->danger=t+(c->danger>t?30000:14000);
}

void nav_begin_approach(const NavGrid *g,int owner,int team,int side,const float *a,const float *b)
{
    currentApproach=(Approach){0};
    if(!g || team<1 || team>2 || !isfinite(a[0]+a[2]+b[0]+b[2]))return;
    float dx=b[0]-a[0],dz=b[2]-a[2],len=sqrtf(dx*dx+dz*dz);
    if(len<24)return;
    currentApproach=(Approach){g->serial,owner,team,side,a[0],a[2],dx/len,dz/len,len,
                               fminf(26,len*.16f),now_ms()};
}

void nav_end_approach(void){currentApproach=(Approach){0};}
int nav_approach_side(void){return currentApproach.side;}

// Record actual accepted plans, including recorded foot routes. Two other
// owners in a corridor are enough to favour a different route. A single
// teammate is useful cover and doesn't incur a penalty.
void nav_commit_approach(const float *path,int count)
{
    const Approach *a=&currentApproach;
    if(!a->team)return;
    float along=0;
    for(int i=1;i<count && along<125;i++){
        const float *p=path+3*(i-1),*q=p+3;
        float dx=q[0]-p[0],dz=q[2]-p[2],len=sqrtf(dx*dx+dz*dz);
        if(!isfinite(len) || len<.01f)continue;
        for(float m=0;m<len && along+m<125;m+=4){
            float u=m/len;
            Lane *c=lane_cell(a->team,a->serial,p[0]+u*dx,p[1]+u*(q[1]-p[1]),p[2]+u*dz,1);
            int k=c->owner[0]==a->owner?0:c->owner[1]==a->owner?1:c->until[0]<=c->until[1]?0:1;
            c->owner[k]=a->owner;c->until[k]=a->at+11000;
        }
        along+=len;
    }
}

// Costs are soft. Keep spawn exits and the actual objective unrestricted.
// Height checks separate an overpass or upper landing from the floor below.
static float approach_cost(const Approach *a,const float *p)
{
    float dx=p[0]-a->x,dz=p[2]-a->z,along=dx*a->ux+dz*a->uz;
    if(along<6 || along>a->len-7)return 0;
    float cost=0;
    const Lane *c=lane_cell(a->team,a->serial,p[0],p[1],p[2],0);
    if(c){
        if(c->danger>a->at)cost+=c->danger-a->at>14000?1.7f:.88f;
        if(c->until[0]>a->at && c->until[1]>a->at &&
           c->owner[0]!=a->owner && c->owner[1]!=a->owner)cost+=a->side?.86f:.24f;
    }
    if(a->side){
        float cross=(dz*a->ux-dx*a->uz)*a->side;
        float width=fminf(a->width,fminf(along,a->len-along)*.45f);
        if(cross<width)cost+=cross<0?.57f:.47f*(1-cross/width);
    }
    return cost;
}

// Bound the number of samples even for long recorded trails. Include
// interiors of long segments so two routes sharing a street pay the same.
float nav_route_pressure(const float pts[][3],int from,int to)
{
    const Approach *a=&currentApproach;
    if(!a->team || from==to)return 0;
    int n=abs(to-from),dir=to>from?1:-1;
    float cost=0;
    for(int j=0;j<7;j++){
        float at=(j+.5f)*n/7.f;
        int k=(int)at;
        const float *p=pts[from+k*dir],*q=pts[from+(k+1)*dir];
        float v[3];
        for(int m=0;m<3;m++)v[m]=p[m]+(at-k)*(q[m]-p[m]);
        cost+=approach_cost(a,v);
    }
    return fminf(52.f,cost*(fminf(a->len,135.f)/7.f));
}
