$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public class DemoWin{
 [DllImport("user32.dll")]public static extern IntPtr FindWindow(string c,string t);
 public struct POINT{public int x,y;}
 [DllImport("user32.dll")]public static extern bool GetCursorPos(out POINT pt);
 [DllImport("user32.dll")]public static extern IntPtr WindowFromPoint(POINT pt);
 [DllImport("user32.dll")]public static extern bool SetWindowPos(IntPtr h,IntPtr after,int x,int y,int w,int height,int flags);
 [DllImport("user32.dll")]public static extern int GetWindowThreadProcessId(IntPtr h,out uint owner);
 public static IntPtr Get(string c){return FindWindow(c,null);}
 [DllImport("user32.dll")]public static extern IntPtr GetDlgItem(IntPtr h,int id);
 [DllImport("user32.dll")]public static extern IntPtr SendMessage(IntPtr h,int m,int w,int l);
 [DllImport("user32.dll")]public static extern bool PostMessage(IntPtr h,int m,int w,int l);
 [DllImport("user32.dll")]public static extern int GetWindowLong(IntPtr h,int n);
 [DllImport("user32.dll")]public static extern bool PrintWindow(IntPtr h,IntPtr dc,int flags);
 [DllImport("user32.dll")]public static extern bool GetWindowRect(IntPtr h,out RECT r);
 [DllImport("user32.dll")]public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
 public struct RECT{public int x,y,r,b;}
}
"@
$null=[DemoWin]::SetProcessDpiAwarenessContext([intptr](-4))
if([DemoWin]::Get("AMLyrics.Style").ToInt64() -or [DemoWin]::Get("AMLyrics.Demo").ToInt64()){throw 'Overlay already running'}
$old=[DemoWin]::Get("AMLyrics.TestWatch")
if($old.ToInt64()){throw 'Dry-run watcher already running'}
$watch=Start-Process work/full/Release/LyricsWatcher.exe -ArgumentList '--dry-run' -WindowStyle Hidden -PassThru
$p=Start-Process work/full/Release/AppleMusicLyrics.exe -ArgumentList '--demo' -PassThru
try{
 for($j=0;$j -lt 30;$j++){
  Start-Sleep -Milliseconds 100
  if([DemoWin]::Get("AMLyrics.Demo").ToInt64()){break}
 }
 Start-Sleep -Milliseconds 300
 $h=[DemoWin]::Get("AMLyrics.Demo")
 if(!$h.ToInt64() -or $p.HasExited){throw 'demo'}
 $wh=[DemoWin]::Get("AMLyrics.TestWatch")
 if(!$wh.ToInt64()){throw 'watcher'}
 $other=Start-Process work/full/Release/LyricsWatcher.exe -ArgumentList '--dry-run' -WindowStyle Hidden -PassThru
 if(!$other.WaitForExit(1300)){throw 'duplicate watcher'}
 $mem=Get-CimInstance Win32_PerfRawData_PerfProc_Process -Filter "IDProcess=$($watch.Id)"
 "listener private MiB {0:N2}" -f ($mem.WorkingSetPrivate/1MB)
 "window ready, frame and demonstration lyric (ms) = $(@(0,1,2|ForEach-Object {[DemoWin]::SendMessage($h,0x800d,$_,0).ToInt32()}) -join ', ')"
 $null=[DemoWin]::SendMessage($h,0x312,1,0)
 if(!([DemoWin]::GetWindowLong($h,-20) -band 32)){throw 'lock'}
 $null=[DemoWin]::SendMessage($h,0x312,1,0)
 if(!([DemoWin]::GetWindowLong($h,-20) -band 32)){throw 'unlocked idle window must pass clicks'}
 $r=New-Object DemoWin+RECT
 $null=[DemoWin]::GetWindowRect($h,[ref]$r)
 $pt=[int](($r.r-$r.x)*9.5/12)+17*65536
 "dims $($r.r-$r.x) $($r.b-$r.y) $pt"
 # Place only the test window. Never move or click the real mouse.
 $point=New-Object DemoWin+POINT
 $null=[DemoWin]::GetCursorPos([ref]$point)
 $x=$point.x-[int](($r.r-$r.x)/2)
 $y=$point.y-[int](($r.b-$r.y)/2)
 $null=[DemoWin]::SetWindowPos($h,[intptr](-1),$x,$y,0,0,17)
 Start-Sleep -Milliseconds 500
 if([DemoWin]::WindowFromPoint($point) -eq $h){throw 'Pointer hits lyrics before dwell'}
 Start-Sleep -Milliseconds 1850
 if([DemoWin]::WindowFromPoint($point) -ne $h){throw 'No interaction after dwell. Keep pointer still during the test.'}
 $null=[DemoWin]::PostMessage($h,513,0,$pt)
 Start-Sleep -Milliseconds 600
 $s=[DemoWin]::Get("AMLyrics.Style")
 [uint32]$owner=0
 $null=[DemoWin]::GetWindowThreadProcessId($s,[ref]$owner)
 if(!$s.ToInt64() -or $owner -ne $p.Id){throw 'settings'}
 $null=[DemoWin]::SetWindowPos($h,[intptr](-1),$x,$point.y+60,0,0,17)
 Start-Sleep -Milliseconds 200
 if(!([DemoWin]::GetWindowLong($h,-20) -band 32)){throw 'Pointer did not pass through after leaving'}
 'Win32 click-through before dwell, interaction on dwell, pass-through on exit OK'
 $null=[DemoWin]::GetWindowRect($s,[ref]$r)
 $bmp=[Drawing.Bitmap]::new($r.r-$r.x,$r.b-$r.y)
 $gr=[Drawing.Graphics]::FromImage($bmp)
 $dc=$gr.GetHdc()
 $ok=[DemoWin]::PrintWindow($s,$dc,2)
 $gr.ReleaseHdc($dc)
 if($ok){$bmp.Save((Join-Path (Get-Location) 'work/style.png'),[Drawing.Imaging.ImageFormat]::Png)}
 $gr.Dispose();$bmp.Dispose()
 foreach($id in 12,14,23,24,11,13,33){$null=[DemoWin]::SendMessage($s,273,$id,0)}
 Start-Sleep -Milliseconds 150
 if([DemoWin]::Get("AMLyrics.Style").ToInt64() -or $p.HasExited){throw 'cancel'}
 'Menu, preview, cancel, lock, unlock, single listener OK'
 $memory=Get-CimInstance Win32_PerfRawData_PerfProc_Process -Filter "IDProcess=$($p.Id) OR IDProcess=$($watch.Id)"
 "two process private MiB {0:N2}" -f (($memory.WorkingSetPrivate|Measure-Object -Sum).Sum/1MB)
 "peak observed drawing rate $([DemoWin]::SendMessage($h,0x800d,3,0).ToInt32())"
}finally{
 if($wh){$null=[DemoWin]::PostMessage($wh,16,0,0)}
 if($h){$null=[DemoWin]::PostMessage($h,16,0,0)}
 $null=$p.WaitForExit(9000)
 $null=$watch.WaitForExit(2000)
 "DemoExit=$($p.ExitCode), DryRunExit=$($watch.ExitCode)"
}
