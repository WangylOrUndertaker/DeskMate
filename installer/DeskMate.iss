; DeskMate 安装包脚本（Inno Setup 6，T-904；T-292 去掉残留的 "Spirit Pet"）
; 由 tools\dev\build-installer.ps1 调用编译，不要手工编译——版本号与文件清单由脚本从
; CMakeLists.txt 和构建产物动态生成后传给本脚本（见下方 #define 的预定义处理）。
;
; 设计决策：
;   1. 默认安装到 {localappdata}\Programs\DeskMate（用户级，不需要管理员权限）——
;      与程序的开机自启（写 HKCU\Run）保持同一权限层级，避免"装在 Program Files 但
;      自启写 HKCU"这种权限不一致。
;   2. 卸载时保留用户数据（设置/待办/对话在保存根，默认 %LOCALAPPDATA%\DeskMate，
;      可在设置页改；凭据在 Windows 凭据管理器。安装包从不触碰）。
;      只清理本安装包自己写入的东西 + 自启注册表项。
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
; AppId 是 Inno 判定「同一个产品」的唯一依据：GUID 相同 = 同一个程序，
; 新装会走「升级」路径（接管旧安装记录、继承安装位置）。
;
; T-294：这里原本沿用改名前「灵宠 Spirit Pet」的 GUID
; （{B7E3F2A1-5C4D-4E8F-9A6B-1D2C3E4F5A6B}），当时的意图是让老用户能原地升级。
; 用户明确「没有老用户」后换成新 GUID —— 两个产品在系统里完全独立，
; 装 DeskMate 不会去接管/覆盖灵宠的安装记录，卸载时也不会互相牵扯。
; 现在本机已无灵宠（T-294 已用 unins000.exe 卸载干净），无遗留需要照顾。
AppId={{39792553-DBE0-4C2B-BC31-A0AABB3595D4}
AppName=DeskMate
AppVersion={#AppVersion}
AppPublisher=DeskMate
AppPublisherURL=https://github.com/WangylOrUndertaker/DeskMate
AppSupportURL=https://github.com/WangylOrUndertaker/DeskMate
DefaultDirName={localappdata}\Programs\DeskMate
DefaultGroupName=DeskMate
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
UninstallDisplayName=DeskMate
; 版本信息写入安装包属性
VersionInfoVersion={#AppVersion}
VersionInfoProductName=DeskMate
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
Name: "{group}\DeskMate"; Filename: "{app}\DeskMate.exe"; WorkingDir: "{app}"
Name: "{group}\卸载 DeskMate"; Filename: "{uninstallexe}"
; 桌面快捷方式（可选任务）
; 全部场景（桌面 / 任务栏 / 托盘 / 开始菜单）统一用 exe 内嵌的同一个图标，
; 这里不单独指定 IconFilename。
Name: "{autodesktop}\DeskMate"; Filename: "{app}\DeskMate.exe"; WorkingDir: "{app}"; Tasks: desktopicon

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
; 只删除安装目录内程序自己的东西；用户数据在保存根（默认 %LOCALAPPDATA%\DeskMate）下，不受影响
Type: filesandordirs; Name: "{app}\*"

[Code]
const
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
  RunValueName = 'DeskMate';

// 取用户数据保存根：读固定引导文件 %LOCALAPPDATA%\DeskMate\data-root.json 的 saveRoot，
// 未配/读不到则回落默认锚点目录 %LOCALAPPDATA%\DeskMate（与 platform/DataPaths 同口径）。
// Inno Pascal Script 无 JSON 解析器，saveRoot 是简单字符串值，用字符串提取即可。
function GetDataRoot(): String;
var
  BootstrapDir, JsonPath: String;
  Raw: AnsiString;
  Content: String;
  P, Q: Integer;
begin
  BootstrapDir := ExpandConstant('{localappdata}') + '\DeskMate';
  Result := BootstrapDir;   // 默认回落
  JsonPath := BootstrapDir + '\data-root.json';
  if not LoadStringFromFile(JsonPath, Raw) then
    Exit;
  Content := String(Raw);
  P := Pos('"saveRoot"', Content);
  if P = 0 then
    Exit;
  P := P + Length('"saveRoot"');
  // 跳过冒号与空白，定位值的起始引号
  while (P <= Length(Content)) and (Content[P] <> '"') do
    Inc(P);
  if P > Length(Content) then
    Exit;
  Inc(P);   // 越过起始引号
  Q := P;
  while (Q <= Length(Content)) and (Content[Q] <> '"') do
    Inc(Q);
  if Q > P then
    Result := Copy(Content, P, Q - P);
end;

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
    // T-294：静默卸载（/SILENT、/VERYSILENT）时不弹这个框。
    // 原因：静默意味着"不要问、不要等我"，弹框会让无人值守卸载卡在这里
    // （实测：调用方带 /VERYSILENT 却仍被这个 MsgBox 挂住，必须有人点确定）。
    // UninstallSilent() 是 Inno 自带判据，不要用 CheckSilentUninstall 之类自造标志。
    if not UninstallSilent then
      MsgBox('DeskMate已卸载。' + #13#10 + #13#10 +
             '您的设置和待办数据保留在：' + #13#10 +
             GetDataRoot() + #13#10 + #13#10 +
             '如不再需要，可手动删除该文件夹。', mbInformation, MB_OK);
  end;
end;
