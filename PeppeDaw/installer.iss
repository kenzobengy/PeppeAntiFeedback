; Installer Windows di Peppe Daw (Inno Setup)
#ifndef PafVer
  #define PafVer "0"
#endif
#ifndef Arch
  #define Arch "x64"
#endif

[Setup]
AppId={{2B7D4C10-8E3F-4A5B-9C21-7F6E5D4C3B2A}
AppName=Peppe Daw
AppVersion={#PafVer}
AppVerName=Peppe Daw V{#PafVer}
AppPublisher=Peppe
DefaultDirName={autopf}\PeppeDaw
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
OutputBaseFilename=PeppeDaw_V{#PafVer}_Windows_{#Arch}_Setup
WizardStyle=modern
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"

[Tasks]
Name: "desktopicon"; Description: "Crea un collegamento sul desktop"; Flags: unchecked

[Files]
Source: "pkg\PeppeDaw.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Peppe Daw"; Filename: "{app}\PeppeDaw.exe"
Name: "{autodesktop}\Peppe Daw"; Filename: "{app}\PeppeDaw.exe"; Tasks: desktopicon
