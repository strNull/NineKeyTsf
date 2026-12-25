Unicode true
RequestExecutionLevel user
SetCompressor zlib
!define APP_VERSION "2.1.1"
Name "九键拼音 ${APP_VERSION}"
OutFile "..\run\NineKeyTsf-${APP_VERSION}-Setup-x64.exe"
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

Var Machine

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "已安装九键拼音 ${APP_VERSION}。$\r$\n$\r$\n请保存工作，完全退出并重新打开 OpenCode 等应用；仍显示旧版时，请注销 Windows 再登录。$\r$\n$\r$\n安装程序只清理未被使用的旧版组件。关闭相关应用后，可再次运行本安装包清理其余旧组件。"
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

Section "九键拼音"
    ${If} $Machine != 1
    ${AndIf} $Machine != 2
        ClearErrors
        ExecShellWait "runas" "$EXEPATH" "/MACHINE /S" SW_SHOWNORMAL
        ${If} ${Errors}
            MessageBox MB_ICONSTOP "未能启动管理员安装。没有启用新的输入法。"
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
        DetailPrint "已为当前用户启用。请新开记事本，按 Win+Space 选择九键拼音。"
        Return
    ${EndIf}

    ; A second run only retries registration/enable when the same payload is
    ; still installed. Do not replace a DLL which a text editor may be using.
    ReadRegStr $0 HKLM "${APP_KEY}" "InstallLocation"
    ${If} $0 == "$INSTDIR"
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
    SetOutPath "$INSTDIR\${RUNTIME}\shared"
    File "..\run\shared\default.yaml"
    File "..\run\shared\nine_key_probe.schema.yaml"
    File "..\run\shared\luna_pinyin.dict.yaml"
    SetCompress off
    File "..\run\shared\wanxiang-lts-zh-hans.gram"
    SetCompress auto
    SetOutPath "$INSTDIR\${RUNTIME}\shared\wx_dicts"
    File "..\run\shared\wx_dicts\*.dict.yaml"
    SetOutPath "$INSTDIR\${RUNTIME}\shared\opencc"
    File /r "..\run\shared\opencc\*"
    SetOutPath "$INSTDIR\${RUNTIME}\user\build"
    File "..\run\user\build\default.yaml"
    File "..\run\user\build\luna_pinyin.reverse.bin"
    File "..\run\user\build\luna_pinyin.table.bin"
    File "..\run\user\build\nine_key_probe.prism.bin"
    File "..\run\user\build\nine_key_probe.schema.yaml"
    SetOutPath "$INSTDIR\${RUNTIME}\LICENSES"
    File "..\LICENSES\*.txt"
    File "..\THIRD_PARTY_NOTICES.md"
    ${If} ${Errors}
        MessageBox MB_ICONSTOP "未能完整写入安装文件。请关闭正在使用九键拼音的应用后重试。"
        SetErrorLevel 1
        Abort
    ${EndIf}
    FileOpen $0 "$INSTDIR\${RUNTIME}\installed-runtime.ini" w
    ${If} ${Errors}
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
        ; Avoid the normal uninstaller's temp-copy handoff so the process
        ; handle stays valid until system removal has finished.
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
