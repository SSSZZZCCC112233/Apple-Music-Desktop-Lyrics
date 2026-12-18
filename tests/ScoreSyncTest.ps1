$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/ScoreSync.ps1"
$events=@(1..50|ForEach-Object { [pscustomobject]@{songId=[int]([Math]::Floor(($_-1)/10));eventId=$_;expectedRow=1;shownRow=1;referenceMs=50;presentedMs=350;referenceValid='true'} })
function Assert-Grade($expected){
 $result=Get-SyncScore $events
 if($result -ne $expected){throw "Expected $expected got $result"}
}
$events[0].presentedMs=49
$events[1].presentedMs=351
Assert-Grade 'Pass'
$events[2].shownRow=''
Assert-Grade 'Fail'
$events[2].shownRow=1
$events[3].referenceValid='false'
Assert-Grade 'Unverified'
$events[3].referenceValid='true'
$events[1].eventId=1
Assert-Grade 'Invalid'
$events[1].eventId=2
$events[2].shownRow=''
$events[3].referenceValid='false'
$events[4].shownRow=2
$result=Get-SyncStats $events
if($result.Hits -ne 45 -or $result.Early -ne 1 -or $result.Late -ne 1 -or
   $result.Wrong -ne 1 -or $result.Missed -ne 1 -or $result.Unverified -ne 1 -or
   $result.Percent -ne 90 -or $result.Grade -ne 'Unverified'){throw "Incorrect failure counts"}
$other=$events|ConvertTo-Json|ConvertFrom-Json
if(!(Test-SameEvents $events $other)){throw 'Identical events rejected'}
$other[0].expectedRow=9
if(Test-SameEvents $events $other){throw 'Different references accepted'}
$other[0].expectedRow=1
$other[0].eventId=99
if(Test-SameEvents $events $other){throw 'Different event sets accepted'}

