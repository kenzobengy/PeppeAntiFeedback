; Installer Windows di Peppe AntiFeedback (Inno Setup)
#ifndef PafVer
  #define PafVer "0"
#endif

[Setup]
AppId={{6C1E8A52-4F3B-4C7A-9E1D-50A1F0B7C9E1}
AppName=Peppe AntiFeedback
AppVersion={#PafVer}
AppVerName=Peppe AntiFeedback V{#PafVer}
AppPublisher=Peppe
DefaultDirName={autopf}\PeppeAntiFeedback
DisableProgramGroupPage=yes
DisableDirPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=.
OutputBaseFilename=PeppeAntiFeedback_V{#PafVer}_Windows_Setup
WizardStyle=modern
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"

[Tasks]
Name: "desktopicon"; Description: "Crea un collegamento sul desktop"; Flags: unchecked

[Files]
Source: "pkg\PeppeAntiFeedback.vst3\*"; DestDir: "{commoncf64}\VST3\PeppeAntiFeedback.vst3"; Flags: recursesubdirs ignoreversion
Source: "pkg\PeppeAntiFeedback.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Peppe AntiFeedback"; Filename: "{app}\PeppeAntiFeedback.exe"
Name: "{autodesktop}\Peppe AntiFeedback"; Filename: "{app}\PeppeAntiFeedback.exe"; Tasks: desktopicon

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\PeppeAntiFeedback.vst3"
