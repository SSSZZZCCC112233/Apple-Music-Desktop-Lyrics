param([ValidateRange(1,86400)][int]$Seconds=600,[string]$OutDir)
function Get-CpuPercent($delta,$elapsed,$cores) {100.0*$delta/$elapsed/$cores}
function Get-CombinedPeak($samples){
 $peak=0
 foreach($sample in $samples){$peak=[Math]::Max([double]$peak,[double]($sample|Measure-Object -Sum).Sum)}
 $peak
}
function Test-Budget($cpu,$mb,$startup,$fps,$idle) {
 $cpu -ge 0 -and $cpu -le 1 -and $mb -gt 0 -and $mb -le 50 -and
 $startup -ge 0 -and $startup -le 1000 -and $fps -gt 0 -and $fps -le 60 -and $idle -gt 0 -and $idle -le 5
}
if(!$OutDir){return}
$ErrorActionPreference='Stop'
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public class LyricMetrics{
 [DllImport("user32.dll")]static extern IntPtr FindWindow(string c,string t);
 [DllImport("user32.dll")]static extern IntPtr SendMessage(IntPtr h,int m,int w,int l);
 public static int Get(int k){var h=FindWindow("AMLyrics.Layer",null);return h==IntPtr.Zero?-1:SendMessage(h,0x800d,k,0).ToInt32();}
}
"@
$timer=[Diagnostics.Stopwatch]::StartNew()
$list=[Collections.Generic.List[object]]::new()
$initial=$null
$complete=$true
for($i=0;$i -le $Seconds;$i++){
 if($i){Start-Sleep -Milliseconds ([Math]::Max(0.0,1000*$i-$timer.Elapsed.TotalMilliseconds))}
 $p=@(Get-Process -Name AppleMusicLyrics,LyricsWatcher -ErrorAction SilentlyContinue)
 $ids=($p.Id|Sort-Object) -join ','
 if(!$initial){$initial=$ids}
 if($p.Count -ne 2 -or $ids -ne $initial -or ($p.ProcessName -notcontains 'LyricsWatcher')){$complete=$false;break}
 $mem=@(Get-CimInstance Win32_PerfRawData_PerfProc_Process -Filter "IDProcess=$($p[0].Id) OR IDProcess=$($p[1].Id)")
 if($mem.Count -ne 2){$complete=$false;break}
 $watch=($mem|Where-Object IDProcess -eq ($p|Where-Object ProcessName -eq LyricsWatcher).Id).WorkingSetPrivate
 $list.Add([pscustomobject]@{Seconds=$timer.Elapsed.TotalSeconds;CPU=($p.CPU|Measure-Object -Sum).Sum;MiB=($mem.WorkingSetPrivate|Measure-Object -Sum).Sum/1MB;WatcherMiB=$watch/1MB})
}
$report=[ordered]@{Samples=$list.Count;Grade='Unverified';ReadyMs=[LyricMetrics]::Get(0);FirstFrameMs=[LyricMetrics]::Get(1);FirstLyricMs=[LyricMetrics]::Get(2);PeakFPS=[LyricMetrics]::Get(3)}
if($list.Count -ge 2){
 $report.CpuPercent=Get-CpuPercent ($list[-1].CPU-$list[0].CPU) ($list[-1].Seconds-$list[0].Seconds) ([Environment]::ProcessorCount)
 $report.PeakMiB=($list.MiB|Measure-Object -Maximum).Maximum
 $report.WatcherMiB=($list.WatcherMiB|Measure-Object -Maximum).Maximum
 if($complete -and $Seconds -ge 600 -and $report.FirstLyricMs -ge 0 -and $report.FirstFrameMs -ge 0){
 $report.Grade=if(Test-Budget $report.CpuPercent $report.PeakMiB $report.ReadyMs $report.PeakFPS $report.WatcherMiB){'Pass'}else{'Fail'}
 }
}
$null=New-Item -ItemType Directory -Force $OutDir
$list|Export-Csv (Join-Path $OutDir 'metrics.csv') -NoTypeInformation
$report|ConvertTo-Json|Set-Content (Join-Path $OutDir 'metrics.json')
[pscustomobject]$report
if($report.Grade -ne 'Pass'){exit 1}
