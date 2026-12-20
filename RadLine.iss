; Inno Setup script for RadLine's installer, RadLineSetup.exe.
; Package.proj (package.bat) builds it after staging the package, if Inno Setup 6 is installed.
; By hand, after package.bat:
;   iscc RadLine.iss                          from Bin\Package\Release\
;   iscc /DConfiguration=Debug RadLine.iss    from Bin\Package\Debug\
;
; It installs the package as it is (the scripts, and AMD64\ and x86\ with each build's binaries)
; for the current user, to %APPDATA%\Radsoft\RadLine as the README describes: no admin rights needed.
; The "autorun" task adds RadLineInject.exe to cmd's AutoRun (HKCU), so RadLine loads in every cmd.

#ifndef Configuration
  #define Configuration "Release"
#endif
#define StageDir AddBackslash(SourcePath) + "Bin\Package\" + Configuration
#if !FileExists(StageDir + "\AMD64\RadLine.dll") || !FileExists(StageDir + "\x86\RadLine.dll")
  #error Package both builds first (package.bat): the installer is made from Bin\Package\<Configuration>
#endif
#ifndef AppVersion
  #define AppVersion GetVersionNumbersString(StageDir + "\AMD64\RadLine.dll")
#endif
; The version as people see it, e.g. "0.3.0.0 beta": AppVersion stays numbers, to compare with an installed one
#ifndef AppTextVersion
  #define AppTextVersion GetStringFileInfo(StageDir + "\AMD64\RadLine.dll", "ProductVersion")
#endif
#define AppGuid "E9C08D25-D95F-4BC6-8AFD-4AA165E1E4DD"
#ifndef SetupName
  #define SetupName "RadLineSetup"
#endif

[Setup]
AppId={{{#AppGuid}}
AppName=RadLine
AppVersion={#AppVersion}
AppVerName=RadLine {#AppTextVersion}
AppPublisher=RadSoft
AppPublisherURL=https://github.com/RadAd/RadLine
AppSupportURL=https://github.com/RadAd/RadLine/issues
AppUpdatesURL=https://github.com/RadAd/RadLine/releases
VersionInfoVersion={#AppVersion}
VersionInfoTextVersion={#AppTextVersion}
VersionInfoProductTextVersion={#AppTextVersion}
DefaultDirName={userappdata}\Radsoft\RadLine
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir={#SourcePath}
OutputBaseFilename={#SetupName}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=RadLine
; Open cmd windows have RadLine.dll loaded: they aren't closed, the DLLs are moved aside instead (see MoveAside)
CloseApplications=no
RestartApplications=no

[Tasks]
Name: autorun; Description: "Load RadLine in every cmd window (adds it to cmd's AutoRun)"

[InstallDelete]
; Left by a zip install from before: RLoadDll.exe is now RadLineInject.exe, which runs without InjectRadLine.bat
Type: files; Name: "{app}\AMD64\RLoadDll.exe"
Type: files; Name: "{app}\x86\RLoadDll.exe"
Type: files; Name: "{app}\InjectRadLine.bat"

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Run]
Filename: "{app}\README.md"; Description: "View the README"; Flags: postinstall shellexec skipifsilent unchecked nowait

[Code]
const
  CmdKey = 'Software\Microsoft\Command Processor';

// What goes in cmd's AutoRun: RadLineInject.exe from the folder for the kind of cmd, which cmd expands
// %PROCESSOR_ARCHITECTURE% to (AMD64, or x86 in a 32-bit cmd). "if exist": nothing happens if RadLine is removed
// some other way; with no build for the cmd (ARM64), cmd says it can't find RadLineInject.exe.
// In brackets: an "if" takes the rest of the line as what it runs, so without them a command added after this
// one would only run when RadLine's folder exists.
function AutoRunCommand: String;
begin
  Result := '(if exist "' + ExpandConstant('{app}') + '\" "' + ExpandConstant('{app}') + '\%PROCESSOR_ARCHITECTURE%\RadLineInject.exe")';
end;

// Add RadLine's command to cmd's AutoRun, or take it out (Add = False), joined to any other commands there by " & ".
// It goes first, before the others: one of those can be an "if" (yours, or Clink's), which would take RadLine's
// command as part of what it runs if RadLine's came after it. The others are left as they are.
procedure UpdateAutoRun(Add: Boolean);
var
  Value, Command: String;
begin
  Command := AutoRunCommand;
  if not RegQueryStringValue(HKCU, CmdKey, 'AutoRun', Value) then
    Value := '';
  Log('AutoRun was: ' + Value);
  StringChangeEx(Value, ' & ' + Command, '', True);
  StringChangeEx(Value, Command + ' & ', '', True);
  if Value = Command then
    Value := '';
  if Add then
  begin
    if Value = '' then
      Value := Command
    else
      Value := Command + ' & ' + Value;
  end;
  Log('AutoRun now: ' + Value);
  if Value = '' then
    RegDeleteValue(HKCU, CmdKey, 'AutoRun')
  else if not RegWriteStringValue(HKCU, CmdKey, 'AutoRun', Value) then
    Log('Could not write AutoRun');
end;

// RadLine.dll and the DLLs it loads are in use in every cmd window that has RadLine loaded, so they can't be
// replaced or deleted. A DLL in use can be renamed though: move it out of the way, to the temp folder
// (or beside itself, if that's on another drive). Open cmd windows keep using the old one until they close.
procedure MoveAside(FileName: String);
var
  Unique, Target: String;
begin
  if not FileExists(FileName) or DeleteFile(FileName) then
    Exit;
  Unique := GetDateTimeString('yyyymmddhhnnss', #0, #0) + '-' + IntToStr(Random(1000000));
  Target := AddBackslash(GetTempDir) + 'RadLine-' + Unique + '-' + ExtractFileName(FileName) + '.old';
  if RenameFile(FileName, Target) then
    Exit;
  Target := FileName + '.' + Unique + '.old';
  if not RenameFile(FileName, Target) then
    Log('Could not move aside ' + FileName);
end;

// Moved aside by an earlier install or uninstall: delete the ones no longer in use.
// A cmd window still using one keeps it, until the next install.
procedure DeleteOld(Dir, Pattern: String);
var
  FindRec: TFindRec;
begin
  if FindFirst(Dir + '\' + Pattern, FindRec) then
  try
    repeat
      DeleteFile(Dir + '\' + FindRec.Name);
    until not FindNext(FindRec);
  finally
    FindClose(FindRec);
  end;
end;

procedure MoveAsideBinaries;
var
  Archs, Names: TArrayOfString;
  A, N: Integer;
  Dir: String;
begin
  SetArrayLength(Archs, 2);
  Archs[0] := 'AMD64';
  Archs[1] := 'x86';
  SetArrayLength(Names, 4);
  Names[0] := 'RadLine.dll';
  Names[1] := 'Lua54.dll';
  Names[2] := 'lrwin32.dll';
  Names[3] := 'RadLineInject.exe';
  DeleteOld(RemoveBackslash(GetTempDir), 'RadLine-*.old');
  for A := 0 to GetArrayLength(Archs) - 1 do
  begin
    Dir := ExpandConstant('{app}') + '\' + Archs[A];
    DeleteOld(Dir, '*.old');
    for N := 0 to GetArrayLength(Names) - 1 do
      MoveAside(Dir + '\' + Names[N]);
  end;
end;

// Inno Setup's key for RadLine's entry in installed apps: the AppId, which has braces round the GUID, and _is1.
// The '{' is separate: ISPP reads "{{#" as an escaped "{#".
function UninstallKey: String;
begin
  Result := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\' + '{' + '{#AppGuid}' + '}_is1';
end;

// The version of RadLine installed already, from its entry in installed apps, or '' if there is none.
// Installed for this user (HKCU), as this installer does, or for all users by some other means (HKLM).
function InstalledVersion: String;
begin
  if not RegQueryStringValue(HKCU, UninstallKey, 'DisplayVersion', Result) then
    if not RegQueryStringValue(HKLM, UninstallKey, 'DisplayVersion', Result) then
      Result := '';
end;

// Don't install over a newer version without asking. The question defaults to No, which a silent
// install (/SUPPRESSMSGBOXES) takes: it stops with exit code 1, so a script can't downgrade by accident.
// The same version, an older one or one whose version can't be read is installed over without asking.
function InitializeSetup: Boolean;
var
  Installed: String;
  InstalledPacked, NewPacked: Int64;
begin
  Result := True;
  Installed := InstalledVersion;
  if (Installed = '') or not StrToVersion(Installed, InstalledPacked) or not StrToVersion('{#AppVersion}', NewPacked) then
    Exit;
  if ComparePackedVersion(InstalledPacked, NewPacked) > 0 then
  begin
    Log('Newer version installed: ' + Installed);
    Result := SuppressibleMsgBox('RadLine ' + Installed + ' is already installed, which is newer than ' + '{#AppVersion}' + '.'
      + #13#10#13#10 + 'Install the older version over it?', mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
    MoveAsideBinaries
  else if CurStep = ssPostInstall then
    UpdateAutoRun(WizardIsTaskSelected('autorun'));
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    UpdateAutoRun(False);
    MoveAsideBinaries;
  end;
end;
