; Installer Windows di Peppe AntiFeedback (Inno Setup)
#ifndef PafVer
  #define PafVer "0"
#endif
#ifndef Arch
  #define Arch "x64"
#endif

[Setup]
AppId={{6C1E8A52-4F3B-4C7A-9E1D-50A1F0B7C9E1}
AppName=Peppe AntiFeedback
AppVersion={#PafVer}
AppVerName=Peppe AntiFeedback V{#PafVer}
AppPublisher=Giuseppe Madonia
AppCopyright=© 2026 Giuseppe Madonia
VersionInfoCopyright=© 2026 Giuseppe Madonia
SetupIconFile=Resources\icona.ico
DefaultDirName={autopf}\PeppeAntiFeedback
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
OutputBaseFilename=PeppeAntiFeedback_V{#PafVer}_Windows_{#Arch}_Setup
WizardStyle=modern
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"

[Tasks]
Name: "desktopicon"; Description: "Crea un collegamento sul desktop"; Flags: unchecked

[Files]
Source: "pkg\PeppeAntiFeedback.vst3\*"; DestDir: "{commoncf}\VST3\PeppeAntiFeedback.vst3"; Flags: recursesubdirs ignoreversion
Source: "pkg\PeppeAntiFeedback.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Peppe AntiFeedback"; Filename: "{app}\PeppeAntiFeedback.exe"
Name: "{autodesktop}\Peppe AntiFeedback"; Filename: "{app}\PeppeAntiFeedback.exe"; Tasks: desktopicon

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf}\VST3\PeppeAntiFeedback.vst3"
