Unicode true
RequestExecutionLevel user
SetCompressor zlib
!define APP_VERSION "2.2.0-rc.1"
Name "九键拼音 Beta ${APP_VERSION}"
OutFile "..\run\NineKeyTsf-${APP_VERSION}-Setup-x64.exe"
InstallDir "$PROGRAMFILES64\NineKeyTsfBeta"
ShowInstDetails show
ShowUninstDetails show

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "WinVer.nsh"
!include "x64.nsh"

!define APP_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\NineKeyTsfBeta"
!define TIP_KEY "Software\Classes\CLSID\{9D71FD1C-8852-4D83-BB9A-F06601503C44}\InprocServer32"
!define RUNTIME "v${APP_VERSION}"

Var Machine

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "已安装九键拼音 Beta ${APP_VERSION}。$\r$\n$\r$\n新开记事本，按 Win+Space 选择「九键拼音 Beta」。测试版与正式版可以共存，分别保存个人词库。"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"

Function .onInit
    ${IfNot} ${RunningX64}
    ${OrIfNot} ${AtLeastWin10}
        MessageBox MB_ICONSTOP "需要 Windows 10 或更新版本（x64）。" /SD IDOK
        Abort
    ${EndIf}
    SetRegView 64
    StrCpy $INSTDIR "$PROGRAMFILES64\NineKeyTsfBeta"
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/MACHINE" $1
    ${IfNot} ${Errors}
        StrCpy $Machine 1
        SetSilent silent
    ${EndIf}
    ClearErrors
    ${GetOptions} $0 "/CHECKPAYLOAD" $1
    ${IfNot} ${Errors}
        StrCpy $Machine 2
        StrCpy $INSTDIR "$EXEDIR\NineKeyTsf-payload-check"
        SetSilent silent
        ${If} ${FileExists} "$INSTDIR"
            SetErrorLevel 2
            Quit
        ${EndIf}
    ${EndIf}
FunctionEnd

