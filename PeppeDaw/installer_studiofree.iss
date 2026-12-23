; Installer Windows di PalcoDawLite - StudioFree (Inno Setup)
; Programma separato: non tocca PalcoDaw Lite
#ifndef PafVer
  #define PafVer "0"
#endif
#ifndef Arch
  #define Arch "x64"
#endif

[Setup]
AppId={{6E1F0B52-3C94-4D7A-A8E6-51D0C2B79F43}
AppName=PalcoDawLite - StudioFree
AppVersion={#PafVer}
AppVerName=PalcoDawLite - StudioFree V{#PafVer}
AppPublisher=Giuseppe Madonia
AppCopyright=© 2026 Giuseppe Madonia
VersionInfoCopyright=© 2026 Giuseppe Madonia
SetupIconFile=Resources\icona.ico
UninstallDisplayIcon={app}\PalcoDawLite-StudioFree.exe
VersionInfoCompany=Giuseppe Madonia
VersionInfoDescription=PalcoDawLite - StudioFree
DefaultDirName={autopf}\PalcoDawLite-StudioFree
UsePreviousAppDir=no
DisableProgramGroupPage=yes
DisableDirPage=yes
ShowLanguageDialog=auto
#if Arch == "x64"
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#elif Arch == "ARM64"
ArchitecturesAllowed=arm64
ArchitecturesInstallIn64BitMode=arm64
#endif
PrivilegesRequired=admin
OutputDir=.
OutputBaseFilename=PalcoDawLite-StudioFree_V{#PafVer}_Windows_{#Arch}_Setup
UninstallDisplayName=PalcoDawLite - StudioFree
WizardStyle=modern
ChangesAssociations=yes
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"

[CustomMessages]
en.desk=Create a desktop shortcut
it.desk=Crea un collegamento sul desktop

[Tasks]
Name: "desktopicon"; Description: "{cm:desk}"; Flags: unchecked

[Files]
Source: "pkg\PalcoDawLite-StudioFree.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\PalcoDawLite - StudioFree"; Filename: "{app}\PalcoDawLite-StudioFree.exe"
Name: "{autodesktop}\PalcoDawLite - StudioFree"; Filename: "{app}\PalcoDawLite-StudioFree.exe"; Tasks: desktopicon

; doppio clic su un progetto .pdaw: si apre qui solo se non c'e gia PalcoDaw Lite
[Registry]
Root: HKLM; Subkey: "Software\Classes\.pdaw"; ValueType: string; ValueName: ""; ValueData: "PalcoDawLite-StudioFree.Progetto"; Flags: uninsdeletevalue; Check: PdawLibero
Root: HKLM; Subkey: "Software\Classes\PalcoDawLite-StudioFree.Progetto"; ValueType: string; ValueName: ""; ValueData: "Progetto PalcoDawLite - StudioFree"; Flags: uninsdeletekey
Root: HKLM; Subkey: "Software\Classes\PalcoDawLite-StudioFree.Progetto\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\PalcoDawLite-StudioFree.exe,0"
Root: HKLM; Subkey: "Software\Classes\PalcoDawLite-StudioFree.Progetto\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\PalcoDawLite-StudioFree.exe"" ""%1"""

[Code]
// i progetti .pdaw restano a PalcoDaw Lite, se e installato
function PdawLibero: Boolean;
var v: String;
begin
  Result := not RegQueryStringValue (HKLM, 'Software\Classes\.pdaw', '', v) or (v = '') or (v = 'PalcoDawLite-StudioFree.Progetto');
end;
