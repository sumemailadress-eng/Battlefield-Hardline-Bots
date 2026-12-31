param(
 [string]$Modes='Hostage0',[string]$Maps='*',[ValidateRange(0,27)][int]$Parallel=0,
 [ValidateRange(15,14400)][int]$Seconds=300,[ValidateRange(1,50)][int]$Repetitions=2,
 [ValidateRange(0,63)][int]$Bots=0,[string]$RunName='', [switch]$PlanOnly,[switch]$AimLearning
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\Thugbot-Paths.ps1"
. "$PSScriptRoot\tools\HardlineMaps.ps1"
$server=(Get-ThugbotConfig -NoSearch).Server
$defaults=@{Hostage0=9;Hit0=9;SquadHeist0=9;TurfWarSmall0=31;Hotwire0=31;CashGrab0=31;CaptureTheFlag0=31;TurfWarLarge0=63;TeamDeathMatch0=63;Heist0=63;BloodMoney0=63}
$queue=New-Object System.Collections.Queue
$selected=$Maps.Split(',')|ForEach-Object {$_.Trim()}
foreach($m in $selected){if($m -ne '*' -and !$mapNames.Contains($m)){throw "Unknown map $m"}}
foreach($alias in $hardlineModes.Keys){
 $mode=$hardlineModes[$alias][0]
 if($Modes -ne '*' -and $mode -notin $Modes.Split(',')){continue}
 foreach($map in $mapNames.Keys){
  if($Maps -ne '*' -and $map -notin $selected){continue}
  if($alias -notin $hardlineMapModes[$map].Split(' ')){continue}
  $count=if($Bots){$Bots}else{$defaults[$mode]}
  $queue.Enqueue([pscustomobject]@{Map=$map;Mode=$mode;Bots=$count})
 }
}
if(!$queue.Count){throw 'No supported map and mode combinations'}
if($PlanOnly){return $queue.ToArray()}
if(!$Parallel){$Parallel=if(($queue.ToArray()|Measure-Object Bots -Maximum).Maximum -le 9){27}else{12}}
if(!$RunName){$RunName=Get-Date -Format 'yyyyMMdd-HHmmss-fff'}
if($RunName -notmatch '^[a-zA-Z0-9_-]+$'){throw 'Invalid session name'}
$base="$env:LOCALAPPDATA\ThugbotTraining"
$run="$base\$RunName"
New-Item -ItemType Directory -Path $run -Force|Out-Null
if(Test-Path "$run\plan.csv"){throw 'Session already exists'}
if($AimLearning){Set-Content "$run\aim.enabled" 1}
$queue.ToArray()|Export-Csv "$run\plan.csv" -NoTypeInformation
$running=@{}
function Update-Report {
 $rows=foreach($d in Get-ChildItem $run -Directory){
  foreach($summary in Get-ChildItem $d.FullName -Filter summary.json -Recurse -File){
   try{$rec=Get-Content $summary.FullName -Raw|ConvertFrom-Json}catch{continue}
   foreach($group in $rec.classes.psobject.Properties){
    $c=$group.Value
    [pscustomobject]@{Map=$rec.map;Mode=$rec.mode;Slot=$rec.slot;Pass=$rec.phase;Repeat=$rec.rep;Bots=$rec.bots;Moved=$rec.moved;Class=$group.Name;Windows=$c.checks;Stalls=$c.stalls;Loops=$c.loops;Activity=[math]::Round(100*$c.moving/[math]::Max(1,$c.samples),1)}
   }
  }
 }
 if($rows){
  $reviews=Get-ChildItem $run -Directory|ForEach-Object {
   if(Test-Path "$($_.FullName)\review.json"){
    $v=Get-Content "$($_.FullName)\review.json" -Raw|ConvertFrom-Json
    [pscustomobject]@{Level=$v.level;Decision=$v.decision;BaselineWindows=$v.baseline.windows;BaselineProblems=$v.baseline.failures;ValidationWindows=$v.validation.windows;ValidationProblems=$v.validation.failures}
   }
  }
  if($reviews){$reviews|Export-Csv "$run\reviews.csv" -NoTypeInformation}
  $rows|Export-Csv "$run\results.csv" -NoTypeInformation
  $html=$rows|ConvertTo-Html -Title 'Hardline training' -Head '<style>body{background:#111b26;color:#dde7ef;font:15px Segoe UI;margin:32px}table{border-collapse:collapse}td,th{padding:7px 12px;border-bottom:1px solid #385367}th,h1{color:#ffb04f}tr:hover{background:#263848}</style>' -PreContent '<h1>Hardline training</h1><p>Movement by vehicle and infantry. Windows are ten seconds of active route following. Activity is the percentage of samples moving over 0.4 m. Stalls and loops are indicators for review.</p>'
  $html|Set-Content "$run\report.html" -Encoding utf8
 }
}
try{
 if(!(Test-Path "$server\!StartServer.bat")){throw 'Run setup first'}
 $slots=1..$Parallel
 $guard=New-Object Threading.Mutex($false,'Local\ThugbotTrainingController')
 try{$isOwner=$guard.WaitOne(0)}catch [Threading.AbandonedMutexException]{$isOwner=$true}
 if(!$isOwner){throw 'A training session is already running'}
 $busyMaps=@{}
 $lastSample=[datetime]::MinValue
 $pressure=0
 if(!$slots){throw 'No configured server slots'}
 $failed=0;$done=0;$refresh=$false
 while($queue.Count -or $running.Count){
  foreach($n in @($running.Keys)){
   $job=$running[$n]
   if($job.State -in 'Running','NotStarted'){continue}
   if($job.State -ne 'Completed'){
    $failed++
    $why=$job.ChildJobs[0].JobStateInfo.Reason.Message
    "$($job.Name) $why"|Add-Content "$run\errors.txt"
    "Failed $($job.Name) see errors.txt"|Set-Content "$run\Slot$n.txt"
   }else{$done++}
   Remove-Job $job -Force
   $running.Remove($n);$busyMaps.Remove($n)
   $refresh=$true
  }
  if($refresh){try{Update-Report;$refresh=$false}catch [IO.IOException]{}}
  if(Test-Path "$run\STOP"){$queue.Clear()}
  if(((Get-Date)-$lastSample).TotalSeconds -ge 4){
   $os=Get-CimInstance Win32_OperatingSystem
   $mem=[int]($os.FreePhysicalMemory/1024)
   $disk=[int]([IO.DriveInfo]::new([IO.Path]::GetPathRoot($run)).AvailableFreeSpace/1MB)
   $cpu=[int](Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'").PercentProcessorTime
   $lastSample=Get-Date
   [pscustomobject]@{time=$lastSample.ToString('o');workers=$running.Count;cpuPercent=$cpu;availableMB=$mem;freeDiskMB=$disk}|Export-Csv "$run\load.csv" -Append -NoTypeInformation
   try{[IO.File]::WriteAllText("$run\resources.txt","$cpu% CPU    $mem MB RAM available    $disk MB disk free")}catch [IO.IOException]{}
   if($mem -lt 2300 -or $disk -lt 2048){
    'Stopped at resource reserve'|Add-Content "$run\errors.txt";Set-Content "$run\STOP" 1;$queue.Clear()
   }
   if($mem -lt 3400 -or $disk -lt 2600 -or $cpu -gt 90){$pressure++}else{$pressure=0}
   if(!$running.Count -and $pressure -ge 8){throw 'Insufficient free resources to start another map'}
  }
  foreach($n in $slots){
   if($pressure -or $mem -lt 3400 -or $disk -lt 2600){break}
   if(!$queue.Count -or $running.Count -ge $Parallel){break}
   if($running.ContainsKey($n)){continue}
   $item=$null;$remaining=$queue.Count
   while($remaining-- -gt 0){
    $candidate=$queue.Dequeue()
    if($busyMaps.Values -contains $candidate.Map){$queue.Enqueue($candidate);continue}
    $item=$candidate;break
   }
   if(!$item){break}
   $busyMaps[$n]=$item.Map
   $mem-=850;$disk-=320;Start-Sleep -Milliseconds 650
   $running[$n]=Start-Job -Name "$($item.Map)_$($item.Mode)" -ArgumentList $PSScriptRoot,$server,$run,$n,$item.Map,$item.Mode,$item.Bots,$Seconds,$Repetitions -ScriptBlock {
    param($mod,$srv,$dir,$slot,$map,$mode,$count,$seconds,$reps)
    $ErrorActionPreference='Stop'
    foreach($phase in 'Baseline','Train','Validate'){
     for($r=1;$r -le $reps;$r++){
      if(Test-Path "$dir\STOP"){return}
      for($attempt=1;$attempt -le 2;$attempt++){
       try{
        & "$mod\tools\TrainingWorker.ps1" $mod $srv $dir $slot $map $mode $count $seconds $r $phase
        break
       }catch{
        if(Test-Path "$dir\STOP"){return}
        if($attempt -eq 2 -or $_.Exception.Message -match 'busy|in use|Non-bot|settings|format'){throw}
        "$map $mode $phase retry after $($_.Exception.Message)"|Add-Content "$dir\retry-$slot.txt"
        Start-Sleep -Seconds (4+$slot%4)
       }
      }
     }
    }
    & "$mod\tools\TrainingReview.ps1" "$dir\$($map)_$mode"
    # Keep newly surveyed grids. Discard duplicates of the installed grid only.
    foreach($copy in 'Base','Candidate'){
     $nav="$dir\$($map)_$mode\$copy\Thugbot_nav"
     foreach($file in Get-ChildItem -LiteralPath $nav -File -Filter '*.nav'){
      $seed=Join-Path "$srv\Thugbot_nav" $file.Name
      if((Test-Path -LiteralPath $seed) -and (Get-FileHash -LiteralPath $file.FullName).Hash -eq (Get-FileHash -LiteralPath $seed).Hash){
       Remove-Item -LiteralPath $file.FullName
      }
     }
    }
   }
  }
  try{[IO.File]::WriteAllText("$run\progress.txt","Done $done    Running $($running.Count)    Queued $($queue.Count)    Failed $failed")}catch [IO.IOException]{}
  if($running.Count -or $queue.Count){Start-Sleep 2}
 }
 if(Test-Path "$run\STOP"){'Stopped'}else{"Finished. $done complete, $failed failed."}
} catch {
 $_.Exception.Message|Add-Content "$run\errors.txt"
 throw
} finally {
 if($running.Count){Set-Content "$run\STOP" 1;@($running.Values)|Wait-Job -Timeout 60|Out-Null}
 if($isOwner){$guard.ReleaseMutex()};if($guard){$guard.Dispose()}
 Set-Content "$run\finished.txt" (Get-Date -Format o)
}

