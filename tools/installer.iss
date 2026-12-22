; Windows installer (Inno Setup 6.3), made by tools/package.ps1 -Installer:
;     iscc /DVersion=1.2.0 /DStage=<package folder> /DOutput=dist tools\installer.iss
;
; Program Files by default, any other folder possible. In the language of Windows, with a list to change it.
; Updates (docs/updates.md) replace the files without this installer: the list of the installed files is then the
; package's own, iraklia-files.txt, read here before installing over a version and when uninstalling.

#ifndef Version
  #error Version is missing (/DVersion=1.2.0)
#endif
#define Dash Pos("-", Version)
#if Dash > 0
  #define Numbers Copy(Version, 1, Dash - 1)
#else
  #define Numbers Version
#endif

[Setup]
; Also in client/updater/system_windows.cpp (version shown in the installed programs list). Never change it.
AppId={{6F0E3B52-7C1D-4E0B-9B43-1A5C0D7E2F61}
AppName=Iraklia
AppVersion={#Version}
AppVerName=Iraklia
AppPublisher=chambior
AppPublisherURL=https://github.com/chambior/Iraklia
VersionInfoVersion={#Numbers}
DefaultDirName={autopf}\Iraklia
DisableDirPage=no
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
SourceDir={#Stage}
OutputDir={#Output}
OutputBaseFilename=Iraklia-{#Version}-windows-x64-setup
SetupIconFile={#Icon}
UninstallDisplayIcon={app}\iraklia-client.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ShowLanguageDialog=yes
LanguageDetectionMethod=uilanguage
UsePreviousLanguage=no

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "fr"; MessagesFile: "compiler:Languages\French.isl"

[CustomMessages]
en.DeleteSettings=Also delete my settings, my nickname and my saved seat
fr.DeleteSettings=Effacer aussi mes réglages, mon pseudo et ma place enregistrée
en.UninstallQuestion=Uninstall Iraklia from this computer?
fr.UninstallQuestion=Désinstaller Iraklia de cet ordinateur ?
en.UninstallButton=Uninstall
fr.UninstallButton=Désinstaller

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{autoprograms}\Iraklia"; Filename: "{app}\iraklia-client.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\Iraklia"; Filename: "{app}\iraklia-client.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\iraklia-client.exe"; WorkingDir: "{app}"; Description: "{cm:LaunchProgram,Iraklia}"; Flags: nowait postinstall skipifsilent runasoriginaluser

[UninstallDelete]
Type: files; Name: "{app}\update.log"
Type: files; Name: "{app}\iraklia-files.txt"
Type: filesandordirs; Name: "{app}\.update"

[Code]
var
  DeleteSettings: Boolean;

// Deletes the files of the installed version (updates included) and the folders left empty. The player's own
// files stay.
procedure DeleteListedFiles;
var
  Lines: TArrayOfString;
  I: Integer;
  Name, Dir: String;
begin
  if not LoadStringsFromFile(ExpandConstant('{app}\iraklia-files.txt'), Lines) then
    exit;
  for I := 1 to GetArrayLength(Lines) - 1 do begin
    Name := Copy(Lines[I], 67, Length(Lines[I]));
    if (Name = '') or (Pos('..', Name) > 0) or (Pos(':', Name) > 0) then
      continue;
    StringChangeEx(Name, '/', '\', True);
    Name := ExpandConstant('{app}\') + Name;
    DeleteFile(Name);
    Dir := ExtractFileDir(Name);
    while (Length(Dir) > Length(ExpandConstant('{app}'))) and RemoveDir(Dir) do
      Dir := ExtractFileDir(Dir);
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
    DeleteListedFiles;
end;

function InitializeUninstall: Boolean;
var
  Form: TSetupForm;
  Question: TNewStaticText;
  Check: TNewCheckBox;
  Ok, Cancel: TNewButton;
begin
  Result := True;
  DeleteSettings := False;
  if UninstallSilent then
    exit;
  Form := CreateCustomForm();
  try
    Form.ClientWidth := ScaleX(460);
    Form.ClientHeight := ScaleY(130);
    Form.Caption := 'Iraklia';
    Form.Position := poScreenCenter;

    Question := TNewStaticText.Create(Form);
    Question.Parent := Form;
    Question.Left := ScaleX(16);
    Question.Top := ScaleY(16);
    Question.Caption := CustomMessage('UninstallQuestion');

    Check := TNewCheckBox.Create(Form);
    Check.Parent := Form;
    Check.Left := ScaleX(16);
    Check.Top := ScaleY(48);
    Check.Width := Form.ClientWidth - ScaleX(32);
    Check.Height := ScaleY(20);
    Check.Caption := CustomMessage('DeleteSettings');

    Cancel := TNewButton.Create(Form);
    Cancel.Parent := Form;
    Cancel.Width := ScaleX(100);
    Cancel.Height := ScaleY(25);
    Cancel.Left := Form.ClientWidth - ScaleX(116);
    Cancel.Top := Form.ClientHeight - ScaleY(39);
    Cancel.Caption := SetupMessage(msgButtonCancel);
    Cancel.ModalResult := mrCancel;
    Cancel.Cancel := True;

    Ok := TNewButton.Create(Form);
    Ok.Parent := Form;
    Ok.Width := ScaleX(110);
    Ok.Height := ScaleY(25);
    Ok.Left := Cancel.Left - ScaleX(118);
    Ok.Top := Cancel.Top;
    Ok.Caption := CustomMessage('UninstallButton');
    Ok.ModalResult := mrOk;
    Ok.Default := True;

    Result := Form.ShowModal() = mrOk;
    DeleteSettings := Check.Checked;
  finally
    Form.Free();
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    DeleteListedFiles;
  if (CurUninstallStep = usPostUninstall) and DeleteSettings then begin
    DelTree(ExpandConstant('{userappdata}\Iraklia'), True, True, True);
    DelTree(ExpandConstant('{localappdata}\Iraklia'), True, True, True);
  end;
end;
