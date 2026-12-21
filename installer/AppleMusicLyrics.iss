[Setup]
#ifdef Isolated
AppId=AppleMusicLyrics.Smoke
CreateUninstallRegKey=no
#else
AppId=AppleMusicLyrics.Win11
#endif
AppName=Apple Music 桌面歌词
AppVersion=0.4.0
VersionInfoVersion=0.4.0.0
AppPublisher=SSSZZZCCC112233
AppPublisherURL=https://github.com/SSSZZZCCC112233/Apple-Music-Desktop-Lyrics
AppSupportURL=https://github.com/SSSZZZCCC112233/Apple-Music-Desktop-Lyrics/issues
AppUpdatesURL=https://github.com/SSSZZZCCC112233/Apple-Music-Desktop-Lyrics/releases
DefaultDirName={localappdata}\Programs\AppleMusicLyrics
DefaultGroupName=Apple Music 桌面歌词
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
MinVersion=10.0.22000
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
SetupIconFile=..\src\app\Lyrics.ico
UninstallDisplayIcon={app}\AppleMusicLyrics.exe
#ifdef Isolated
OutputDir=..\work
OutputBaseFilename=IsolatedSetup
#else
OutputDir=..\outputs
OutputBaseFilename=AppleMusicLyrics-Setup-0.4.0-x64
#endif
CloseApplications=yes
RestartApplications=no

[Files]
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\work\full\Release\AppleMusicLyrics.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\work\full\Release\LyricsWatcher.exe"; DestDir: "{app}"; Flags: ignoreversion

[Messages]
SetupWindowTitle=安装 %1
UninstallAppTitle=卸载
UninstallAppFullTitle=卸载 %1
WizardSelectDir=选择安装目录
SelectDirDesc=将 [name] 安装到哪里？
SelectDirLabel3=安装程序会将 [name] 放到以下文件夹。
SelectDirBrowseLabel=点击“下一步”继续，或点“浏览”更换目录。
DiskSpaceMBLabel=至少需要 [mb] MB 可用空间。
WizardReady=准备安装
ReadyLabel1=将为当前用户安装 [name]，并在登录后自动启动轻量监听程序。
ReadyLabel2a=点击“安装”继续，或返回上一步修改安装目录。
ReadyLabel2b=点击“安装”继续。
ReadyMemoDir=安装目录
WizardPreparing=正在准备
WizardInstalling=正在安装
InstallingLabel=正在安装 [name]，请稍候。
ButtonBack=上一步(&B)
ButtonNext=下一步(&N)
ButtonInstall=安装(&I)
ButtonOK=确定
ButtonCancel=取消
ButtonFinish=完成(&F)
ButtonYes=是(&Y)
ButtonNo=否(&N)
ButtonWizardBrowse=浏览(&R)…
ButtonBrowse=浏览(&B)…
ButtonNewFolder=新建文件夹
ExitSetupTitle=退出安装
ExitSetupMessage=安装尚未完成，确定退出吗？
StatusCreateDirs=正在创建目录…
StatusExtractFiles=正在解压文件…
StatusCreateIcons=正在创建快捷方式…
StatusCreateRegistryEntries=正在注册当前用户启动项…
StatusSavingUninstall=正在保存卸载信息…
StatusRunProgram=正在完成安装…
FinishedHeadingLabel=[name] 已安装
FinishedLabel=打开 Apple Music 并播放歌曲，桌面歌词会自动出现。鼠标在歌词上停稳约 2 秒可打开控制栏，悬停时间可在设置中调整。右击托盘图标可调外观，按 Ctrl + Alt + L 可锁定或解锁。%n%n若客户端没有同步歌词，浮窗会显示歌曲信息。
ConfirmUninstall=确定卸载 %1 并移除自动启动项吗？个人偏好设置会保留。
UninstallStatusLabel=正在移除 %1，请稍候。
WizardUninstalling=正在卸载
UninstalledAll=已成功卸载 %1。

#ifndef Isolated
[Icons]
Name: "{group}\Apple Music 桌面歌词"; Filename: "{app}\AppleMusicLyrics.exe"
Name: "{group}\卸载桌面歌词"; Filename: "{uninstallexe}"

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "AppleMusicLyrics.Watcher"; ValueData: """{app}\LyricsWatcher.exe"""; Flags: uninsdeletevalue; Check: KeepStartupChoice

[Run]
Filename: "{app}\LyricsWatcher.exe"; Flags: nowait skipifsilent

[Code]
var InstallWatcher: Boolean;
function KeepStartupChoice: Boolean;
begin
  Result := InstallWatcher;
end;

procedure StopCompanion;
var W: HWND; I: Integer;
begin
  W := FindWindowByClassName('AMLyrics.Watch');
  if W <> 0 then PostMessage(W, $0010, 0, 0);
  W := FindWindowByClassName('AMLyrics.Layer');
  if W <> 0 then PostMessage(W, $0010, 0, 0);
  for I := 1 to 40 do begin
    if (FindWindowByClassName('AMLyrics.Watch') = 0) and (FindWindowByClassName('AMLyrics.Layer') = 0) then break;
    Sleep(100);
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  StopCompanion;
  InstallWatcher := (not FileExists(ExpandConstant('{app}\LyricsWatcher.exe'))) or
    RegValueExists(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'AppleMusicLyrics.Watcher');
  Result := '';
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then StopCompanion;
end;
#endif
