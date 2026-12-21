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
 [DllImport("user32.dll")]public static extern bool IsWindowVisible(IntPtr h);
 [DllImport("gdi32.dll")]static extern IntPtr CreateCompatibleDC(IntPtr dc);
 [DllImport("gdi32.dll")]static extern bool DeleteDC(IntPtr dc);
 [DllImport("gdi32.dll")]static extern bool DeleteObject(IntPtr obj);
 [DllImport("gdi32.dll")]static extern IntPtr SelectObject(IntPtr dc,IntPtr obj);
 [DllImport("gdi32.dll")]static extern IntPtr CreateDIBSection(IntPtr dc,int[] bmi,uint use,out IntPtr bits,IntPtr section,uint offset);
 [DllImport("gdi32.dll")]static extern bool GdiFlush();
 public static byte[] Client(IntPtr target,int w,int height){
  var dc=CreateCompatibleDC(IntPtr.Zero);
  IntPtr data;
  var bmp=CreateDIBSection(dc,new int[]{40,w,-height,0x200001,0,0,0,0,0,0},0,out data,IntPtr.Zero,0);
  if (bmp==IntPtr.Zero)throw new Exception("DIB");
  var old=SelectObject(dc,bmp);
  var bytes=new byte[w*height*4];
  try{
   if(!PrintWindow(target,dc,3))throw new Exception("PrintWindow");
   GdiFlush();
   Marshal.Copy(data,bytes,0,bytes.Length);
  }finally{SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);}
  return bytes;
 }
 [DllImport("user32.dll")]public static extern bool GetClientRect(IntPtr h,out RECT rect);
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
$p=Start-Process work/full/Release/AppleMusicLyrics.exe -ArgumentList '--demo' -WindowStyle Hidden -PassThru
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
 $bar=[DemoWin]::Get("AMLyrics.DemoControls")
 if(!$bar.ToInt64() -or [DemoWin]::IsWindowVisible($bar)){throw 'Unexpected toolbar before dwell'}
 $sr=New-Object DemoWin+RECT
 $br=New-Object DemoWin+RECT
 # Place only the test window. Never move or click the real mouse.
 $point=New-Object DemoWin+POINT
 $null=[DemoWin]::GetCursorPos([ref]$point)
 $hit=$false
 for($attempt=1;$attempt -le 3;$attempt++){
  $null=[DemoWin]::GetCursorPos([ref]$point)
  $x=$point.x-[int](($r.r-$r.x)/2)
  $y=$point.y-[int](($r.b-$r.y)/2)
  $null=[DemoWin]::SetWindowPos($h,[intptr](-1),$x,$y,0,0,17)
  Start-Sleep -Milliseconds 500
  if([DemoWin]::WindowFromPoint($point) -eq $h){throw 'Pointer hits lyrics before dwell'}
  Start-Sleep -Milliseconds 1850
  $current=New-Object DemoWin+POINT
  $null=[DemoWin]::GetCursorPos([ref]$current)
  $null=[DemoWin]::GetWindowRect($h,[ref]$sr)
  $inside=$current.y -ge $sr.y -and $current.y -lt $sr.b -and $current.x -ge $sr.x -and $current.x -lt $sr.r
  $dx=[math]::Abs($current.x-$point.x)
  $dy=[math]::Abs($current.y-$point.y)
  "attempt=$attempt pointer drift=($dx,$dy) inside=$inside"
  if($dx -gt 3 -or $dy -gt 3){continue}
  if([DemoWin]::WindowFromPoint($point) -ne $h){
   throw "No interaction after dwell, inside=$inside style=$([DemoWin]::GetWindowLong($h,-20))"
  }
  $hit=$true
  break
 }
 if(!$hit){throw 'No stationary dwell sample'}
 if(![DemoWin]::IsWindowVisible($bar)){throw 'Missing control layer'}
 $null=[DemoWin]::GetWindowRect($bar,[ref]$br)
 $null=[DemoWin]::GetWindowRect($h,[ref]$sr)
 $width=$br.r-$br.x
 $height=$br.b-$br.y
 $more=[int]($width*285/316)+[int]($height/2)*65536
 $null=[DemoWin]::SendMessage($bar,513,0,$more)
 Start-Sleep -Milliseconds 155
 $new=New-Object DemoWin+RECT
 $null=[DemoWin]::GetWindowRect($bar,[ref]$new)
 $null=[DemoWin]::GetWindowRect($h,[ref]$r)
 if($new.b-$new.y -le $height -or ($new.b -ne $br.b -and $new.y -ne $br.y)){throw 'Expansion shifted primary controls'}
 if($r.x -ne $sr.x -or $r.y -ne $sr.y -or $r.b -ne $sr.b -or $r.r -ne $sr.r){throw 'Expansion moved lyrics'}
 "Expansion kept lyrics fixed. Main height $height, expanded $($new.b-$new.y)"
 $pt=[int]($width*239/316)+[int](($br.b+$br.y)/2-$new.y)*65536
 $null=[DemoWin]::PostMessage($bar,513,0,$pt)
 Start-Sleep -Milliseconds 600
 $s=[DemoWin]::Get("AMLyrics.Style")
 [uint32]$owner=0
 $null=[DemoWin]::GetWindowThreadProcessId($s,[ref]$owner)
 if(!$s.ToInt64() -or $owner -ne $p.Id){throw 'settings'}
 $null=[DemoWin]::SetWindowPos($h,[intptr](-1),$x,$point.y+60,0,0,17)
 Start-Sleep -Milliseconds 200
 if(!([DemoWin]::GetWindowLong($h,-20) -band 32)){throw 'Pointer did not pass through after leaving'}
 'Win32 click-through before dwell, interaction on dwell, pass-through on exit OK'
 $null=[DemoWin]::GetClientRect($s,[ref]$r)
 "visible=$([DemoWin]::IsWindowVisible($s)) size=$($r.r)x$($r.b) slider=$([DemoWin]::GetDlgItem($s,100).ToInt64() -ne 0)"
 $pixels=[DemoWin]::Client($s,$r.r,$r.b)
 $bmp=[Drawing.Bitmap]::new($r.r,$r.b,[Drawing.Imaging.PixelFormat]::Format32bppRgb)
 $b=$bmp.LockBits([Drawing.Rectangle]::new(0,0,$r.r,$r.b),[Drawing.Imaging.ImageLockMode]::WriteOnly,$bmp.PixelFormat)
 [Runtime.InteropServices.Marshal]::Copy($pixels,0,$b.Scan0,$pixels.Length)
 $bmp.UnlockBits($b)
 $colors=[Collections.Generic.HashSet[int]]::new()
 for($i=8;$i -lt $bmp.Width;$i+=19){
  for($j=8;$j -lt $bmp.Height;$j+=17){$null=$colors.Add($bmp.GetPixel($i,$j).ToArgb())}
 }
 "RGB sample colors=$($colors.Count)"
 if($colors.Count -le 50){$bmp.Dispose();throw 'Blank settings screenshot'}
 $bmp.Save((Join-Path (Get-Location) 'work/style.png'),[Drawing.Imaging.ImageFormat]::Png)
 $bmp.Dispose()
 $null=[DemoWin]::SendMessage($s,16,0,0)
 Start-Sleep -Milliseconds 150
 if([DemoWin]::Get("AMLyrics.Style").ToInt64() -or $p.HasExited){throw 'close'}
 'Menu, preview, close, lock, unlock, single listener OK'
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
