# Windows PowerShell 5.1, run from the repository root. This controls real playback.
param([switch]$ControlPlayback,[int]$First=1,[ValidateRange(1,9)][int]$Count=5,
 [ValidateRange(15,120)][int]$Duration=49,[int]$Offset=35,[string]$Observer='', [string]$Binary='work/build/Release/AppleMusicLyrics.exe')
if(!$ControlPlayback){throw 'This QA tool controls Apple Music. Supply -ControlPlayback to opt in.'}
if($First -lt 1 -or $First+$Count -gt 10){throw 'Use song IDs 1 through 9.'}
if(Get-Process -Name AppleMusicLyrics -ErrorAction SilentlyContinue){throw 'Close the other overlay before testing.'}
$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes,WindowsBase,System.Drawing
$refs=@([System.Windows.Automation.AutomationElement].Assembly.Location,[System.Windows.Automation.TogglePatternIdentifiers].Assembly.Location,[System.Windows.Rect].Assembly.Location,[System.Drawing.Bitmap].Assembly.Location,'System.dll','System.Core.dll')
Add-Type -ReferencedAssemblies $refs -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Windows.Automation;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Threading;
using A=System.Windows.Automation.AutomationElement;
public class Reference {
 [DllImport("user32.dll")]static extern bool SetWindowPos(IntPtr hwnd,IntPtr after,int x,int y,int cx,int cy,uint flags);
 [DllImport("user32.dll")]public static extern bool ShowWindowAsync(IntPtr hw,int command);
 [DllImport("kernel32.dll")]public static extern long GetTickCount64();
 [DllImport("user32.dll")]public static extern bool IsIconic(IntPtr hw);
 [DllImport("user32.dll")]public static extern IntPtr WindowFromPoint(Point p);
 [DllImport("user32.dll")]public static extern IntPtr GetAncestor(IntPtr hwnd,int flags);
 [DllImport("user32.dll")]public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
 public A root;
 public IntPtr hwnd;
 public Reference(IntPtr handle){SetProcessDpiAwarenessContext(new IntPtr(-4));root=A.FromHandle(handle);hwnd=handle;}
 public A Find(string id){return root.FindFirst(TreeScope.Descendants,new PropertyCondition(A.AutomationIdProperty,id));}
 public void Invoke(string id){((InvokePattern)Find(id).GetCurrentPattern(InvokePattern.Pattern)).Invoke();}
 public void Window(bool min){
  if(IsIconic(hwnd)==min)return;
  ShowWindowAsync(hwnd,min?7:4); // SW_SHOWMINNOACTIVE or SW_SHOWNOACTIVATE
  Thread.Sleep(350);
  if(!min)SetWindowPos(hwnd,new IntPtr(1),0,0,0,0,0x0013); // HWND_BOTTOM, no activation
  Thread.Sleep(500);
  if(IsIconic(hwnd)!=min)throw new Exception("Window state did not change");
 }
 public void Panel(bool open){
  TogglePattern t=(TogglePattern)Find("LyricsToggleButton").GetCurrentPattern(TogglePattern.Pattern);
  if((t.Current.ToggleState==ToggleState.On)!=open){t.Toggle();Thread.Sleep(850);}
 }
 public RangeValuePattern Slider(){return (RangeValuePattern)Find("LCDScrubber").GetCurrentPattern(RangeValuePattern.Pattern);}
 public void Sample(int secs,int start,string path){
   var view=Find("TimeBasedLyrics");
   if(view==null)throw new Exception("No synced panel");
   var rows=view.FindAll(TreeScope.Descendants,new PropertyCondition(A.ControlTypeProperty,ControlType.Button));
   var slider=Slider();
   double before=slider.Current.Value;
   slider.SetValue(start);
   Console.WriteLine("Seek {0} -> {1}, rows {2}",before,slider.Current.Value,rows.Count);
   var end=GetTickCount64()+secs*1000;

   using(var file=new StreamWriter(path)){
    file.WriteLine("ms,pos,index,y,contrast");
    while(GetTickCount64()<end){
      long now=GetTickCount64();
      double pos=slider.Current.Value;
      int best=-1;int top=-1;int contrast=-1;
      if(!IsIconic(hwnd)){
       var box=view.Current.BoundingRectangle;
       int x=(int)box.X+18,y=(int)box.Y,w=(int)box.Width-45,h=Math.Min(470,(int)box.Height);
       if(w>30&&h>30&& GetAncestor(WindowFromPoint(new Point(x+w/2,y+30)),2)==hwnd){
        using(Bitmap map=new Bitmap(w,h)){
         using(Graphics g=Graphics.FromImage(map)){g.CopyFromScreen(x,y,0,0,map.Size);}
         for(int i=0;i<rows.Count;i++){
           var r=rows[i].Current.BoundingRectangle;
           if(r.IsEmpty)continue;
           int t=(int)r.Y-y;
           if(t>=h)break;
           if(r.Height<20 || t<0)continue;
           int min=255,max=0;
           for(int a=t+7;a<Math.Min(h,t+r.Height-6);a+=3)
            for(int b=0;b<w;b+=4){
             Color p=map.GetPixel(b,a);
             int z=(p.R+p.G+p.B)/3;
             min=Math.Min(min,z);max=Math.Max(max,z);
            }
           if(max-min>contrast){contrast=max-min;best=i;top=t;}
         }
        }
       }
      }
      file.WriteLine("{0},{1},{2},{3},{4}",now,pos,best,top,contrast);
      Thread.Sleep(22);
    }
   }
 }
}
"@
$proc=Get-Process AppleMusic | Where-Object MainWindowHandle -ne 0|Select-Object -First 1
$ref=New-Object Reference($proc.MainWindowHandle)
$origMin=[Reference]::IsIconic($ref.hwnd)
$originallyOpen=($ref.Find("LyricsToggleButton").GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern)).Current.ToggleState -eq 'On'
$outDir='work/qa'
try{
 $null=New-Item -ItemType Directory -Force -Path $outDir
 foreach($i in $First..($First+$Count-1)){
  if(Test-Path "$outDir/$i-*-native.csv"){throw 'Use a new song ID to preserve the previous reference.'}
  $ref.Window($false)
  if($i -ne $First){
   $ref.Invoke('TransportControl_SkipForward')
   Start-Sleep -Seconds 4
  }
  $ref.Panel($true)
  Start-Sleep -Seconds 2
  $found=$ref.Find('TimeBasedLyrics')
  if(!$found){ "No synced lyrics in song $i";continue }
  $values=$found.FindAll([System.Windows.Automation.TreeScope]::Descendants,(New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty,[System.Windows.Automation.ControlType]::Button)))
  $id=$ref.Slider().Current.Maximum
  "song $i length $id rows $($values.Count)" | Tee-Object -FilePath work/qa/session.txt -Append
  if($id -lt ($Duration+$Offset+10) -or $values.Count -lt 18){continue}
  foreach($stage in 'normal','minimized','restored'){
   $ref.Window($stage -eq 'minimized')
   $ref.Panel($true)
   Start-Sleep -Milliseconds 850
   if($ref.Slider().Current.Maximum -ne $id){throw 'Unexpected track change'}
   $name="$outDir/$i-$stage"
   $seconds=$Duration
   if($stage -ne "normal"){$seconds+=3}
   $app=Start-Process -FilePath "$Binary" -ArgumentList "--probe $($seconds+3)" -PassThru -WindowStyle Hidden
   Start-Sleep -Milliseconds 550
   try{
   if($Observer){
    & $Observer $seconds $Offset "$name-native.csv"
    if($LASTEXITCODE){throw "Window observer failed ($LASTEXITCODE)"}
   }else{
    $ref.Sample($seconds,$Offset,"$name-native.csv")
   }
   }finally{
    if(!$app.WaitForExit(($seconds+5)*1000)){throw 'Sample did not exit'}
   }
   if($app.ExitCode -ne 0){throw 'Overlay failed'}
   Copy-Item -LiteralPath "$outDir/present.csv" -Destination "$name-overlay.csv"
   "$i $stage $(Get-Date -Format HH:mm:ss)" | Tee-Object -FilePath work/qa/session.txt -Append
  }
 }
}finally{
 $ref.Panel($originallyOpen)
 $ref.Window($origMin)
}
