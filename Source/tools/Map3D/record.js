'use strict';
const fs=require('node:fs'),path=require('node:path'),net=require('node:net'),zlib=require('node:zlib');
function packet(id,words){
    const fields=words.map(w=>Buffer.from(w,'utf8'));
    const size=fields.reduce((sum,b)=>sum+5+b.length,12),buf=Buffer.alloc(size);
    buf.writeUInt32LE(id>>>0);buf.writeUInt32LE(size,4);buf.writeUInt32LE(fields.length,8);
    let p=12;for(const b of fields){buf.writeUInt32LE(b.length,p);b.copy(buf,p+4);p+=b.length+5;}return buf;
}

function readSettings(file){
    const text=fs.readFileSync(file,'utf8');
    const get=key=>text.match(new RegExp('^\\s*@?set\\s+"?'+key+'=([^\\r\\n]+)','im'))?.[1].trim().replace(/"$/,'');
    const game=Number(get('GAMEPORT')),admin=Number(get('REMOTEADMINPORT')),password=get('ADMINPASSWORD');
    if(!Number.isInteger(game)||game<1||game>65535||!Number.isInteger(admin)||admin<1||admin>65535||!password)throw Error('Incomplete server settings');
    return {game,admin,password};
}
function announce(cfg,team,message,onDelivered){
    const sock=net.createConnection(cfg.admin,'127.0.0.1');let pending=Buffer.alloc(0),id=1;
    sock.setTimeout(2500,()=>sock.destroy());
    sock.on('error',()=>sock.destroy());
    sock.on('connect',()=>sock.write(packet(id,['login.plainText',cfg.password])));
    sock.on('data',part=>{
        pending=Buffer.concat([pending,part]);
        if(pending.length<12)return;
        const size=pending.readUInt32LE(4);
        if(size<19 || size>65536){sock.destroy();return;}
        if(pending.length<size)return;
        if((pending.readUInt32LE(0)&0x3fffffff)!==id || pending.readUInt32LE(12)!==2 || pending.toString('ascii',16,18)!=='OK'){sock.destroy();return;}
        if(id===2){sock.end();if(onDelivered)onDelivered();return;}
        pending=Buffer.alloc(0);sock.write(packet(++id,team ? ['admin.say',message,'team',String(team)] : ['admin.say',message,'all']));
    });
}
// Consume confirmed game events for this instance. Only a current bot can address another bot.
function watchKills(cfg,onKill){
    const socket=net.createConnection(cfg.admin,'127.0.0.1');
    let bytes=Buffer.alloc(0),ready=false;
    socket.on('error',()=>socket.destroy());
    socket.setTimeout(10000,()=>{if(!ready)socket.destroy();});
    socket.on('connect',()=>socket.write(packet(1,['login.plainText',cfg.password])));
    socket.on('data',data=>{
        bytes=Buffer.concat([bytes,data]);
        while(bytes.length>=12){
            const size=bytes.readUInt32LE(4),seq=bytes.readUInt32LE(0),count=bytes.readUInt32LE(8);
            if(size<12 || size>65536 || count>256){socket.destroy();return;}
            if(bytes.length<size)return;
            const words=[];let at=12;
            for(let i=0;i<count;i++){
                if(at+5>size){socket.destroy();return;}
                const len=bytes.readUInt32LE(at);at+=4;
                if(at+len>=size || bytes[at+len]!==0){socket.destroy();return;}
                words.push(bytes.toString('utf8',at,at+len));at+=len+1;
            }
            bytes=bytes.subarray(size);
            if(seq&0x40000000){
                if(words[0]!=='OK'){socket.destroy();return;}
                if((seq&0x3fffffff)===1)socket.write(packet(2,['admin.eventsEnabled','true']));
                else if((seq&0x3fffffff)===2){ready=true;socket.setTimeout(0);}
            }else{
                socket.write(packet((seq&0x3fffffff)|0x40000000,['OK']));
                if(ready && words[0]==='player.onKill')onKill(words[1],words[2]);
            }
        }
    });
    return socket;
}
const filePattern=/^(\d+-\d+-\d+)_([a-z0-9_]+)_(\d+)\.gz$/i;
function clips(dir){
    if(!fs.existsSync(dir))return [];
    return fs.readdirSync(dir).filter(n=>filePattern.test(n)).map(name=>{
        const [,session,map]=name.match(filePattern),stat=fs.statSync(path.join(dir,name));
        return {name,session,map,at:stat.mtimeMs,bytes:stat.size};
    }).sort((a,b)=>b.at-a.at);
}
function frames(dir,name){
    if(!filePattern.test(name)||path.basename(name)!==name)throw Error('Invalid replay name');
    const raw=fs.readFileSync(path.join(dir,name));
    // The active minute can be read while its last gzip member is being appended.
    return zlib.gunzipSync(raw,{finishFlush:zlib.constants.Z_SYNC_FLUSH}).toString().split('\n').slice(0,-1).map(JSON.parse);
}
function run(root,bat){
    const cfg=readSettings(bat),dir=path.join(root,'Thugbot_report','replays');
    const lock=net.createServer(s=>s.end());
    lock.on('error',e=>{if(e.code!=='EADDRINUSE')throw e;});
    lock.listen('\\\\.\\pipe\\Thugbot-recorder-'+cfg.game,()=>{
        fs.mkdirSync(dir,{recursive:true});let seen='',lastSeen=Date.now(),lastFile='',radio=[0,0],round='';
        let listener=null,listenAfter=0,banterAfter=0,phrase=0,roster=new Map();
        const lines=['Good duel, %s.','See you at the next flag, %s.','Close one, %s. Rematch?','Your move, %s.'];
        setInterval(()=>{
            try{
                fs.writeFileSync(path.join(root,'Thugbot_live.watch'),'');
                const file=path.join(root,'Thugbot_live.'+cfg.game+'.json');
                if(fs.existsSync(file)&&Date.now()-fs.statSync(file).mtimeMs<4500){
                    const s=JSON.parse(fs.readFileSync(file,'utf8'));
                    if(!/^\d+-\d+-\d+$/.test(s.session)||!s.session.startsWith(cfg.game+'-')||!/^[a-z0-9_]+$/i.test(s.map)){if(Date.now()-lastSeen>120000)process.exit(0);return;}
                    lastSeen=Date.now();
                    if(seen===s.session+'/'+s.tick)return;
                    if(round!==s.session){radio=[0,0];round=s.session;}
                    roster=new Map((s.banterRoster||[]).map(([team,name])=>[name,team]));
                    delete s.banterRoster;
                    if(!roster.size && listener)listener.destroy();
                    if(roster.size && !listener && Date.now()>listenAfter){
                        listener=watchKills(cfg,(killer,victim)=>{
                            const team=roster.get(killer);
                            if(Date.now()-lastSeen>4000 || Date.now()<banterAfter || !team || roster.get(victim)!==3-team)return;
                            banterAfter=Date.now()+65000;
                            announce(cfg,0,'[Bot] '+killer+': '+lines[phrase++%lines.length].replace('%s',()=>victim));
                        });
                        listener.once('close',()=>{listener=null;listenAfter=Date.now()+5000;});
                    }
                    const name=s.session+'_'+s.map+'_'+Math.floor(s.tick/60000)+'.gz';
                    if(name!==lastFile){
                        let bytes=0;
                        for(const clip of clips(dir).filter(c=>c.session.startsWith(cfg.game+'-'))){
                            bytes+=clip.bytes;
                            if(bytes>512*1024*1024 && clip.name!==name)fs.unlinkSync(path.join(dir,clip.name));
                        }
                        lastFile=name;
                    }
                    fs.appendFileSync(path.join(dir,name),zlib.gzipSync(JSON.stringify(s)+'\n',{level:1}));
                    seen=s.session+'/'+s.tick;
                    for(const [i,r] of (s.radio||[]).entries()){
                        if(r.at>radio[i] && r.text && s.tick-r.at<4000)announce(cfg,i+1,r.text);
                        radio[i]=r.at;
                    }
                }
            }catch(e){if(e.code!=='ENOENT' && !(e instanceof SyntaxError))console.error(e.message);}
            if(Date.now()-lastSeen>120000)process.exit(0);
        },950);
    });
}
if(require.main===module)run(process.cwd(),process.argv[2]);
module.exports={clips,frames,announce,readSettings,watchKills};
