// Motion helpers shared by infantry, passengers and mounted weapons.
#pragma once
#include <math.h>

// Reject bad samples after a deploy, seat change or physics correction.
static void lead_runner(float *aim,const float *velocity,float flight,float latency)
{
    if(!isfinite(flight) || flight<0 || flight>.8f)return;
    float x=velocity[0],y=velocity[1],z=velocity[2];
    if(!isfinite(x) || !isfinite(z) || x*x+z*z>16.f*16.f)return;
    aim[0]+=x*(flight+latency);
    aim[2]+=z*(flight+latency);
    // Elevation changes on stairs matter. Limit extrapolation near a jump apex.
    if(isfinite(y) && fabsf(y)<12.f)
        aim[1]+=fmaxf(-.65f,fminf(.65f,y*flight));
}

static void track_vehicle(float *vel,const float *prev,const float *now,float dt)
{
    float x=now[0]-prev[0],y=now[1]-prev[1],z=now[2]-prev[2];
    float d2=x*x+y*y+z*z;
    if(dt<=0 || dt>=1 || !isfinite(d2) || d2>10000.f*dt*dt){
        vel[0]=vel[1]=vel[2]=0;
        return;
    }
    for(int a=0;a<3;a++)vel[a]=.5f*(vel[a]+(now[a]-prev[a])/dt);
}

// Take shorter controlled bursts at range, especially while strafing.
static float burst_scale(float range,float strafe)
{
    float distance=fminf(1.f,fmaxf(0.f,(range-25.f)/50.f));
    float lateral=fminf(1.f,fabsf(strafe));
    return 1.f-distance*(.5f+.12f*lateral);
}

// Keep intermediate landings when the route climbs then descends or vice versa.
static int same_grade(const float *pos,const float *points,int count)
{
    float low=pos[1],high=low;
    for(int j=0;j<count;j++){
        float y=points[3*j+1];
        if(!isfinite(y))return 0;
        low=fminf(low,y);high=fmaxf(high,y);
    }
    return high-low<=1.2f;
}
