; Mateo DAW - Inno Setup installer script
#define AppName "Mateo DAW"
#define AppVersion "0.1.0"
#define AppExe "Mateo DAW.exe"

[Setup]
AppId={{8F2A6C1E-4B7D-4E3A-9C55-6D1B2E7A9F10}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Mateo
DefaultDirName={autopf}\Mateo DAW
DefaultGroupName=Mateo DAW
OutputDir=installer
OutputBaseFilename=MateoDAW_Setup_{#AppVersion}
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
ChangesAssociations=yes
UninstallDisplayIcon={app}\{#AppExe}

[Languages]
Name: "polish"; MessagesFile: "compiler:Languages\Polish.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "assoc"; Description: "Open .mdaw projects with Mateo DAW"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "build\MateoDAW_artefacts\Release\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
; optional: put your own .vst3 plugins into a "plugins" folder in the repository to install them too
Source: "plugins\*"; DestDir: "{commoncf64}\VST3"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

[Icons]
Name: "{group}\Mateo DAW"; Filename: "{app}\{#AppExe}"
Name: "{group}\{cm:UninstallProgram,Mateo DAW}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Mateo DAW"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.mdaw"; ValueType: string; ValueName: ""; ValueData: "MateoDAW.Project"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\MateoDAW.Project"; ValueType: string; ValueName: ""; ValueData: "Mateo DAW Project"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\MateoDAW.Project\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe},0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\MateoDAW.Project\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""; Tasks: assoc

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,Mateo DAW}"; Flags: nowait postinstall skipifsilent
