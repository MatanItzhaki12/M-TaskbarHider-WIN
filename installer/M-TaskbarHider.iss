; Inno Setup script for M-TaskbarHider.
;
; Build (from the repository root, after building the EXE):
;   ISCC /DAppVersion=1.0.0 /DSourceExe=build\Release\M-TaskbarHider.exe installer\M-TaskbarHider.iss
;
; Installs per user by default (no admin rights). The user can choose
; "install for all users" in the first dialog, which needs admin rights.
;
; The app's built-in updater runs this setup as:
;   /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /UPDATE=1 /CURRENTUSER|/ALLUSERS /DIR="<current folder>"
; With /UPDATE=1 the startup choice is left alone and the app is started again.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceExe
  #define SourceExe "..\build\Release\M-TaskbarHider.exe"
#endif

#define AppName       "M-TaskbarHider"
#define AppExeName    "M-TaskbarHider.exe"
#define AppPublisher  "Matan Itzhaki"
#define AppUrl        "https://github.com/MatanItzhaki12/M-TaskbarHider-WIN"

[Setup]
; Never change AppId: it is how upgrades and uninstalls find the installation.
AppId={{B6F3D7A2-5C4E-4E8B-9A1F-3D2C7E6B9A41}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppUrl}
AppSupportURL={#AppUrl}/issues
AppUpdatesURL={#AppUrl}/releases
AppCopyright=Copyright (c) 2026 {#AppPublisher}
VersionInfoVersion={#AppVersion}
VersionInfoDescription={#AppName} Setup
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=commandline dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir=..\dist
OutputBaseFilename={#AppName}-Setup-{#AppVersion}
SetupIconFile=..\res\icons\app.ico
UninstallDisplayIcon={app}\{#AppExeName}
UninstallDisplayName={#AppName}
WizardStyle=modern
WizardImageFile=wizard-large-100.bmp,wizard-large-200.bmp
WizardSmallImageFile=wizard-small-100.bmp,wizard-small-200.bmp
LicenseFile=..\LICENSE
Compression=lzma2/max
SolidCompression=yes
; The running app is closed through "--exit" (see [Code]), which also
; restores its taskbars; Restart Manager is not needed.
CloseApplications=no
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "startup"; Description: "Start {#AppName} automatically when I sign in to Windows"; GroupDescription: "Startup:"
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Comment: "Hide or auto-hide the taskbar on selected monitors"
Name: "{autoprograms}\{#AppName} - Restore all taskbars"; Filename: "{app}\{#AppExeName}"; Parameters: "--restore"; Comment: "Emergency: show every taskbar again"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExeName}"; Parameters: "--startup on"; Tasks: startup; Check: not IsUpdate; Flags: runhidden waituntilterminated; StatusMsg: "Setting up automatic start..."
Filename: "{app}\{#AppExeName}"; Parameters: "--startup off"; Tasks: not startup; Check: not IsUpdate; Flags: runhidden waituntilterminated; StatusMsg: "Updating startup settings..."
Filename: "{app}\{#AppExeName}"; Description: "Launch {#AppName} now"; Flags: nowait postinstall skipifsilent
; Automatic update: start the new version again, as the signed-in user.
Filename: "{app}\{#AppExeName}"; Parameters: "--autostart"; Check: IsUpdate; Flags: nowait runasoriginaluser

[UninstallRun]
Filename: "{app}\{#AppExeName}"; Parameters: "--exit"; Flags: runhidden waituntilterminated; RunOnceId: "ExitApp"
Filename: "{app}\{#AppExeName}"; Parameters: "--startup off"; Flags: runhidden waituntilterminated; RunOnceId: "DisableStartup"
Filename: "{app}\{#AppExeName}"; Parameters: "--restore"; Flags: runhidden waituntilterminated; RunOnceId: "RestoreTaskbars"

[Code]
// True when started by the app's own updater (/UPDATE=1).
function IsUpdate: Boolean;
begin
  Result := ExpandConstant('{param:UPDATE|0}') = '1';
end;

// Close any running copy (installed or portable) before files are replaced.
// "--exit" makes it restore every taskbar it hid and quit cleanly.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
begin
  ExtractTemporaryFile('{#AppExeName}');
  Exec(ExpandConstant('{tmp}\{#AppExeName}'), '--exit', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Sleep(400); // let the watchdog companion process finish too
  Result := '';
end;

// Offer to remove the user's settings when uninstalling interactively.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  SettingsDir: String;
begin
  if CurUninstallStep = usPostUninstall then
  begin
    SettingsDir := ExpandConstant('{userappdata}\{#AppName}');
    if DirExists(SettingsDir) and not UninstallSilent then
      if MsgBox('Also delete your M-TaskbarHider settings?' + #13#10 + SettingsDir,
                mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
        DelTree(SettingsDir, True, True, True);
  end;
end;
