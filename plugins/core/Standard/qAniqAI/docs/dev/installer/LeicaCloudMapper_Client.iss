; Leica Cloud Mapper — Outside Client Setup (Dongle Protected)
; Dedicated installer for external users that requires the ROCKEY4ND dongle key to run.
; Leaves the developer / internal setup completely untouched.
;
; Build:  "C:\Program Files\Inno Setup 7\ISCC.exe" LeicaCloudMapper_Client.iss
; Output: Documents\Leica Cloud Mapper\Installer\Leica Cloud Mapper Setup (Client-Dongle) <date>.exe

#ifndef SourceDir
  #define SourceDir "C:\CloudCompare\CloudCompare"
#endif
#ifndef Redist
  #define Redist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Redist\MSVC\v143\vc_redist.x64.exe"
#endif
#ifndef OutDir
  #define OutDir GetEnv("USERPROFILE") + "\Documents\Leica Cloud Mapper\Installer"
#endif
#define AppName "Leica Cloud Mapper"
#define Stamp GetDateTimeString('yyyy-mm-dd', '-', ':')

[Setup]
AppId={{BD890B8A-4879-40CE-B875-B390FA0BD46A}
AppName={#AppName}
AppVersion=2.14 ({#Stamp})
AppVerName={#AppName} ({#Stamp})
AppPublisher=Leica Cloud Mapper
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
OutputDir={#OutDir}
OutputBaseFilename={#AppName} Setup (Client-Dongle) {#Stamp}
SetupIconFile=leica_app.ico
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UninstallDisplayIcon={app}\LeicaCloudMapperLauncher.exe
WizardStyle=modern

[Tasks]
Name: "desktopicon"; Description: "A shortcut on the desktop"; GroupDescription: "Shortcuts:"

[Files]
; LeicaCloudMapper.exe is excluded — users must use LeicaCloudMapperLauncher.exe (dongle-protected).
; The real application is shipped as LeicaCloudMapper_Core.exe so it cannot be run directly.
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion; Excludes: "*.log,*.tmp,*_backup*,*.bak,LeicaCloudMapper.exe"
Source: "{#Redist}"; DestDir: "{tmp}"; DestName: "vc_redist.x64.exe"; Flags: deleteafterinstall

[Icons]
; Both shortcuts use the icon embedded inside the launcher exe
Name: "{group}\{#AppName}"; Filename: "{app}\LeicaCloudMapperLauncher.exe"; WorkingDir: "{app}"; IconFilename: "{app}\LeicaCloudMapperLauncher.exe"
Name: "{group}\Check License Dongle"; Filename: "{app}\DongleChecker.exe"; WorkingDir: "{app}"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\LeicaCloudMapperLauncher.exe"; WorkingDir: "{app}"; IconFilename: "{app}\LeicaCloudMapperLauncher.exe"; Tasks: desktopicon

[Run]
Filename: "{tmp}\vc_redist.x64.exe"; Parameters: "/install /quiet /norestart"; StatusMsg: "Installing the Microsoft C++ runtime..."; Flags: waituntilterminated
Filename: "{app}\LeicaCloudMapperLauncher.exe"; Description: "Start {#AppName}"; Flags: nowait postinstall skipifsilent
