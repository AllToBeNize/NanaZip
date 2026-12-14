#ifndef SetupId
  #define SetupId "NanaZipPreview.Local"
#endif
#define Manager "NanaZip.Modern.FileManager.exe"
#define AppVersion GetVersionNumbersString("..\Output\Setup\App\NanaZip.Associations.exe")

[Setup]
AppId={#SetupId}
AppName=NanaZip Preview
AppVersion={#AppVersion}
VersionInfoVersion={#AppVersion}
AppPublisher=AllToBeNize
DefaultDirName={localappdata}\Programs\NanaZipPreview-x64
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.19041
OutputDir=..\Output\Setup
OutputBaseFilename=Payload
SetupIconFile=..\Assets\NanaZipPreview.ico
UninstallDisplayIcon={app}\{#Manager}
ChangesAssociations=yes
SolidCompression=yes
Compression=lzma2/fast
CloseApplications=no
RestartApplications=no
WizardStyle=modern

[Files]
Source: "..\Output\Setup\App\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{userprograms}\NanaZip Preview"; Filename: "{app}\{#Manager}"; WorkingDir: "{app}"; Tasks: startmenu

[Tasks]
Name: "startmenu"; Description: "Create Start menu shortcut"

[UninstallRun]
Filename: "{app}\NanaZip.Associations.exe"; Parameters: "--unregister"; Flags: runhidden waituntilterminated skipifdoesntexist; RunOnceId: "NanaZipUnregister"
