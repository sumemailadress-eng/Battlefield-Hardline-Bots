const cellSize = 8;
const key = (x,z) => Math.floor(x/cellSize)+','+Math.floor(z/cellSize);
const distance = (a,b) => Math.hypot(a[0]-b[0],a[2]-b[2]);
const median = values => {
    const sorted = [...values].sort((a,b)=>a-b);
    const mid = Math.floor(sorted.length/2);
    return (sorted[mid]+sorted[(sorted.length-1)>>1])/2;
};

// Match an earlier segment of the same pass to the route on the same floor.
// This keeps a road running underneath a bridge from voting on its deck.
function matchesApproach(track, segment, points, index, direction) {
    const anchors=[];
    let along=0;
    for(let k=index-direction;k>=0 && k<points.length;k-=direction){
        along+=distance(points[k],points[k+direction]);
        if(along>38)break;
        if(along>=7)anchors.push(points[k]);
    }
    let travel=0;
    for(let j=segment;j>0 && travel<44;j--){
        const a=track[j-1],b=track[j],len=distance(a,b);
        if(len>18)break;
        travel+=len;
        if(len<0.1)continue;
        for(const p of anchors){
            const u=Math.min(1,Math.max(0,((p[0]-a[0])*(b[0]-a[0])+(p[2]-a[2])*(b[2]-a[2]))/(len*len)));
            if(Math.hypot(a[0]+u*(b[0]-a[0])-p[0],a[2]+u*(b[2]-a[2])-p[2])<=3 &&
               Math.abs(a[1]+u*(b[1]-a[1])-p[1])<=1.6)return true;
        }
    }
    return false;
}

export function checkRouteHeights(routes,drives) {
    const cells=new Map(),points=[];
    routes.forEach((route,ri)=>{
        if(route.type!=='veh'||route.fb)return;
        route.pts.forEach((p,pi)=>{
            const id=key(p[0],p[2]), entry={ri,pi,p,votes:[new Map(),new Map()],onLevel:new Set()};
            if(!cells.has(id))cells.set(id,[]);
            cells.get(id).push(entry);points.push(entry);
        });
    });
    for(const drive of drives){
        if(!drive.bot || !drive.ground)continue;
        for(let j=1;j<drive.pts.length;j++){
            const a=drive.pts[j-1],b=drive.pts[j],dx=b[0]-a[0],dz=b[2]-a[2],len=Math.hypot(dx,dz);
            if(len<0.5 || len>18 || Math.abs(b[1]-a[1])>len*0.6+0.4)continue;
            const minX=Math.floor((Math.min(a[0],b[0])-3)/cellSize),maxX=Math.floor((Math.max(a[0],b[0])+3)/cellSize);
            const minZ=Math.floor((Math.min(a[2],b[2])-3)/cellSize),maxZ=Math.floor((Math.max(a[2],b[2])+3)/cellSize);
            for(let x=minX;x<=maxX;x++)for(let z=minZ;z<=maxZ;z++)for(const entry of cells.get(x+','+z)||[]){
                const {p,ri,pi}=entry,route=routes[ri].pts;
                const u=Math.min(1,Math.max(0,((p[0]-a[0])*dx+(p[2]-a[2])*dz)/(len*len)));
                const gap=Math.hypot(a[0]+u*dx-p[0],a[2]+u*dz-p[2]);
                if(gap>2.8)continue;
                const height=a[1]+u*(b[1]-a[1]);
                for(const dir of [1,-1]){
                    const prev=route[pi-dir];if(!prev)continue;
                    if(dx*(p[0]-prev[0])+dz*(p[2]-prev[2])<0.72*len*Math.max(0.1,distance(p,prev)))continue;
                    if(Math.abs(height-p[1])<1.5){entry.onLevel.add(drive.bot);continue;}
                    const votes=entry.votes[dir===1?0:1];
                    if((votes.get(drive.bot)?.gap??Infinity)<=gap ||
                       !matchesApproach(drive.pts,j-1,route,pi,dir))continue;
                    votes.set(drive.bot,{gap,height});
                }
            }
        }
    }
    const result=[];
    for(const entry of points){
        if(entry.onLevel.size)continue;
        const sides=entry.votes.slice().sort((a,b)=>b.size-a.size);
        if(sides[0].size<3)continue;
        const heights=[...sides[0].values()].map(v=>v.height),y=median(heights);
        if(Math.abs(y-entry.p[1])<2.5 || sides.some(s=>[...s.values()].some(v=>Math.abs(v.height-y)>1.3)))continue;
        result.push({ri:entry.ri,pi:entry.pi,recorded:entry.p[1],driven:Math.round(y*10)/10,drivers:heights.length});
    }
    return result.sort((a,b)=>Math.abs(b.recorded-b.driven)-Math.abs(a.recorded-a.driven));
}

if(typeof WorkerGlobalScope!=='undefined' && self instanceof WorkerGlobalScope){
    self.onmessage=({data})=>self.postMessage(checkRouteHeights(data.routes,data.drives));
}
