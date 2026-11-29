; Instalador do Milion para Windows (Inno Setup 6).
; O CI compila com:  iscc /DVersao=1.0.0 /DBuild=..\..\build installer\windows\Milion.iss
#ifndef Versao
  #define Versao "0.0.0"
#endif
#ifndef Build
  #define Build "..\..\build"
#endif
#define Art Build + "\Milion_artefacts\Release"

[Setup]
AppId={{6F1C2A7E-4B0D-4E7A-9C51-8A3E2D9B1F40}
AppName=Milion
AppVersion={#Versao}
AppPublisher=Milion Audio
AppPublisherURL=https://github.com/ilionroot/milion
DefaultDirName={autopf}\Milion
DefaultGroupName=Milion
DisableProgramGroupPage=yes
LicenseFile=..\..\LICENSE
OutputDir=..\..\dist
OutputBaseFilename=Milion-{#Versao}-Windows-x64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Milion

[Languages]
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[Types]
Name: "completa"; Description: "Plugin VST3 e app independente"
Name: "personalizada"; Description: "Escolher o que instalar"; Flags: iscustom

[Components]
Name: "vst3"; Description: "Plugin VST3 (REAPER, Ableton, FL Studio, Studio One, Cubase...)"; Types: completa personalizada
Name: "app"; Description: "App independente (usa o microfone direto, sem DAW)"; Types: completa personalizada

[Files]
Source: "{#Art}\VST3\Milion.vst3\*"; DestDir: "{commoncf64}\VST3\Milion.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Art}\Standalone\Milion.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion

[Icons]
Name: "{group}\Milion"; Filename: "{app}\Milion.exe"; Components: app
Name: "{autodesktop}\Milion"; Filename: "{app}\Milion.exe"; Components: app; Tasks: atalho

[Tasks]
Name: "atalho"; Description: "Criar atalho na área de trabalho"; Components: app; Flags: unchecked

[Run]
Filename: "{app}\Milion.exe"; Description: "Abrir o Milion agora"; Components: app; Flags: nowait postinstall skipifsilent
