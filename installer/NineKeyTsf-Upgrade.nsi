Unicode true
RequestExecutionLevel user
SetCompressor /SOLID zlib
!define APP_VERSION "2.1.1"
Name "九键拼音 ${APP_VERSION}（增量升级）"
OutFile "..\run\NineKeyTsf-${APP_VERSION}-Upgrade-from-2.1.0-x64.exe"
InstallDir "$PROGRAMFILES64\NineKeyTsf"
ShowInstDetails show
ShowUninstDetails show

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "WinVer.nsh"
!include "x64.nsh"

!define APP_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\NineKeyTsf"
!define TIP_KEY "Software\Classes\CLSID\{3E448018-288F-48B4-8D5F-5548F3C3EE1D}\InprocServer32"
!define RUNTIME "v2-7"
!define BASE_RUNTIME "v2-6"

Var Machine

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "已从 2.1.0 增量升级至九键拼音 ${APP_VERSION}。$\r$\n$\r$\n已复用并校验本机词库及离线语法模型；请保存工作，完全退出并重新打开目标应用（仍显示旧版时请注销 Windows 再登录）。$\r$\n$\r$\n个人词库保持不变。"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"

Function .onInit
    ${IfNot} ${RunningX64}
    ${OrIfNot} ${AtLeastWin10}
        MessageBox MB_ICONSTOP "需要 Windows 10 或更新版本（x64）。"
        Abort
    ${EndIf}
    SetRegView 64
    StrCpy $INSTDIR "$PROGRAMFILES64\NineKeyTsf"
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/MACHINE" $1
    ${IfNot} ${Errors}
        StrCpy $Machine 1
        SetSilent silent
    ${EndIf}
    ClearErrors
    ${GetOptions} $0 "/CHECKUPGRADE" $1
    ${IfNot} ${Errors}
        StrCpy $Machine 2
        StrCpy $INSTDIR "$EXEDIR\NineKeyTsf-upgrade-check"
        SetSilent silent
    ${EndIf}
FunctionEnd

Section "九键拼音增量升级"
    ${If} $Machine != 1
    ${AndIf} $Machine != 2
        ${IfNot} ${FileExists} "$INSTDIR\${BASE_RUNTIME}\installed-runtime.ini"
        ${AndIfNot} ${FileExists} "$INSTDIR\${RUNTIME}\installed-runtime.ini"
            MessageBox MB_ICONSTOP "未检测到兼容的九键拼音 2.1.0（${BASE_RUNTIME}）安装。$\r$\n请先安装 NineKeyTsf-2.1.0-Setup-x64.exe 完整安装包，再运行本增量升级包。"
            SetErrorLevel 2
            Abort
        ${EndIf}
        ClearErrors
        ExecShellWait "runas" "$EXEPATH" "/MACHINE /S" SW_SHOWNORMAL
        ${If} ${Errors}
            MessageBox MB_ICONSTOP "未能启动管理员升级。没有修改现有输入法。"
            SetErrorLevel 1
            Abort
        ${EndIf}
        ReadRegStr $0 HKLM "${TIP_KEY}" ""
        ReadRegStr $1 HKLM "${APP_KEY}" "InstallLocation"
        ${If} $0 != "$INSTDIR\${RUNTIME}\NineKeyTip-ui.dll"
        ${OrIf} $1 != "$INSTDIR"
            MessageBox MB_ICONSTOP "TSF 注册未完成。没有继续启用输入法。"
            SetErrorLevel 1
            Abort
        ${EndIf}
        StrCpy $2 -1
        ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /enable' $2
        ${If} $2 != 0
            MessageBox MB_ICONSTOP "输入法已注册，但未能为当前用户启用。可以重试安装，或在 Windows 设置中卸载。"
            SetErrorLevel 1
            Abort
        ${EndIf}
        DetailPrint "已完成增量升级并启用。请重新打开目标应用使用新版键位。"
        Return
    ${EndIf}

    ${If} $Machine == 1
        ReadRegStr $0 HKLM "${APP_KEY}" "InstallLocation"
        ${If} $0 == "$INSTDIR"
        ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\installed-runtime.ini"
        ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\TipSetupActions.exe"
        ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\NineKeyTip-ui.dll"
        ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\rime.dll"
        ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\shared\wanxiang-lts-zh-hans.gram"
        ${AndIf} ${FileExists} "$INSTDIR\${RUNTIME}\user\build\luna_pinyin.table.bin"
            Goto RegisterTip
        ${EndIf}
    ${EndIf}

    ${IfNot} ${FileExists} "$INSTDIR\${BASE_RUNTIME}\installed-runtime.ini"
        ${If} $Machine == 1
            MessageBox MB_ICONSTOP "未检测到兼容的九键拼音 2.1.0（${BASE_RUNTIME}）安装，请先安装 2.1.0 完整安装包。"
        ${EndIf}
        SetErrorLevel 2
        Quit
    ${EndIf}

    ClearErrors
    SetOutPath "$INSTDIR\${RUNTIME}"
    File "..\run\NineKeyTip-ui.dll"
    File "..\run\rime.dll"
    File "..\run\TipSetupActions.exe"
    File "ResetUserDictionary.ps1"
    SetOutPath "$INSTDIR\${RUNTIME}\shared"
    File "..\run\shared\default.yaml"
    File "..\run\shared\nine_key_probe.schema.yaml"
    File "..\run\shared\luna_pinyin.dict.yaml"
    SetOutPath "$INSTDIR\${RUNTIME}\shared\opencc"
    File /r "..\run\shared\opencc\*"
    SetOutPath "$INSTDIR\${RUNTIME}\user\build"
    File "..\run\user\build\default.yaml"
    File "..\run\user\build\luna_pinyin.reverse.bin"
    File "..\run\user\build\nine_key_probe.prism.bin"
    File "..\run\user\build\nine_key_probe.schema.yaml"
    SetOutPath "$INSTDIR\${RUNTIME}\LICENSES"
    File "..\LICENSES\*.txt"
    File "..\THIRD_PARTY_NOTICES.md"
    ${If} ${Errors}
        SetOutPath "$INSTDIR"
        RMDir /r "$INSTDIR\${RUNTIME}"
        SetErrorLevel 1
        Abort
    ${EndIf}

    StrCpy $3 -1
    ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /clone-data "$INSTDIR\${BASE_RUNTIME}" "$INSTDIR\${RUNTIME}"' $3
    ${If} $3 != 0
        SetOutPath "$INSTDIR"
        RMDir /r "$INSTDIR\${RUNTIME}"
        ${If} $Machine == 1
            MessageBox MB_ICONSTOP "本机 2.1.0 词库或离线语法模型校验未通过（错误码：$3）。已回滚，未修改现有安装，请改用完整安装包。"
        ${EndIf}
        SetErrorLevel $3
        Quit
    ${EndIf}

    ClearErrors
    FileOpen $0 "$INSTDIR\${RUNTIME}\installed-runtime.ini" w
    ${If} ${Errors}
        SetOutPath "$INSTDIR"
        RMDir /r "$INSTDIR\${RUNTIME}"
        SetErrorLevel 1
        Abort
    ${EndIf}
    FileClose $0

