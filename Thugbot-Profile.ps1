param([Parameter(Mandatory)][string]$Session,[Parameter(Mandatory)][string]$Level,[switch]$Rollback)
$ErrorActionPreference='Stop'
if($Session -notmatch '^[a-zA-Z0-9_-]+$' -or $Level -notmatch '^(mp|xp\d+)_[a-z0-9]+_[a-z0-9]+0$'){throw 'Invalid profile name'}
. "$PSScriptRoot\Thugbot-Paths.ps1"
$server=(Get-ThugbotConfig -NoSearch).Server
if(!$server -or !(Test-Path "$server\bfh_server_Final.exe")){throw 'Run setup first'}
if(Get-Process bfh_server_Final -ErrorAction SilentlyContinue){throw 'Stop training and game servers before changing active profiles.'}
$case="$env:LOCALAPPDATA\ThugbotTraining\$Session\$Level"
if(!(Test-Path "$case\review.json")){throw 'Training review missing'}
$review=Get-Content "$case\review.json" -Raw|ConvertFrom-Json
if($review.level -ne $Level -or $review.decision -ne 'Review improvement'){throw 'Not eligible for activation'}
$map=$Level -replace '_[^_]+$',''
$target="$server\Thugbot_profiles\$Level.v2.learn"
$original="$server\Thugbot_learned\$map.v2.learn"
$backup="$case\previous.learn"
$stamp="$case\activated.txt"
if($Rollback){
 if(!(Test-Path $stamp) -or !(Test-Path $target)){throw 'No installed profile for this session'}
 if((Get-Content "$server\Thugbot_profiles\$Level.session" -Raw).Trim() -ne $Session){throw 'A different profile is active'}
 $saved="$case\retired-$(Get-Date -Format yyyyMMdd-HHmmss).learn"
 Copy-Item -LiteralPath $target -Destination $saved
 if(Test-Path $backup){Copy-Item -LiteralPath $backup -Destination $target -Force}else{Remove-Item -LiteralPath $target}
 Remove-Item -LiteralPath "$server\Thugbot_profiles\$Level.session"
 if(Test-Path "$case\previous.session"){Copy-Item "$case\previous.session" "$server\Thugbot_profiles\$Level.session"}
 Remove-Item -LiteralPath $stamp
 "Reverted $Level. Last learned state saved in $saved"
 return
}
if(Test-Path $stamp){throw 'Already installed'}
$source="$case\Candidate\Thugbot_learned\$map.v2.learn"
if((Get-FileHash $source).Hash -ne $review.candidate){throw 'Candidate changed after validation'}
$current=if(Test-Path $target){$target}else{$original}
$before=if(Test-Path $current){(Get-FileHash $current).Hash}else{''}
if($before -ne $review.original){throw 'Live learning has changed. Retest with the current baseline.'}
[void][IO.Directory]::CreateDirectory("$server\Thugbot_profiles")
if(Test-Path $target){Copy-Item $target $backup -Force}
if(Test-Path "$server\Thugbot_profiles\$Level.session"){Copy-Item "$server\Thugbot_profiles\$Level.session" "$case\previous.session" -Force}
Copy-Item $source "$target.new" -Force
if(Test-Path $target){[IO.File]::Replace("$target.new",$target,[NullString]::Value)}else{[IO.File]::Move("$target.new",$target)}
Set-Content "$server\Thugbot_profiles\$Level.session" $Session
Set-Content $stamp (Get-Date -Format o)
"Activated $Level for the next server start."

