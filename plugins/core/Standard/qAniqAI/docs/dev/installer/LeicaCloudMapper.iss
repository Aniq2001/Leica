; Leica Cloud Mapper setup for another PC (28 Oct 2026, the user: "copy this to other pc").
; One file that installs the application as it is installed here (C:\CloudCompare\CloudCompare: the program, its plugins
; with the AI, GDAL for GDB files, Qt) and the Microsoft C++ runtime it needs. Nothing of this PC's own goes in it: no
; Gemini key, no settings, no scans or reports (those are in the registry and in Documents, not in the program's folder).
;
; Build:  "C:\Program Files\Inno Setup 7\ISCC.exe" LeicaCloudMapper.iss
;         (or ISCC /DSourceDir=... /DRedist=... /DOutDir=... LeicaCloudMapper.iss)
; Output: Documents\Leica Cloud Mapper\Installer\Leica Cloud Mapper Setup <date>.exe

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
OutputBaseFilename={#AppName} Setup {#Stamp}
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UninstallDisplayIcon={app}\LeicaCloudMapper.exe
WizardStyle=modern

[Tasks]
Name: "desktopicon"; Description: "A shortcut on the desktop"; GroupDescription: "Shortcuts:"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion; Excludes: "*.log,*.tmp,*_backup*,*.bak"
Source: "{#Redist}"; DestDir: "{tmp}"; DestName: "vc_redist.x64.exe"; Flags: deleteafterinstall

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\LeicaCloudMapper.exe"; WorkingDir: "{app}"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\LeicaCloudMapper.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{tmp}\vc_redist.x64.exe"; Parameters: "/install /quiet /norestart"; StatusMsg: "Installing the Microsoft C++ runtime..."; Flags: waituntilterminated
Filename: "{app}\LeicaCloudMapper.exe"; Description: "Start {#AppName}"; Flags: nowait postinstall skipifsilent
