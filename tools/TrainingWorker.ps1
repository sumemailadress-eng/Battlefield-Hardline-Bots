param([string]$Mod,[string]$Server,[string]$Run,[int]$Slot,[string]$Map,[string]$Mode,[int]$Bots,[int]$Seconds,[int]$Rep,[string]$Phase)
$ErrorActionPreference='Stop'
$round=$Map+'_'+$Mode
if($round -notmatch '^[a-z0-9_]+$' -or $Phase -notin 'Baseline','Train','Validate'){throw 'Invalid session'}
$slotName=''
if($Slot -lt 1 -or $Slot -gt 27){throw 'Invalid slot'}
$homeDir=Split-Path $Run
$work="$homeDir\Worker$Slot"
$case="$Run\$round"
$out="$case\$Phase-$Rep"
$stop="$Run\STOP"
$exe="$work\bfh_server_Final.exe"
$process=$null
$mutex=New-Object Threading.Mutex($false,"Local\ThugbotTraining$Slot")
function Ensure([string]$path){[void][IO.Directory]::CreateDirectory($path)}
function Save-Text($path,$text){
 # Readers briefly lock files on Windows. Coalesce updates instead of ending a match.
 for($attempt=0;$attempt -lt 5;$attempt++){
  try{
   [IO.File]::WriteAllText("$path.tmp",$text)
   if([IO.File]::Exists($path)){[IO.File]::Replace("$path.tmp",$path,[NullString]::Value)}else{[IO.File]::Move("$path.tmp",$path)}
   return
  }catch [IO.IOException]{Start-Sleep -Milliseconds 25}
 }
}
function Status($state){Save-Text "$Run\Slot$Slot.txt" "$round   $Phase $Rep   $state"}
function Check-Running {
 if(Test-Path $stop){throw 'Cancelled'}
 if($process -and $process.HasExited){throw 'Training server exited'}
}
function Clear-Files($path){
 if(!(Test-Path -LiteralPath $path)){return}
 $folder=Get-Item -LiteralPath $path
 if(!$folder.FullName.StartsWith("$work\",[StringComparison]::OrdinalIgnoreCase) -or ($folder.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Unexpected training directory'}
 Get-ChildItem -LiteralPath $path -File|ForEach-Object {Remove-Item -LiteralPath $_.FullName -Force}
}
function Distance($a,$b){$dx=$a[0]-$b[0];$dy=$a[1]-$b[1];$dz=$a[2]-$b[2];return [Math]::Sqrt($dx*$dx+$dy*$dy+$dz*$dz)}
function Scores($fields,$info){
 if($fields[0] -ne 'OK' -or $fields[1] -ne '10'){throw 'Unknown roster'}
 $kind=if($Mode -eq 'Hostage0'){'rescue'}else{'heist'}
 $file="$work\Thugbot_$kind.$port"
 $team='2'
 if($kind -eq 'rescue'){
  if(Test-Path "$file.watch"){$team=([IO.File]::ReadAllText("$file.watch")).Trim()}
  if($info[8] -eq '2'){Save-Text "$file.round" "$round $($info[9]) $($info[10])"}
 }
 $lines=for($j=13;$j+9 -lt $fields.Count;$j+=10){
  if($fields[$j+1] -or $fields[$j+8] -ne '65535'){throw 'Non-bot player detected'}
  if($fields[$j+2] -eq $team){"$($fields[$j+6]) $($fields[$j+4])"+[char]9+$fields[$j]}
 }
 if($lines -and $Mode -in 'Hostage0','Heist0'){Save-Text "$file.scores" (($lines -join [Environment]::NewLine)+[Environment]::NewLine)}
}
$owned=$false
try{
 try{$owned=$mutex.WaitOne(0)}catch [Threading.AbandonedMutexException]{$owned=$true}
 if(!$owned){throw 'Slot busy'}
 Ensure $out
 if(Test-Path "$out\replay.jsonl"){Move-Item -LiteralPath "$out\replay.jsonl" -Destination "$out\replay-$(Get-Date -Format HHmmssfff).partial"}
 Status 'Preparing'
 Check-Running
 $stock=Get-Content -LiteralPath "$Server\!StartServer$slotName.bat"
 $vars=@{}
 foreach($line in $stock){if($line -match '^\s*set (\w+)=(.*)$'){$vars[$Matches[1]]=$Matches[2].Trim()}}
 $port=25300+$Slot;$admin=47700+$Slot
 $vars.GAMEPORT="$port";$vars.REMOTEADMINPORT="$admin" 
 $cmd=($stock|Where-Object {$_ -match '^\s*start\s+bfh_server_Final\.exe\s+'}|Select-Object -First 1) -replace '^\s*start\s+bfh_server_Final\.exe\s+',''
 # Training runs locally without a backend login. Keep normal server slots free.
 $cmd=$cmd -replace '(?i)\s+-(Login|Password)\s+("[^"]*"|\S+)',''
 if(!$cmd -or !$port -or !$admin -or !$vars.ADMINPASSWORD){throw 'Missing server settings'}
 if((Get-Process bfh_server_Final -ErrorAction SilentlyContinue|Where-Object {$_.Path -eq $exe}) -or
  ([Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners().Port -contains $admin) -or
  ([Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveUdpListeners().Port -contains $port)){throw 'Slot already in use'}
 Ensure $work
 if((Get-Item $work).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Invalid worker root'}
 if(!(Test-Path "$work\Data")){New-Item -ItemType Junction -Path "$work\Data" -Target "$Server\Data"|Out-Null}
 if((Get-Item "$work\Data").Target -notcontains "$Server\Data"){throw 'Data link does not match this server'}
 foreach($item in 'bfh_server_Final.exe','Engine.BuildInfo_Win64_final_Server.dll','GBClient.dll','dinput8.dll','Info_Win64_final.BuildSettings','providerid.dat','serverid.dat','ServerOptions.cfg','xinput9_1_0_orig.dll','Thugbot.ini'){
  if(Test-Path "$Server\$item"){Copy-Item -LiteralPath "$Server\$item" $work -Force}
 }
 Copy-Item "$Mod\out\ThugbotCore.dll","$Mod\out\xinput9_1_0.dll" $work -Force
 if(Test-Path "$Run\aim.enabled"){
  $ini=Get-Content "$work\Thugbot.ini" -Raw
  if($ini -match '(?im)^\s*AimLearn\s*='){$ini=$ini -replace '(?im)^\s*AimLearn\s*=.*$','AimLearn=1'}
  else{$ini=$ini -replace '(?im)^\[Thugbot\]',("[Thugbot]"+[Environment]::NewLine+"AimLearn=1")}
  Set-Content "$work\Thugbot.ini" $ini -Encoding ascii
 }
 foreach($item in 'Scripts','pb'){if(!(Test-Path "$work\$item")){Copy-Item "$Server\$item" $work -Recurse}}
 $inst="$work\Instance"
 Ensure "$inst\Admin"
 $live="$Server\Instance$slotName"
 foreach($item in 'serverid.dat','ServerOptions.cfg'){if(Test-Path "$live\$item"){Copy-Item "$live\$item" $inst -Force}}
 $vars.INSTANCEDIRECTORY=$inst;$vars.SERVERNAME="Thugbot Training $Slot"
 $vars.ADMINPASSWORD=[guid]::NewGuid().ToString('N')
 $cfg=Get-Content "$live\Admin\Startup.txt"|Where-Object {$_ -notmatch '^\s*(admin.password|vars.serverName|vars.gamePassword|vars.serverType|vars.bulletDamage)\b'}
 @('vars.serverType Unranked')+$cfg+@("admin.password $($vars.ADMINPASSWORD)",'vars.bulletDamage 100',('vars.gamePassword '+[guid]::NewGuid().ToString('N'))) |Set-Content "$inst\Admin\Startup.txt" -Encoding ascii
 "$Map $Mode 1"|Set-Content "$inst\Admin\MapList.txt" -Encoding ascii
 foreach($key in $vars.Keys){$cmd=$cmd.Replace("%$key%",$vars[$key])}
 if($cmd -match '%\w+%' -or !$cmd.Contains($inst)){throw 'Unknown stock launch format'}
 $cmd+=" -PseudoPlayer.SpawnCount $Bots -PseudoPlayer.SetOnlineId true -PseudoPlayer.SuicideRate -1 -PseudoPlayer.ReconnectRate -1 -PseudoPlayer.UpdateInput true -PseudoPlayer.KillRate -1 -PseudoPlayer.DamageRate -1 -PseudoPlayer.ScoreRate -1"
 $seed="$case\Base"
 $grid=if($Mode -eq 'Heist0' -or $round -eq 'mp_bank_BloodMoney0'){"$round.objectives.nav"}else{"$round.v8.nav"}
 if(!(Test-Path $seed)){
  foreach($d in 'Thugbot_nav','Thugbot_routes','Thugbot_learned','Thugbot_doors'){
   Ensure "$seed\$d"
   Get-ChildItem "$Server\$d" -File|Where-Object {
    if($d -eq 'Thugbot_nav'){$_.Name -in $grid,"$Map.v8.nav"}
    else{($_.Name -like "$Map.*" -or $_.Name -like "${Map}_*" -or $_.Name -in 'aim.txt','engine.txt') -and $_.Name -notmatch '\.bak|\.disabled'}
   }|Copy-Item -Destination "$seed\$d"
  }
 }
 $profile="$Server\Thugbot_profiles\$round.v2.learn"
 if($Phase -eq 'Baseline' -and (Test-Path $profile)){Copy-Item $profile "$seed\Thugbot_learned\$Map.v2.learn" -Force}
 $source=if($Phase -ne 'Baseline' -and (Test-Path "$case\Candidate")){"$case\Candidate"}else{$seed}
 foreach($d in 'Thugbot_nav','Thugbot_routes','Thugbot_learned','Thugbot_doors'){
  Ensure "$work\$d";Clear-Files "$work\$d"
  $inputDir=if($Phase -eq 'Validate'){$seed}else{$source}
  Get-ChildItem "$inputDir\$d" -File|Copy-Item -Destination "$work\$d"
 }
 if($Phase -eq 'Validate'){
  $trained="$source\Thugbot_learned\$Map.v2.learn"
  if(!(Test-Path $trained)){throw 'No learning file to validate'}
  Copy-Item $trained "$work\Thugbot_learned\$Map.v2.learn" -Force
 }
 foreach($f in 'Thugbot_checkpoint.ok','Thugbot_cmd.txt',"Thugbot_live.$port.json","Thugbot_$port.log","Thugbot_rescue.$port.scores","Thugbot_rescue.$port.round","Thugbot_heist.$port.scores"){
  if(Test-Path "$work\$f"){Remove-Item -LiteralPath "$work\$f"}
 }
 Check-Running
 if($cmd -match '(?i)\s-(Login|Password)\s' -or !$cmd.Contains("-GamePort $port ") -or !$cmd.Contains("-RemoteAdminPort $admin ")){throw 'Unrecognized training port options'}
 $process=Start-Process $exe -WorkingDirectory $work -ArgumentList $cmd -WindowStyle Hidden -PassThru
 Status "Starting PID $($process.Id)"
 $clock=[Diagnostics.Stopwatch]::StartNew();$began=-1;$frames=0;$tick=-1;$tracks=@{};$counts=@{};$elapsed=0;$last=0;$movers=@{};$maxBots=0
 $client="$Mod\tools\rcon.ps1";if(!(Test-Path $client)){$client="$Mod\Source\tools\rcon.ps1"}
 while($true){
  Check-Running
  $time=$clock.Elapsed.TotalSeconds
  if($began -lt 0 -and $time -gt 110){throw 'Map or population timeout'}
  if($began -ge 0 -and $time-$last -gt 30){throw 'Live stream stalled'}
  try{[IO.File]::WriteAllText("$work\Thugbot_live.watch","1")}catch [IO.IOException]{}
  Start-Sleep -Milliseconds 650
  if($began -lt 0 -and [Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners().Port -notcontains $admin){continue}
  try{$response=& $client -Port $admin -Password $vars.ADMINPASSWORD -Command @('serverInfo','listPlayers all','vars.bulletDamage')}catch{Check-Running;continue}
  $info=$response[0] -split ' \| '
  if($info[0] -ne 'OK' -or "$($info[5])_$($info[4])" -ne $round){continue}
  if($response[2] -ne 'OK | 100'){throw 'Damage changed'}
  Scores ($response[1] -split ' \| ') $info
  try{$raw=[IO.File]::ReadAllText("$work\Thugbot_live.$port.json");$frame=$raw|ConvertFrom-Json}catch{continue}
  if($frame.session -notlike "$port-$($process.Id)-*" -or $frame.round -ne $round -or $tick -eq $frame.tick -or !$frame.bots.Count){continue}
  if($began -lt 0){if([int]$info[2] -ne $Bots){continue};$began=$time}
  $tick=$frame.tick;$last=$time;$frames++;$elapsed=[int]($time-$began)
  $maxBots=[Math]::Max($maxBots,[int]$info[2])
  if($maxBots -gt $Bots){throw 'Unexpected population'}
  foreach($bot in $frame.bots){
   $kind=if($bot.vehicle){$bot.vehicle}else{'Infantry'}
   if(!$counts[$kind]){$counts[$kind]=@{samples=0;moving=0;checks=0;stalls=0;loops=0}}
   $c=$counts[$kind];$c.samples++
   $id="$($frame.session)-$($bot.id)-$($bot.life)-$kind"
   $h=$tracks[$id]
   if(!$h -or $time-$h.last -gt 3){$h=$tracks[$id]=@{first=$bot.p;last=$time;at=$time;p=$bot.p;origin=$bot.p;length=0;active=0;n=0}}
   $delta=Distance $h.p $bot.p
   if($delta -gt .4){$c.moving++}
   if((Distance $h.first $bot.p) -gt 3){$movers[$bot.id]=1}
   $h.length+=$delta;$h.p=$bot.p;$h.last=$time;$h.n++
   if($bot.path.Count -and $bot.state -notmatch 'guard|watch|defend|protect|cover|freeing|using |waiting|passenger'){$h.active++}
   if($time-$h.at -ge 10){
    $net=Distance $h.origin $bot.p
    if($h.active -ge .6*$h.n){
     $c.checks++
     if($h.length -lt 2){$c.stalls++}elseif($net -lt 3 -and $h.length -gt 10){$c.loops++}
    }
    $h.at=$time;$h.origin=$bot.p;$h.n=0;$h.active=0;$h.length=0
   }
  }
  if($frames%3 -eq 1){[IO.File]::AppendAllText("$out\replay.jsonl",$raw.Replace([char]13,' ').Replace([char]10,' ')+[Environment]::NewLine)}
  Status "$elapsed / $Seconds s   $($info[2]) bots   $($movers.Count) moved"
  if($elapsed -ge $Seconds){break}
 }
 Save-Text "$work\Thugbot_cmd.txt" 'training-save'
 $saved=$false
 for($attempt=0;$attempt -lt 100;$attempt++){
  Check-Running
  Start-Sleep -Milliseconds 100
  if((Test-Path "$work\Thugbot_checkpoint.ok") -and
     ([IO.File]::ReadAllText("$work\Thugbot_checkpoint.ok")).Trim() -eq "$($process.Id) $round"){$saved=$true;break}
 }
 if(!$saved){throw 'Could not confirm the training checkpoint. Rebuild the core.'}
 $process.Kill();$process.WaitForExit()
 if($Phase -eq 'Train'){
  if(!(Test-Path "$work\Thugbot_learned\$Map.v2.learn")){throw 'No navigation samples saved'}
  foreach($d in 'Thugbot_nav','Thugbot_routes','Thugbot_learned','Thugbot_doors'){
   Ensure "$case\Candidate\$d"
   Get-ChildItem "$work\$d" -File|Copy-Item -Destination "$case\Candidate\$d" -Force
  }
 }
 Copy-Item "$work\Thugbot_$port.log" "$out\server.log"
 # Keep complete samples without filling a disk during long campaigns.
 foreach($leaf in 'replay.jsonl','server.log'){
  $file="$out\$leaf"
  if((Get-Item $file).Length -lt 256KB){continue}
  $reader=[IO.File]::OpenRead($file)
  try{
   $writer=[IO.File]::Create("$file.gz")
   try{
    $zip=[IO.Compression.GzipStream]::new($writer,[IO.Compression.CompressionLevel]::Fastest)
    try{$reader.CopyTo($zip)}finally{$zip.Dispose()}
   }finally{$writer.Dispose()}
  }finally{$reader.Dispose()}
  if((Get-Item "$file.gz").Length -gt 0){Remove-Item -LiteralPath $file}
 }
 $summary=[ordered]@{map=$Map;mode=$Mode;slot=$Slot;phase=$Phase;rep=$Rep;bots=$maxBots;frames=$frames;moved=$movers.Count;seconds=$elapsed;classes=$counts}
 $summary|ConvertTo-Json -Depth 6|Set-Content "$out\summary.json" -Encoding utf8
 Status 'Done'
}finally{
 if($process -and !$process.HasExited){$process.Kill();$process.WaitForExit()}
 if($owned){$mutex.ReleaseMutex()}
 $mutex.Dispose()
}

