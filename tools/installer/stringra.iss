; Stringra Inno Setup 6 安装器（M10，可选）。
; 由 tools/package.ps1 -Installer 调用：
;   ISCC /DMyAppVersion=0.1.0 /DStageDir=<abs> /O<dist> /Fstringra-mvp-0.1.0-setup stringra.iss
; 安装目录：{autopf}\Stringra。用户配置保留在 %LOCALAPPDATA%\Stringra，可手动删除。

#ifndef MyAppVersion
  #define MyAppVersion "0.1.0"
#endif
#ifndef StageDir
  #define StageDir "..\..\dist\stringra-mvp-0.1.0"
#endif

[Setup]
AppId={{8C6D2B7A-3B2E-4F2A-9C1D-A1B2C3D4E5F6}
AppName=Stringra
AppVersion={#MyAppVersion}
AppPublisher=Stringra
AppPublisherURL=https://example.invalid/stringra
DefaultDirName={autopf}\Stringra
DefaultGroupName=Stringra
DisableProgramGroupPage=yes
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=.
OutputBaseFilename=stringra-mvp-{#MyAppVersion}-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
UninstallDisplayIcon={app}\stringra_editor.exe
SetupIconFile=..\..\assets\icon\stringra.ico
LicenseFile=..\..\licenses\README.md

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional icons:"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Stringra Editor"; Filename: "{app}\stringra_editor.exe"; WorkingDir: "{app}"
Name: "{group}\Stringra Player"; Filename: "{app}\stringra_player.exe"; WorkingDir: "{app}"
Name: "{group}\Uninstall Stringra"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Stringra Editor"; Filename: "{app}\stringra_editor.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\stringra_editor.exe"; Description: "Launch Stringra Editor"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; 仅删除安装目录内由安装器写入的缓存；用户配置（%LOCALAPPDATA%\Stringra）默认保留。
Type: filesandordirs; Name: "{app}\StringraData"
Type: filesandordirs; Name: "{app}\Logs"
