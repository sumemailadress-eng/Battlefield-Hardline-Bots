param([Parameter(Mandatory)][string]$Case)
$ErrorActionPreference='Stop'
function Summary($phase){
 $total=0;$bad=0;$frames=0;$moved=0;$bots=0;$n=0;$duration=0
 foreach($sub in Get-ChildItem -LiteralPath $Case -Directory -Filter "$phase-*"){
  $pass=Get-Content "$($sub.FullName)\summary.json" -Raw|ConvertFrom-Json
  $n++;$frames+=$pass.frames;$bots+=$pass.bots;$moved+=$pass.moved;$duration+=$pass.seconds
  foreach($c in $pass.classes.psobject.Properties){$total+=$c.Value.checks;$bad+=$c.Value.stalls+$c.Value.loops}
 }
 [pscustomobject]@{passes=$n;seconds=$duration;frames=$frames;windows=$total;failures=$bad;rate=$bad/[Math]::Max(1,$total);coverage=$moved/[Math]::Max(1,$bots)}
}
$a=Summary Baseline
$b=Summary Validate
$round=Split-Path $Case -Leaf
$map=$round -replace '_[^_]+$',''
$file="$Case\Candidate\Thugbot_learned\$map.v2.learn"
$original="$Case\Base\Thugbot_learned\$map.v2.learn"
$hash=if(Test-Path $file){(Get-FileHash $file).Hash}else{''}
$prior=if(Test-Path $original){(Get-FileHash $original).Hash}else{''}
$decision=if(!$hash -or $hash -eq $prior){'No change'}
 elseif((Get-Content $file -First 1) -notmatch "^AltBotMod learned\s+\d+\s+$round$"){'Wrong map or mode'}
 elseif($a.passes -ne $b.passes -or $a.passes -lt 2 -or [math]::Min($a.windows,$b.windows) -lt 40 -or [math]::Min($a.seconds,$b.seconds) -lt 120){'Insufficient evidence'}
 elseif($b.rate -ge $a.rate -or $b.coverage -lt $a.coverage-.02 -or $b.windows -lt .8*$a.windows){'Keep baseline'}
 else{
  $se=[math]::Sqrt(($a.rate*(1-$a.rate)/$a.windows)+($b.rate*(1-$b.rate)/$b.windows))
  if($a.rate-$b.rate -gt [math]::Max(.01,2*$se)){'Review improvement'}else{'Inconclusive'}
 }
[ordered]@{level=$round;decision=$decision;baseline=$a;validation=$b;original=$prior;candidate=$hash}|ConvertTo-Json -Depth 5|Set-Content "$Case\review.json" -Encoding utf8