Section "九键拼音 Beta"
    ${If} $Machine != 1
    ${AndIf} $Machine != 2
        ReadRegStr $0 HKLM "${APP_KEY}" "InstallLocation"
        ${If} $0 == ""
        ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\Uninstall.exe"
            MessageBox MB_ICONSTOP "该版本仍有待清理的文件，请先重启 Windows 再安装。若重启后仍有此提示，请保留文件并反馈。" /SD IDOK
            SetErrorLevel 1
            Abort
        ${EndIf}
        ; ExecShellWait only tells us that the elevated process launched.
        ; Registry paths can already match a failed same-version retry.
        ReadRegStr $3 HKLM "${APP_KEY}" "InstallGeneration"
        ClearErrors
        ExecShellWait "runas" "$EXEPATH" "/MACHINE /S" SW_SHOWNORMAL
        ${If} ${Errors}
            MessageBox MB_ICONSTOP "未能启动管理员安装。没有启用新的输入法。" /SD IDOK
            SetErrorLevel 1
            Abort
        ${EndIf}
        ReadRegStr $0 HKLM "${TIP_KEY}" ""
        ReadRegStr $1 HKLM "${APP_KEY}" "InstallLocation"
        ReadRegStr $2 HKLM "${APP_KEY}" "DisplayVersion"
        ReadRegStr $4 HKLM "${APP_KEY}" "InstallGeneration"
        ${If} $0 != "$INSTDIR\${RUNTIME}\NineKeyTip-ui.dll"
        ${OrIf} $1 != "$INSTDIR"
        ${OrIf} $2 != "${APP_VERSION}"
        ${OrIf} $4 == ""
        ${OrIf} $4 == $3
            MessageBox MB_ICONSTOP "本次安装未完成，未继续启用。若已安装其他 Beta 或安装文件损坏，请先备份个人词库，卸载旧 Beta 后重装。" /SD IDOK
            SetErrorLevel 1
            Abort
        ${EndIf}
        StrCpy $2 -1
        ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /enable' $2
        ${If} $2 != 0
            MessageBox MB_ICONSTOP "输入法已注册，但未能为当前用户启用。可以重试安装，或在 Windows 设置中卸载。" /SD IDOK
            SetErrorLevel 1
            Abort
        ${EndIf}
        DetailPrint "已为当前用户启用。请新开记事本，按 Win+Space 选择九键拼音 Beta。"
        Return
    ${EndIf}

    ; Never overwrite or reuse another Beta runtime.
    ReadRegStr $0 HKLM "${APP_KEY}" "InstallLocation"
    ReadRegStr $1 HKLM "${APP_KEY}" "DisplayVersion"
    StrCpy $5 0
    ; The running machine uninstaller remains here until Windows reboots.
    ; A new installation must never reuse its pending deletion path.
    ${If} $Machine == 1
    ${AndIf} $0 == ""
    ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\Uninstall.exe"
        SetErrorLevel 1
        Abort
    ${EndIf}
    ${If} $Machine == 1
    ${AndIf} $0 != ""
        ${If} $0 != "$INSTDIR"
        ${OrIf} $1 != "${APP_VERSION}"
            MessageBox MB_ICONSTOP "请先卸载现有的九键拼音 Beta，再安装此版本。" /SD IDOK
            SetErrorLevel 1
            Abort
        ${EndIf}
        StrCpy $5 1
    ${EndIf}

    ; A second run only retries registration/enable when the same payload is
    ; still installed. Do not replace a DLL which a text editor may be using.
    ${If} $Machine == 1
    ${AndIf} $0 == "$INSTDIR"
    ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\TipSetupActions.exe"
    ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\NineKeyTip-ui.dll"
    ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\rime.dll"
    ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\user\build\nine_key_probe.prism.bin"
        Goto RegisterTip
    ${EndIf}
    ClearErrors
    SetOutPath "$INSTDIR\${RUNTIME}"
    File "..\run\NineKeyTip-ui.dll"
    File "..\run\rime.dll"
    File "..\run\TipSetupActions.exe"
    File "ResetUserDictionary.ps1"
    File "InputStats.ps1"
    File "..\quality\New-NineKeyPhrases.ps1"
    SetOutPath "$INSTDIR\${RUNTIME}\shared"
    File "..\run\shared\default.yaml"
    File "..\run\shared\nine_key_probe.schema.yaml"
    File "..\run\shared\luna_pinyin.dict.yaml"
    File "..\run\shared\nine_key_terms.tsv"
    SetCompress off
    File "..\run\shared\wanxiang-lts-zh-hans.gram"
    SetCompress auto
    SetOutPath "$INSTDIR\${RUNTIME}\shared\lua"
    File "..\run\shared\lua\nine_key.lua"
    SetOutPath "$INSTDIR\${RUNTIME}\shared\wx_dicts"
    File "..\run\shared\wx_dicts\zi.dict.yaml"
    File "..\run\shared\wx_dicts\jichu.dict.yaml"
    File "..\run\shared\wx_dicts\duoyin.dict.yaml"
    File "..\run\shared\wx_dicts\diming.dict.yaml"
    File "..\run\shared\wx_dicts\mingren.dict.yaml"
    File "..\run\shared\wx_dicts\yiren.dict.yaml"
    SetOutPath "$INSTDIR\${RUNTIME}\shared\opencc"
    File "..\run\shared\opencc\t2s.json"
    File "..\run\shared\opencc\TSCharacters.ocd2"
    File "..\run\shared\opencc\TSPhrases.ocd2"
    File "..\run\shared\opencc\LICENSE"
    SetOutPath "$INSTDIR\${RUNTIME}\user\build"
    File "..\run\user\build\default.yaml"
    File "..\run\user\build\luna_pinyin.reverse.bin"
    File "..\run\user\build\luna_pinyin.table.bin"
    File "..\run\user\build\nine_key_probe.prism.bin"
    File "..\run\user\build\nine_key_probe.schema.yaml"
    SetOutPath "$INSTDIR\${RUNTIME}\LICENSES"
    File "..\LICENSE"
    File "..\LICENSES\*.txt"
    File "..\THIRD_PARTY_NOTICES.md"
    ${If} ${Errors}
        MessageBox MB_ICONSTOP "未能完整写入安装文件。请关闭正在使用九键拼音 Beta 的应用后重试。" /SD IDOK
        SetErrorLevel 1
        Abort
    ${EndIf}
