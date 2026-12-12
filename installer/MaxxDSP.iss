; MaxxDSP AUX Router installer (Inno Setup 6).
;
; Build the release exe first (cmake -DCMAKE_BUILD_TYPE=Release), then:
;   ISCC.exe /DSourceExe="<path>\maxxdsp_aux_router.exe" installer\MaxxDSP.iss
; The installer is written to installer\Output\MaxxDSP-Setup-<version>.exe.
;
; Installs only the router. The virtual audio driver in src/driver is staging only and is not
; installed here; without it the router captures from the Windows default device instead.

#ifndef SourceExe
  #define SourceExe "..\build\maxxdsp_aux_router.exe"
#endif
#define AppName "MaxxDSP"
#define AppVersion "0.1.0"

[Setup]
AppId={{6F0C5B1E-3C0A-4B8E-9E57-4D58E4A0D2C1}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=MaxxDSP
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
UninstallDisplayIcon={app}\maxxdsp_aux_router.exe
OutputDir=Output
OutputBaseFilename=MaxxDSP-Setup-{#AppVersion}
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; The router keeps its settings in %APPDATA%, so a per-user install needs no admin rights.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
WizardStyle=modern
CloseApplications=yes

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Files]
Source: "{#SourceExe}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\MaxxDSP"; Filename: "{app}\maxxdsp_aux_router.exe"
Name: "{group}\Uninstall MaxxDSP"; Filename: "{uninstallexe}"
Name: "{autodesktop}\MaxxDSP"; Filename: "{app}\maxxdsp_aux_router.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\maxxdsp_aux_router.exe"; Description: "Launch MaxxDSP"; Flags: nowait postinstall skipifsilent
