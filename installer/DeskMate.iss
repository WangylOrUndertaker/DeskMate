; DeskMate Spirit Pet 安装包脚本（Inno Setup 6，T-904）
; 由 tools\dev\build-installer.ps1 调用编译，不要手工编译——版本号与文件清单由脚本从
; CMakeLists.txt 和构建产物动态生成后传给本脚本（见下方 #define 的预定义处理）。
;
; 设计决策：
;   1. 默认安装到 {localappdata}\Programs\DeskMate（用户级，不需要管理员权限）——
;      与程序的开机自启（写 HKCU\Run）保持同一权限层级，避免"装在 Program Files 但
;      自启写 HKCU"这种权限不一致。
;   2. 卸载时保留用户数据（~/.workbuddy/pet3d-state.json、待办、凭据都在用户目录，
;      安装包从不触碰）。只清理本安装包自己写入的东西 + 自启注册表项。
;   3. PrivilegesRequired=lowest：标准账户也能安装；如果用户选择了需要管理员权限的目录，
;      Inno Setup 会自动提权。
;   4. 安装后若检测到自启注册表项指向其他路径（从绿色版迁移过来的用户），
;      程序自身在下次启动时 applyAutoStart 会用新路径重写——这里不额外处理。

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\build-ninja\bin"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

[Setup]
AppId={{B7E3F2A1-5C4D-4E8F-9A6B-1D2C3E4F5A6B}
AppName=DeskMate Spirit Pet
AppVersion={#AppVersion}
AppPublisher=DeskMate Spirit Pet
AppPublisherURL=https://github.com/WangylOrUndertaker/Spirit-Pet
AppSupportURL=https://github.com/WangylOrUndertaker/Spirit-Pet
DefaultDirName={localappdata}\Programs\DeskMate
DefaultGroupName=DeskMate Spirit Pet
DisableProgramGroupPage=yes
; 安装包输出：单个 Setup.exe，压缩率高
OutputDir={#OutputDir}
OutputBaseFilename=DeskMate-Setup-{#AppVersion}
SetupIconFile=..\ui\assets\deskmate.ico
Compression=lzma2/ultra64
SolidCompression=yes
; 用户级安装，不需要管理员
PrivilegesRequired=lowest
; 向导页外观
WizardStyle=modern
; 语言：简体中文 + 英文
; ChineseSimplified.isl 随仓库放在 installer\ 目录（Inno Setup 6.7 安装包不再自带，取自
; jrsoftware/issrc 仓库 Files/Languages/），保证任何机器编译结果一致
ShowLanguageDialog=yes
; 关闭程序时如果 DeskMate 正在运行，提示用户关闭（由 CloseApplications 处理）
CloseApplications=yes
RestartApplications=no
; 卸载时保留用户数据——不勾选"删除应用程序数据"
Uninstallable=yes
UninstallDisplayName=DeskMate Spirit Pet
; 版本信息写入安装包属性
VersionInfoVersion={#AppVersion}
VersionInfoProductName=DeskMate Spirit Pet
VersionInfoProductVersion={#AppVersion}

[Languages]
Name: "chinesesimplified"; MessagesFile: "ChineseSimplified.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
; 开机自启默认不勾选：这是用户的决定，不由安装包替用户打开（程序设置面板里随时可开）
Name: "autostart"; Description: "开机自动启动DeskMate"; GroupDescription: "附加任务："; Flags: unchecked
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加任务：" ; Flags: unchecked

[Files]
; 程序本体 + Qt 运行库 + QML 模块（全部由 windeployqt 部署到 build 目录）
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
; 开始菜单
Name: "{group}\DeskMate Spirit Pet"; Filename: "{app}\DeskMate.exe"; WorkingDir: "{app}"
Name: "{group}\卸载 DeskMate Spirit Pet"; Filename: "{uninstallexe}"
; 桌面快捷方式（可选任务）
Name: "{autodesktop}\DeskMate Spirit Pet"; Filename: "{app}\DeskMate.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Registry]
; 开机自启不在这里写——见 [Code] 的 CurStepChanged。
; 原因：Inno 会把 [Registry] 条目记入卸载日志，卸载时无论当前值是什么都一律删除/还原，
; 会误删用户已改指向别处（如开发版）的自启项。改用 [Code] 写入则不进卸载日志，
; 卸载时由 CurUninstallStepChanged 判断"值是否仍指向本安装目录"再决定删不删。

[Run]
; 安装完成后可选启动
Filename: "{app}\DeskMate.exe"; Description: "启动DeskMate"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
; 卸载前确保程序已退出（CloseApplications 在安装时处理，卸载时靠这里兜底）
Filename: "{sys}\taskkill.exe"; Parameters: "/F /IM DeskMate.exe"; Flags: runhidden; RunOnceId: "KillDeskMate"

[UninstallDelete]
; 只删除安装目录内程序自己的东西；用户数据在 ~/.workbuddy 下，不受影响
Type: filesandordirs; Name: "{app}\*"

[Code]
const
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
  RunValueName = 'DeskMate';

// 安装阶段：仅当用户勾选了 autostart 任务时写自启项（不覆盖已存在的其他指向）
procedure CurStepChanged(CurStep: TSetupStep);
var
  Existing: String;
begin
  if (CurStep = ssPostInstall) and WizardIsTaskSelected('autostart') then
  begin
    // 已存在且指向别处时不覆盖：尊重用户已有配置（程序内开关可随时改）
    if not RegQueryStringValue(HKCU, RunKey, RunValueName, Existing) then
      RegWriteStringValue(HKCU, RunKey, RunValueName, '"' + ExpandConstant('{app}') + '\DeskMate.exe"');
  end;
end;

// 卸载时只删除"仍指向本安装目录"的自启项；若用户已把它改指向别处（如开发版）则保留。
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  RunValue: String;
begin
  if CurUninstallStep = usUninstall then
  begin
    if RegQueryStringValue(HKCU, RunKey, RunValueName, RunValue) then
    begin
      // CompareText 对大小写不敏感；值形如 "C:\...\DeskMate.exe"（带引号）
      if CompareText(RunValue, '"' + ExpandConstant('{app}') + '\DeskMate.exe"') = 0 then
        RegDeleteValue(HKCU, RunKey, RunValueName);
    end;
  end
  else if CurUninstallStep = usPostUninstall then
  begin
    MsgBox('DeskMate已卸载。' + #13#10 + #13#10 +
           '您的设置和待办数据保留在：' + #13#10 +
           ExpandConstant('{userprofile}') + '\.workbuddy\' + #13#10 + #13#10 +
           '如不再需要，可手动删除该文件夹。', mbInformation, MB_OK);
  end;
end;