RegisterTip:
    SetOutPath "$INSTDIR"
    StrCpy $0 -1
    ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /check' $0
    ${If} $Machine == 2
        SetErrorLevel $0
        Quit
    ${EndIf}
    ${If} $0 != 0
        MessageBox MB_ICONSTOP "安装文件校验失败。未继续注册九键拼音 Beta。" /SD IDOK
        SetErrorLevel 1
        Abort
    ${EndIf}
    ClearErrors
    ; Pre-RC uninstallers queue the unversioned path for removal on reboot.
    WriteUninstaller "$INSTDIR\${RUNTIME}\Uninstall.exe"
    ${If} ${Errors}
        ${If} $5 == 0
            Delete "$INSTDIR\${RUNTIME}\Uninstall.exe"
        ${EndIf}
        SetErrorLevel 1
        Abort
    ${EndIf}
    StrCpy $0 -1
    ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /register' $0
    ${If} $0 != 0
        ${If} $5 == 0
            Delete "$INSTDIR\${RUNTIME}\Uninstall.exe"
        ${EndIf}
        SetErrorLevel 1
        Abort
    ${EndIf}
    ReadRegStr $3 HKLM "${APP_KEY}" "InstallGeneration"
    IntOp $3 $3 + 1
    ClearErrors
    WriteRegStr HKLM "${APP_KEY}" "DisplayName" "九键拼音 Beta"
    WriteRegStr HKLM "${APP_KEY}" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr HKLM "${APP_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKLM "${APP_KEY}" "UninstallString" '"$INSTDIR\${RUNTIME}\Uninstall.exe"'
    WriteRegDWORD HKLM "${APP_KEY}" "NoModify" 1
    WriteRegDWORD HKLM "${APP_KEY}" "NoRepair" 1
    ${If} ${Errors}
        ; IfErrors consumes the error flag. Preserve it for rollback below.
        SetErrors
    ${Else}
        WriteRegStr HKLM "${APP_KEY}" "InstallGeneration" $3
    ${EndIf}
    ${If} ${Errors}
        ; A failed retry must not tear down a previously installed copy.
        ${If} $5 == 0
            ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /unregister'
            DeleteRegKey HKLM "${APP_KEY}"
            Delete "$INSTDIR\${RUNTIME}\Uninstall.exe"
        ${EndIf}
        SetErrorLevel 1
        Abort
    ${EndIf}
SectionEnd

Function un.onInit
    SetRegView 64
    StrCpy $INSTDIR "$PROGRAMFILES64\NineKeyTsfBeta"
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/MACHINE" $1
    ${IfNot} ${Errors}
        StrCpy $Machine 1
        SetSilent silent
    ${EndIf}
FunctionEnd

Section "Uninstall"
    ReadRegStr $0 HKLM "${APP_KEY}" "InstallLocation"
    ReadRegStr $1 HKLM "${APP_KEY}" "DisplayVersion"
    ${If} $0 != "$INSTDIR"
    ${OrIf} $1 != "${APP_VERSION}"
        MessageBox MB_ICONSTOP "此卸载程序与已安装的九键拼音 Beta 版本不匹配。" /SD IDOK
        SetErrorLevel 1
        Abort
    ${EndIf}
    ${If} $Machine != 1
        StrCpy $0 -1
        ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /disable' $0
        ${If} $0 != 0
            MessageBox MB_ICONSTOP "未能移除当前用户的输入法配置，系统文件保持原样。" /SD IDOK
            SetErrorLevel 1
            Abort
        ${EndIf}
        ClearErrors
        ; Avoid the normal uninstaller's temp-copy handoff so the process
        ; handle stays valid until system removal has finished.
        ExecShellWait "runas" "$INSTDIR\${RUNTIME}\Uninstall.exe" "/MACHINE /S _?=$INSTDIR" SW_SHOWNORMAL
        ${If} ${Errors}
            MessageBox MB_ICONSTOP "未能启动管理员卸载。当前用户的 Beta 已停用，可以重试卸载，或重新运行同版安装程序恢复启用。" /SD IDOK
            SetErrorLevel 1
            Abort
        ${EndIf}
        ReadRegStr $0 HKLM "${TIP_KEY}" ""
        ReadRegStr $1 HKLM "${APP_KEY}" "InstallLocation"
        ${If} $0 != ""
        ${OrIf} $1 != ""
            MessageBox MB_ICONSTOP "未完成系统卸载，可以稍后重试。" /SD IDOK
            SetErrorLevel 1
            Abort
        ${EndIf}
        ${If} ${FileExists} "$INSTDIR\${RUNTIME}\Uninstall.exe"
            MessageBox MB_ICONINFORMATION "九键拼音 Beta 已注销。部分文件将在重启后清理，请先重启 Windows 再重装同一版本。个人词库已保留。" /SD IDOK
        ${EndIf}
        Return
    ${EndIf}

    StrCpy $0 -1
    ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /unregister' $0
    ReadRegStr $1 HKLM "${TIP_KEY}" ""
    ${If} $0 != 0
    ${OrIf} $1 != ""
        SetErrorLevel 1
        Abort
    ${EndIf}
    ClearErrors
    DeleteRegKey HKLM "${APP_KEY}"
    ${If} ${Errors}
        SetErrorLevel 1
        Abort
    ${EndIf}
    RMDir /r /REBOOTOK "$INSTDIR\${RUNTIME}"
    RMDir /REBOOTOK "$INSTDIR"
SectionEnd
