; Installer Windows di PalcoDaw Lite (Inno Setup)
; Stesso AppId di Peppe Daw: l'installazione sostituisce Peppe Daw
#ifndef PafVer
  #define PafVer "0"
#endif
#ifndef Arch
  #define Arch "x64"
#endif

[Setup]
AppId={{2B7D4C10-8E3F-4A5B-9C21-7F6E5D4C3B2A}
AppName=PalcoDaw Lite
AppVersion={#PafVer}
AppVerName=PalcoDaw Lite V{#PafVer}
AppPublisher=Giuseppe Madonia
AppComments=Un'idea di Giuseppe Madonia
VersionInfoCompany=Giuseppe Madonia
VersionInfoDescription=PalcoDaw Lite - un'idea di Giuseppe Madonia
DefaultDirName={autopf}\PalcoDawLite
UsePreviousAppDir=no
DisableProgramGroupPage=yes
DisableDirPage=yes
#if Arch == "x64"
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#elif Arch == "ARM64"
ArchitecturesAllowed=arm64
ArchitecturesInstallIn64BitMode=arm64
#endif
PrivilegesRequired=admin
OutputDir=.
OutputBaseFilename=PalcoDawLite_V{#PafVer}_Windows_{#Arch}_Setup
UninstallDisplayName=PalcoDaw Lite
WizardStyle=modern
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"

[Tasks]
Name: "desktopicon"; Description: "Crea un collegamento sul desktop"; Flags: unchecked

[InstallDelete]
; toglie Peppe Daw (i progetti e le registrazioni restano dove sono)
Type: files; Name: "{autopf}\PeppeDaw\PeppeDaw.exe"
Type: dirifempty; Name: "{autopf}\PeppeDaw"
Type: files; Name: "{autoprograms}\Peppe Daw.lnk"
Type: files; Name: "{autodesktop}\Peppe Daw.lnk"

[Files]
Source: "pkg\PalcoDawLite.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\PalcoDaw Lite"; Filename: "{app}\PalcoDawLite.exe"; Comment: "Un'idea di Giuseppe Madonia"
Name: "{autodesktop}\PalcoDaw Lite"; Filename: "{app}\PalcoDawLite.exe"; Tasks: desktopicon
