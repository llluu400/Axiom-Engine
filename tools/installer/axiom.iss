; Axiom Engine Inno Setup 6 安装器（M10，可选）。
; 由 tools/package.ps1 -Installer 调用：
;   ISCC /DMyAppVersion=0.1.0 /DStageDir=<abs> /O<dist> /Faxiom-mvp-0.1.0-setup axiom.iss
; 安装目录：{autopf}\Axiom。用户配置保留在 %LOCALAPPDATA%\Axiom，可手动删除。

#ifndef MyAppVersion
  #define MyAppVersion "0.1.0"
#endif
#ifndef StageDir
  #define StageDir "..\..\dist\axiom-mvp-0.1.0"
#endif

[Setup]
AppId={{8C6D2B7A-3B2E-4F2A-9C1D-A1B2C3D4E5F6}
AppName=Axiom Engine
AppVersion={#MyAppVersion}
AppPublisher=Axiom Engine
AppPublisherURL=https://example.invalid/axiom
DefaultDirName={autopf}\Axiom
DefaultGroupName=Axiom Engine
DisableProgramGroupPage=yes
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=.
OutputBaseFilename=axiom-mvp-{#MyAppVersion}-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
UninstallDisplayIcon={app}\axiom_editor.exe
SetupIconFile=..\..\assets\icon\axiom.ico
LicenseFile=..\..\licenses\README.md

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional icons:"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Axiom Editor"; Filename: "{app}\axiom_editor.exe"; WorkingDir: "{app}"
Name: "{group}\Axiom Player"; Filename: "{app}\axiom_player.exe"; WorkingDir: "{app}"
Name: "{group}\Uninstall Axiom Engine"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Axiom Editor"; Filename: "{app}\axiom_editor.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\axiom_editor.exe"; Description: "Launch Axiom Editor"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; 仅删除安装目录内由安装器写入的缓存；用户配置（%LOCALAPPDATA%\Axiom）默认保留。
Type: filesandordirs; Name: "{app}\AxiomData"
Type: filesandordirs; Name: "{app}\Logs"
