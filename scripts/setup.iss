; Installer of JamesDSP for Windows (Inno Setup 6.3 or later). GitHub builds it:
;   ISCC /DAppVersion=0.1.2 /DSource=C:\...\build\dist\JamesDSP /OC:\...\out scripts\setup.iss
; For this user, without administrator permission, in the same folder that the
; install script of 0.1.0 used, so it also updates that one.
#ifndef AppVersion
  #error Pass /DAppVersion
#endif
#ifndef Source
  #error Pass /DSource
#endif

[Setup]
AppId={{5D0A3C1E-7B42-4E8F-9C36-2F1A8B6D4E90}
AppName=JamesDSP
AppVersion={#AppVersion}
AppVerName=JamesDSP {#AppVersion}
AppPublisher=JamesDSP for Windows (GPL-3.0)
AppPublisherURL=https://github.com/the-cave-dweller/jamesdsp-windows
AppSupportURL=https://github.com/the-cave-dweller/jamesdsp-windows/issues
VersionInfoVersion={#AppVersion}
DefaultDirName={localappdata}\Programs\JamesDSP
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.19041
OutputBaseFilename=JamesDSP-{#AppVersion}-windows-x64-setup
SetupIconFile=..\app\res\app.ico
UninstallDisplayIcon={app}\JamesDSP.exe
UninstallDisplayName=JamesDSP
WizardStyle=modern
Compression=lzma2
SolidCompression=yes
; The program is closed by asking it, so that it gives the default output back.
CloseApplications=no

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"

[CustomMessages]
en.EffectNotRemoved=The effect could not be removed from the outputs (error %1). Nothing was changed.
es.EffectNotRemoved=No se pudo quitar el efecto de las salidas (error %1). No se cambió nada.
en.RemovingEffect=JamesDSP has its effect in some output. Windows will ask for permission to take it out.
es.RemovingEffect=JamesDSP tiene su efecto en alguna salida. Windows va a pedir permiso para quitarlo.
en.StillOpen=JamesDSP is still open. Close it from its icon next to the clock (Quit) and try again.
es.StillOpen=JamesDSP sigue abierto. Ciérralo desde su icono junto al reloj (Salir) y vuelve a intentarlo.
en.SettingsStay=Your settings stay in %1 and %2.
es.SettingsStay=Tus ajustes siguen en %1 y %2.

[InstallDelete]
; Files of an older version that no longer exist, and the install script of 0.1.0.
Type: filesandordirs; Name: "{app}\ui"
Type: filesandordirs; Name: "{app}\assets"
Type: files; Name: "{app}\install.cmd"
Type: files; Name: "{app}\install.ps1"

[Files]
Source: "{#Source}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{userprograms}\JamesDSP"; Filename: "{app}\JamesDSP.exe"; WorkingDir: "{app}"

[Registry]
; The entry that the install script of 0.1.0 made in "Installed apps".
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Uninstall\JamesDSP"; Flags: deletekey dontcreatekey

[Run]
Filename: "{app}\JamesDSP.exe"; Description: "{cm:LaunchProgram,JamesDSP}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: filesandordirs; Name: "{app}"
; Cache of the window.
Type: filesandordirs; Name: "{localappdata}\JamesDSP"

[Code]
// A program that runs cannot be opened for writing.
function ProgramOpen(): Boolean;
var
  Name: String;
  Stream: TFileStream;
begin
  Result := False;
  Name := ExpandConstant('{app}\JamesDSP.exe');
  if not FileExists(Name) then
    Exit;
  try
    Stream := TFileStream.Create(Name, fmOpenReadWrite or fmShareExclusive);
    Stream.Free;
  except
    Result := True;
  end;
end;

// Asks the program to leave, so that it gives the default output back.
// False when it is still there: nothing may be changed then, or the folder
// would be left with half of the files.
function QuitProgram(): Boolean;
var
  Code, Tries: Integer;
begin
  if FileExists(ExpandConstant('{app}\JamesDSP.exe')) then
    Exec(ExpandConstant('{app}\JamesDSP.exe'), '--quit', '', SW_HIDE, ewWaitUntilTerminated, Code);
  for Tries := 1 to 20 do
  begin
    if not ProgramOpen() then
      Break;
    Sleep(250);
  end;
  Result := not ProgramOpen();
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not QuitProgram() then
    Result := CustomMessage('StillOpen');
end;

// Errors use SuppressibleMsgBox: a silent uninstall must not wait for somebody
// to answer a message that nobody sees.
// The effect lives in the audio service: it has to leave the outputs before
// the program that knows how to take it out is deleted.
function InitializeUninstall(): Boolean;
var
  Code: Integer;
begin
  Result := True;
  if not QuitProgram() then
  begin
    SuppressibleMsgBox(CustomMessage('StillOpen'), mbError, MB_OK, IDOK);
    Result := False;
    Exit;
  end;
  if RegKeyExists(HKLM, 'SOFTWARE\JamesDSP') then
  begin
    if not UninstallSilent() then
      MsgBox(CustomMessage('RemovingEffect'), mbInformation, MB_OK);
    Code := -1;
    if not ShellExec('runas', ExpandConstant('{app}\JamesDSP.exe'), '--apo-remove all', '', SW_HIDE, ewWaitUntilTerminated, Code)
       or (Code <> 0) then
    begin
      SuppressibleMsgBox(FmtMessage(CustomMessage('EffectNotRemoved'), [IntToStr(Code)]), mbError, MB_OK, IDOK);
      Result := False;
    end;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'JamesDSP');
  if (CurUninstallStep = usPostUninstall) and not UninstallSilent() then
    MsgBox(FmtMessage(CustomMessage('SettingsStay'), [ExpandConstant('{userappdata}\JamesDSP'), ExpandConstant('{commonappdata}\JamesDSP')]),
           mbInformation, MB_OK);
end;
