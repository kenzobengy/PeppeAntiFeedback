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
AppCopyright=© 2026 Giuseppe Madonia
VersionInfoCopyright=© 2026 Giuseppe Madonia
SetupIconFile=Resources\icona.ico
UninstallDisplayIcon={app}\PalcoDawLite.exe
VersionInfoCompany=Giuseppe Madonia
VersionInfoDescription=PalcoDaw Lite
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
ChangesAssociations=yes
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
Name: "{autoprograms}\PalcoDaw Lite"; Filename: "{app}\PalcoDawLite.exe"
Name: "{autodesktop}\PalcoDaw Lite"; Filename: "{app}\PalcoDawLite.exe"; Tasks: desktopicon

; doppio clic su un progetto .pdaw: si apre in PalcoDaw Lite
[Registry]
Root: HKLM; Subkey: "Software\Classes\.pdaw"; ValueType: string; ValueName: ""; ValueData: "PalcoDawLite.Progetto"; Flags: uninsdeletevalue
Root: HKLM; Subkey: "Software\Classes\PalcoDawLite.Progetto"; ValueType: string; ValueName: ""; ValueData: "Progetto PalcoDaw Lite"; Flags: uninsdeletekey
Root: HKLM; Subkey: "Software\Classes\PalcoDawLite.Progetto\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\PalcoDawLite.exe,0"
Root: HKLM; Subkey: "Software\Classes\PalcoDawLite.Progetto\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\PalcoDawLite.exe"" ""%1"""

; telecomando Wi-Fi: Windows deve lasciar entrare i tablet della rete locale
[Run]
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall delete rule name=""PalcoDaw Lite"""; Flags: runhidden
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall add rule name=""PalcoDaw Lite"" dir=in action=allow program=""{app}\PalcoDawLite.exe"" protocol=TCP remoteip=localsubnet profile=any enable=yes"; Flags: runhidden

[UninstallRun]
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall delete rule name=""PalcoDaw Lite"""; Flags: runhidden; RunOnceId: "FirewallPalcoDaw"
