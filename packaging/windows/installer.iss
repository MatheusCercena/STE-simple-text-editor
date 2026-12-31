; Inno Setup 6 per-user installer script for Simple Text Editor (Windows x64)
; Requires no administrator privileges (installs to %LOCALAPPDATA%\Programs\Simple Text Editor).
;
; Example invocation:
;   ISCC.exe /DAppVersion=1.0.0 /DStageDir=..\..\dist\windows\simple-text-editor-1.0.0-win64-portable /DOutDir=..\..\dist\windows installer.iss

#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif

#ifndef StageDir
  #define StageDir "..\..\dist\windows\simple-text-editor-" + AppVersion + "-win64-portable"
#endif

#ifndef OutDir
  #define OutDir "..\..\dist\windows"
#endif

#define AppName "Simple Text Editor"
#define AppExeName "simple-text-editor.exe"
#define AppPublisher "Simple Text Editor"

[Setup]
AppId={{8E9F4A52-7D31-4B28-A14E-6E8B42D1C904}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={localappdata}\Programs\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
LicenseFile=..\..\LICENSE
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutDir}
OutputBaseFilename=simple-text-editor-{#AppVersion}-win64-setup
SetupIconFile=simple-text-editor.ico
UninstallDisplayIcon={app}\{#AppExeName}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(AppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
