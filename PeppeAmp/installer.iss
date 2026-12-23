; Installer Windows di Peppe Amp (Inno Setup)
#ifndef PafVer
  #define PafVer "0"
#endif
#ifndef Arch
  #define Arch "x64"
#endif

[Setup]
AppId={{B3D07E14-9A6C-4E52-8F21-7C5E2A90D4F6}
AppName=Peppe Amp
AppVersion={#PafVer}
AppVerName=Peppe Amp V{#PafVer}
AppPublisher=Giuseppe Madonia
AppCopyright=© 2026 Giuseppe Madonia
VersionInfoCopyright=© 2026 Giuseppe Madonia
SetupIconFile=Resources\icona.ico
DefaultDirName={autopf}\PeppeAmp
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
OutputBaseFilename=PeppeAmp_V{#PafVer}_Windows_{#Arch}_Setup
WizardStyle=modern
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[Files]
Source: "pkg\PeppeAmp.vst3\*"; DestDir: "{commoncf}\VST3\PeppeAmp.vst3"; Flags: recursesubdirs ignoreversion
Source: "pkg\PeppeAmp.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "NOTE_TERZE_PARTI.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Peppe Amp"; Filename: "{app}\PeppeAmp.exe"
Name: "{autodesktop}\Peppe Amp"; Filename: "{app}\PeppeAmp.exe"; Tasks: desktopicon

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf}\VST3\PeppeAmp.vst3"
