; Copilot Button yükleyicisi (Inno Setup 6.3+)
; Derleme: scripts\build-installer.ps1 (önce CopilotButton.exe derlenmiş olmalıdır)
#define AppExe AddBackslash(SourcePath) + "..\CopilotButton.exe"
#define Major
#define Minor
#define Rev
#define Build
#expr GetVersionComponents(AppExe, Major, Minor, Rev, Build)
#define AppVer Str(Major) + "." + Str(Minor) + "." + Str(Rev)
#define AppUrl "https://github.com/KeremKuyucu/copilot-button"

[Setup]
AppId={{E3302817-4B4E-48E4-8A06-4D3637AABE5A}
AppName=Copilot Button
AppVersion={#AppVer}
AppPublisher=Kerem Kuyucu
AppPublisherURL={#AppUrl}
AppSupportURL={#AppUrl}/issues
VersionInfoVersion={#AppVer}
; Yönetici yetkisi istenmez: %LOCALAPPDATA%\Programs\CopilotButton
PrivilegesRequired=lowest
DefaultDirName={autopf}\CopilotButton
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
WizardStyle=modern
WizardSmallImageFile=logo.bmp
SetupIconFile=..\resources\logo.ico
UninstallDisplayIcon={app}\CopilotButton.exe
OutputDir=..
OutputBaseFilename=CopilotButtonSetup
Compression=lzma2
SolidCompression=yes
; Uygulama [Code] içinde WM_CLOSE ile düzgün kapatılır
CloseApplications=no

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "tr"; MessagesFile: "compiler:Languages\Turkish.isl"

[CustomMessages]
en.AutoStart=Start Copilot Button when I sign in
tr.AutoStart=Oturum açtığımda Copilot Button'ı başlat
en.CloseFailed=Copilot Button is still running. Exit it from the tray icon and try again.
tr.CloseFailed=Copilot Button hâlâ çalışıyor. Tepsi simgesinden çıkıp yeniden deneyin.
en.LegacyTask=The previous version starts with administrator rights through a scheduled task. Windows will now ask for permission once to remove it.
tr.LegacyTask=Önceki sürüm, zamanlanmış bir görevle yönetici olarak başlıyor. Bu görevi kaldırmak için Windows şimdi bir kez izin isteyecek.

[Tasks]
Name: "autostart"; Description: "{cm:AutoStart}"

[Files]
Source: "..\CopilotButton.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "done.wav"; Flags: dontcopy

[InstallDelete]
; 4.0.0 ve öncesinin kurulum klasörü
Type: files; Name: "{localappdata}\CopilotButton\CopilotButton.exe"
Type: dirifempty; Name: "{localappdata}\CopilotButton"

[Icons]
Name: "{autoprograms}\Copilot Button"; Filename: "{app}\CopilotButton.exe"; AppUserModelID: "KeremKuyucu.CopilotButton"

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "CopilotButton"; ValueData: """{app}\CopilotButton.exe"""; Flags: uninsdeletevalue; Tasks: autostart
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "CopilotButton"; Flags: deletevalue; Tasks: not autostart
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\CopilotButton.exe"; ValueType: string; ValueData: "{app}\CopilotButton.exe"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\CopilotButton.exe"; ValueType: string; ValueName: "Path"; ValueData: "{app}"
; 4.0.0 ve öncesinin kayıtları
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Uninstall\CopilotButton"; ValueType: none; Flags: deletekey
Root: HKCU; Subkey: "Software\Classes\AppUserModelId\KeremKuyucu.CopilotButton"; ValueType: none; Flags: deletekey

[Run]
Filename: "{app}\CopilotButton.exe"; Description: "{cm:LaunchProgram,Copilot Button}"; Flags: nowait postinstall skipifsilent
Filename: "{app}\CopilotButton.exe"; Flags: nowait; Check: WizardSilent

[Code]
const
  WM_CLOSE = $0010;
  SND_ASYNC = $0001;
  SND_NODEFAULT = $0002;

function sndPlaySound(Sound: String; Flags: Cardinal): Boolean;
  external 'sndPlaySoundW@winmm.dll stdcall';

// 4.0.0 yönetici olarak çalışsa da WM_CLOSE mesajına izin verir.
function CloseRunningApp: Boolean;
var
  I: Integer;
  Wnd: HWND;
begin
  Result := False;
  for I := 1 to 50 do begin
    Wnd := FindWindowByClassName('CopilotButtonHost');
    if Wnd = 0 then begin
      Result := True;
      if I > 1 then Sleep(500);  // Süreç exe kilidini bıraksın
      Exit;
    end;
    if I = 1 then PostMessage(Wnd, WM_CLOSE, 0, 0);
    Sleep(100);
  end;
end;

function RunSchtasks(Params: String): Boolean;
var
  Code: Integer;
begin
  Result := Exec(ExpandConstant('{sys}\schtasks.exe'), Params, '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0);
end;

// Eski görev, kullanıcının yazabildiği bir exe'yi yönetici olarak başlatır; geride bırakılmamalıdır.
procedure RemoveLegacyTask;
var
  Code: Integer;
begin
  if not RunSchtasks('/query /tn CopilotButton') then Exit;
  if RunSchtasks('/delete /tn CopilotButton /f') then Exit;
  SuppressibleMsgBox(CustomMessage('LegacyTask'), mbInformation, MB_OK, IDOK);
  if not ShellExec('runas', ExpandConstant('{sys}\schtasks.exe'), '/delete /tn CopilotButton /f', '',
                   SW_HIDE, ewWaitUntilTerminated, Code) or (Code <> 0) then
    Log('Legacy scheduled task could not be removed.');
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not CloseRunningApp then
    Result := CustomMessage('CloseFailed');
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
    RemoveLegacyTask;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpFinished) and not WizardSilent then begin
    ExtractTemporaryFile('done.wav');
    sndPlaySound(ExpandConstant('{tmp}\done.wav'), SND_ASYNC or SND_NODEFAULT);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    CloseRunningApp;
end;