RegisterTip:
    SetOutPath "$INSTDIR"
    ${If} $Machine == 2
        StrCpy $0 -1
        ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /check' $0
        SetErrorLevel $0
        Quit
    ${EndIf}
    ClearErrors
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    ${If} ${Errors}
        SetErrorLevel 1
        Abort
    ${EndIf}
    StrCpy $0 -1
    ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /register' $0
    ${If} $0 != 0
        SetErrorLevel 1
        Abort
    ${EndIf}
    ClearErrors
    WriteRegStr HKLM "${APP_KEY}" "DisplayName" "九键拼音"
    WriteRegStr HKLM "${APP_KEY}" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr HKLM "${APP_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKLM "${APP_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegDWORD HKLM "${APP_KEY}" "NoModify" 1
    WriteRegDWORD HKLM "${APP_KEY}" "NoRepair" 1
    ${If} ${Errors}
        ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /unregister'
        DeleteRegKey HKLM "${APP_KEY}"
        SetErrorLevel 1
        Abort
    ${EndIf}
    ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /cleanup' $0
SectionEnd

Function un.onInit
    SetRegView 64
    StrCpy $INSTDIR "$PROGRAMFILES64\NineKeyTsf"
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/MACHINE" $1
    ${IfNot} ${Errors}
        StrCpy $Machine 1
        SetSilent silent
    ${EndIf}
FunctionEnd

Section "Uninstall"
    ${If} $Machine != 1
        StrCpy $0 -1
        ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /disable' $0
        ${If} $0 != 0
            MessageBox MB_ICONSTOP "未能移除当前用户的输入法配置，系统文件保持原样。"
            SetErrorLevel 1
            Abort
        ${EndIf}
        ClearErrors
        ExecShellWait "runas" "$INSTDIR\Uninstall.exe" "/MACHINE /S _?=$INSTDIR" SW_SHOWNORMAL
        ${If} ${Errors}
            MessageBox MB_ICONSTOP "未能启动管理员卸载，可以稍后重试。"
            SetErrorLevel 1
            Abort
        ${EndIf}
        ReadRegStr $0 HKLM "${TIP_KEY}" ""
        ReadRegStr $1 HKLM "${APP_KEY}" "InstallLocation"
        ${If} $0 != ""
        ${OrIf} $1 != ""
            MessageBox MB_ICONSTOP "未完成系统卸载，可以稍后重试。"
            SetErrorLevel 1
            Abort
        ${EndIf}
        Return
    ${EndIf}

    StrCpy $0 -1
    ExecWait '"$INSTDIR\${RUNTIME}\TipSetupActions.exe" /unregister' $0
    ReadRegStr $1 HKLM "${TIP_KEY}" ""
    ${If} $0 != 0
    ${AndIf} $1 != ""
        SetErrorLevel 1
        Abort
    ${EndIf}
    DeleteRegKey HKLM "${APP_KEY}"
    RMDir /r /REBOOTOK "$INSTDIR\${RUNTIME}"
    RMDir /r /REBOOTOK "$INSTDIR\v2-6"
    RMDir /r /REBOOTOK "$INSTDIR\v2-5"
    RMDir /r /REBOOTOK "$INSTDIR\v2-4"
    RMDir /r /REBOOTOK "$INSTDIR\v2-3"
    RMDir /r /REBOOTOK "$INSTDIR\v2-2"
    RMDir /r /REBOOTOK "$INSTDIR\v2-1"
    RMDir /r /REBOOTOK "$INSTDIR\v2"
    RMDir /r /REBOOTOK "$INSTDIR\ui-4"
    RMDir /r /REBOOTOK "$INSTDIR\ui-3"
    RMDir /r /REBOOTOK "$INSTDIR\ui-2"
    RMDir /r /REBOOTOK "$INSTDIR\ui-1"
    Delete /REBOOTOK "$INSTDIR\Uninstall.exe"
    RMDir /REBOOTOK "$INSTDIR"
SectionEnd
