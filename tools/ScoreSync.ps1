param([string]$InputPath)
function Get-SyncStats($events) {
 $keys=@{}
 $invalid=$false
 $delays=[Collections.Generic.List[long]]::new()
 $stats=[pscustomobject]@{
  Grade='Unverified'; Samples=$events.Count; Hits=0; Percent=0
  Early=0; Late=0; Wrong=0; Missed=0; Unverified=0
  MedianMs=$null; P95Ms=$null
 }
 foreach($e in $events){
  $id="$($e.songId)/$($e.eventId)"
  if($keys.ContainsKey($id) -or "$($e.songId)" -eq '' -or "$($e.eventId)" -eq ''){$invalid=$true}
  $keys[$id]=$true
  if($e.referenceValid -ne 'true' -or "$($e.referenceMs)" -notmatch '^\d+$' -or "$($e.expectedRow)" -notmatch '^\d+$'){
   $stats.Unverified++
   continue
  }
  if("$($e.presentedMs)" -notmatch '^\d+$' -or "$($e.shownRow)" -eq ''){$stats.Missed++;continue}
  if("$($e.shownRow)" -ne "$($e.expectedRow)"){$stats.Wrong++;continue}
  $delay=[long]$e.presentedMs-[long]$e.referenceMs
  $delays.Add($delay)
  if($delay -lt 0){$stats.Early++}
  elseif($delay -gt 300){$stats.Late++}
  else{$stats.Hits++}
 }
 if($delays.Count){
  $delays.Sort()
  $stats.MedianMs=$delays[[math]::Ceiling($delays.Count/2)-1]
  $stats.P95Ms=$delays[[math]::Ceiling($delays.Count*.95)-1]
 }
 if($events.Count){$stats.Percent=[math]::Round(100*$stats.Hits/$events.Count,2)}
 if($invalid){$stats.Grade='Invalid'}
 elseif(!$stats.Unverified -and $events.Count -ge 50 -and @($events.songId|Sort-Object -Unique).Count -ge 5){
  $stats.Grade=if($stats.Hits*100 -ge 95*$events.Count){'Pass'}else{'Fail'}
 }
 $stats
}
function Get-SyncScore($events) { (Get-SyncStats $events).Grade }
function Test-SameEvents($baseline,$events){
 if($baseline.Count -ne $events.Count){return $false}
 $keys=@{}
 foreach($e in $baseline){$keys["$($e.songId)/$($e.eventId)/$($e.expectedRow)"]=$true}
 foreach($e in $events){
  $id="$($e.songId)/$($e.eventId)/$($e.expectedRow)"
  if(!$keys.ContainsKey($id)){return $false}
  $keys.Remove($id)
 }
 return $keys.Count -eq 0
}
if($InputPath){
 $ErrorActionPreference='Stop'
 $data=Import-Csv -LiteralPath $InputPath
 $baseline=@($data|Where-Object state -eq 'normal')
 $failed=0
 foreach($state in 'normal','minimized','restored'){
  $events=@($data|Where-Object state -eq $state)
  $s=Get-SyncStats $events
  if(!(Test-SameEvents $baseline $events)){$s.Grade='Invalid'}
  if($s.Grade -ne 'Pass'){$failed++}
  "$state $($s.Grade) samples=$($s.Samples) hits=$($s.Hits) rate=$($s.Percent)% medianMs=$($s.MedianMs) p95Ms=$($s.P95Ms) early=$($s.Early) late=$($s.Late) wrong=$($s.Wrong) missed=$($s.Missed) unverified=$($s.Unverified)"
 }
 exit [int]($failed -gt 0)
}
