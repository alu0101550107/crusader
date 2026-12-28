; Instalador de Windows. Lo compila package.ps1, que define Version y Source.
; La boveda vive en %APPDATA%\Crusader, fuera de {app}: ni actualizar ni
; desinstalar la tocan.

[Setup]
; No cambiar nunca: es lo que permite instalar una version encima de otra.
AppId={{6E0B1B0C-3B7C-4B0E-9C0B-5D1C2F7A9E41}
AppName=Crusader
AppVersion={#Version}
AppPublisher=Crusader
DefaultDirName={autopf}\Crusader
; Solo para el usuario actual, sin permisos de administrador.
PrivilegesRequired=lowest
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputBaseFilename=Crusader-{#Version}-windows-x64
SetupIconFile=crusader.ico
UninstallDisplayIcon={app}\Crusader.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[InstallDelete]
; Restos de la version anterior de Qt.
Type: filesandordirs; Name: "{app}\qml"

[Files]
Source: "{#Source}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{autoprograms}\Crusader"; Filename: "{app}\Crusader.exe"
Name: "{autodesktop}\Crusader"; Filename: "{app}\Crusader.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Crusader.exe"; Description: "{cm:LaunchProgram,Crusader}"; Flags: nowait postinstall skipifsilent
