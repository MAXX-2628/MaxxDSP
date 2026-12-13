; MaxxDSP AUX Router installer (Inno Setup 6).
;
; Build the release exe first (cmake -DCMAKE_BUILD_TYPE=Release), then:
;   ISCC.exe /DSourceExe="<path>\maxxdsp_aux_router.exe" installer\MaxxDSP.iss
; The installer is written to installer\Output\MaxxDSP-Setup-<version>.exe.
;
; Installs the router. Add /DDriverDir="<folder with the signed driver package>" to also offer the
; virtual audio device (a "Virtual audio device" task, installed elevated). The task appears only when the
; installer runs for all users (administrator); a per-user install never offers it. Without the driver the
; router captures from the Windows default device instead.

#ifndef SourceExe
  #define SourceExe "..\build\maxxdsp_aux_router.exe"
#endif
#ifndef DevInstExe
  #define DevInstExe "..\build\maxxdsp_devinst.exe"
#endif
#define AppName "MaxxDSP"
#define AppVersion "0.1.0"
#define AppUrl "https://github.com/MAXX-2628/MaxxDSP"

[Setup]
AppId={{6F0C5B1E-3C0A-4B8E-9E57-4D58E4A0D2C1}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=MaxxDSP
AppPublisherURL={#AppUrl}
AppSupportURL={#AppUrl}/issues
AppUpdatesURL={#AppUrl}/releases
AppComments=Splits Windows audio to two outputs: highs to the speakers, bass to the woofer.
AppCopyright=Copyright (C) 2026 MaxxDSP
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\maxxdsp_aux_router.exe
OutputDir=Output
OutputBaseFilename=MaxxDSP-Setup-{#AppVersion}
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; The icon shows on the installer file, in the wizard's title bar and in Add or remove programs.
SetupIconFile=..\assets\logo\maxxdsp.ico
; The wizard's side picture and corner mark are the logo on ink, one file per display scale (100, 125, 150, 200 %).
WizardImageFile=art\wizard-large-100.bmp,art\wizard-large-125.bmp,art\wizard-large-150.bmp,art\wizard-large-200.bmp
WizardSmallImageFile=art\wizard-small-100.bmp,art\wizard-small-125.bmp,art\wizard-small-150.bmp,art\wizard-small-200.bmp
; Properties of MaxxDSP-Setup-*.exe in Explorer.
VersionInfoVersion={#AppVersion}.0
VersionInfoProductName={#AppName}
VersionInfoCompany=MaxxDSP
VersionInfoDescription={#AppName} setup
VersionInfoCopyright=Copyright (C) 2026 MaxxDSP
; The router keeps its settings in %APPDATA%, so a per-user install needs no admin rights.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
SetupLogging=yes

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked
#ifdef DriverDir
Name: "installdriver"; Description: "Install the MaxxDSP &virtual audio device (test-signed: asks for administrator rights, turns on Windows test mode, needs a restart and Secure Boot off)"; GroupDescription: "Virtual audio device (optional):"; Check: IsAdminInstallMode; Flags: unchecked
#endif

[Files]
Source: "{#SourceExe}"; DestDir: "{app}"; Flags: ignoreversion
#ifdef DriverDir
; Only for an all-users (administrator) install: these files are later run elevated, so they must live in a
; folder a standard user cannot write to (Program Files), never in a per-user folder.
Source: "{#DriverDir}\*"; DestDir: "{app}\driver"; Flags: ignoreversion recursesubdirs; Check: IsAdminInstallMode
Source: "{#DevInstExe}"; DestDir: "{app}\driver"; Flags: ignoreversion; Check: IsAdminInstallMode
Source: "..\tools\scripts\install_driver.ps1"; DestDir: "{app}\driver"; Flags: ignoreversion; Check: IsAdminInstallMode
Source: "..\tools\scripts\uninstall_driver.ps1"; DestDir: "{app}\driver"; Flags: ignoreversion; Check: IsAdminInstallMode
#endif

[Icons]
Name: "{group}\MaxxDSP"; Filename: "{app}\maxxdsp_aux_router.exe"
Name: "{group}\Uninstall MaxxDSP"; Filename: "{uninstallexe}"
Name: "{autodesktop}\MaxxDSP"; Filename: "{app}\maxxdsp_aux_router.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\maxxdsp_aux_router.exe"; Description: "Launch MaxxDSP"; Flags: nowait postinstall skipifsilent

#ifdef DriverDir
[UninstallRun]
; Give the Windows default device back before the virtual device disappears, then remove the driver.
Filename: "{app}\maxxdsp_aux_router.exe"; Parameters: "--restore-default"; Flags: runhidden waituntilterminated; RunOnceId: "RestoreDefault"
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\driver\uninstall_driver.ps1"""; Verb: "runas"; Flags: runhidden waituntilterminated shellexec; RunOnceId: "RemoveDriver"; Check: DriverScriptsPresent

[Code]
function DriverScriptsPresent: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\driver\uninstall_driver.ps1'));
end;

// A failed driver install must not fail the app install: tell the user why and carry on.
procedure CurStepChanged(CurStep: TSetupStep);
var
  Rc: Integer;
  LogFile, Reason: String;
  Lines: TArrayOfString;
begin
  if (CurStep = ssPostInstall) and WizardIsTaskSelected('installdriver') then
  begin
    LogFile := ExpandConstant('{tmp}\maxxdsp_driver_install.txt');
    DeleteFile(LogFile);
    if (not ShellExec('runas', 'powershell.exe',
        '-NoProfile -ExecutionPolicy Bypass -File "' + ExpandConstant('{app}\driver\install_driver.ps1') +
        '" -InfPath "' + ExpandConstant('{app}\driver\maxxdsp_vad.inf') + '" -LogFile "' + LogFile + '"',
        '', SW_HIDE, ewWaitUntilTerminated, Rc)) or ((Rc <> 0) and (Rc <> 3010)) then
    begin
      Reason := 'the installer could not be started (administrator rights were declined?)';
      if LoadStringsFromFile(LogFile, Lines) and (GetArrayLength(Lines) > 0) then
        Reason := Lines[0];
      SuppressibleMsgBox('MaxxDSP was installed, but the virtual audio device could not be installed:' + #13#10 + #13#10 +
        Reason + #13#10 + #13#10 +
        'MaxxDSP still works: it will capture the Windows default device instead.',
        mbInformation, MB_OK, IDOK);
    end
    else if Rc = 3010 then
      SuppressibleMsgBox('The virtual audio device is installed. Restart Windows to finish: Windows test mode was turned on ' +
        'so it can load the driver (a "Test Mode" mark appears on the desktop).', mbInformation, MB_OK, IDOK);
  end;
end;
#endif
