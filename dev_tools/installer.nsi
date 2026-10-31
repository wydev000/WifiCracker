Unicode True

!include "MUI2.nsh"
!include "FileFunc.nsh"

!define APPNAME "WifiCracker"
!define PRODUCT "WifiCracker"
; 版本号由 dev_tools/build-package.ps1 以 /DVERSION=<版本> 传入（从 CMakeLists.txt
; 的 project(VERSION) 解析而来，CMake 是唯一真源）。这里**不**写版本字面量：
; 缺参数时用 0.0.0-unset，产出文件名会明显不对，不会出现"悄悄打错版本"。
!ifndef VERSION
  !define VERSION "0.0.0-unset"
!endif
; VIProductVersion 严格要求 4 段数字格式 (X.X.X.X)，由 build-package.ps1 传入 /DVIVERSION=
!ifndef VIVERSION
  !define VIVERSION "0.0.0.0"
!endif

; 安装包输出路径、暂存目录、图标同样由 build-package.ps1 以**绝对路径**传入。
; 原因：makensis 把相对路径按**脚本所在目录**解析，脚本一挪位置（这份 .nsi 现在
; 住在 dev_tools/，暂存目录仍在 dist/）产物就会静默落到别处。传绝对路径后，
; 产物位置只由脚本决定，与本文件放在哪无关。
; 下面的兜底值是"从项目根手工跑 makensis dev_tools\installer.nsi"用的。
!ifndef OUTFILE
  !define OUTFILE "..\dist\WifiCracker-v${VERSION}-clang-release-setup.exe"
!endif
!ifndef STAGING
  !define STAGING "..\dist\staging\WifiCracker"
!endif
!ifndef APPICON
  !define APPICON "..\assets\app.ico"
!endif

Name "${APPNAME}"
OutFile "${OUTFILE}"
!define MUI_ICON "${APPICON}"
!define MUI_UNICON "${APPICON}"
Icon "${APPICON}"
UninstallIcon "${APPICON}"
InstallDir "$LOCALAPPDATA\Programs\${APPNAME}"
InstallDirRegKey HKCU "Software\${APPNAME}" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma
SetCompressorDictSize 64

VIProductVersion "${VIVERSION}"
VIAddVersionKey "ProductName" "${APPNAME}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileDescription" "${APPNAME} - Wifi 破解者安装程序"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" ""

; ---------------------------------------------------------------------------
; 页面
; ---------------------------------------------------------------------------
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES

!define MUI_FINISHPAGE_RUN "$INSTDIR\WifiCracker.exe"
!define MUI_FINISHPAGE_RUN_TEXT "立即运行 ${APPNAME}"
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

; ---------------------------------------------------------------------------
; 安装
; ---------------------------------------------------------------------------
Section "-${APPNAME}" SEC_MAIN
    SetOutPath "$INSTDIR"
    File /r "${STAGING}\*.*"

    WriteUninstaller "$INSTDIR\Uninstall.exe"

    ; 卸载信息（HKCU，免管理员权限）
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayName" "${APPNAME}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "Publisher" "WifiCracker"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayIcon" "$INSTDIR\WifiCracker.exe"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "UninstallString" "$\"$INSTDIR\Uninstall.exe$\""
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "QuietUninstallString" "$\"$INSTDIR\Uninstall.exe$\" /S"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "InstallLocation" "$INSTDIR"
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "NoModify" 1
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "NoRepair" 1
    WriteRegStr HKCU "Software\${APPNAME}" "InstallDir" "$INSTDIR"

    ; 快捷方式
    CreateDirectory "$SMPROGRAMS\${APPNAME}"
    CreateShortcut "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\WifiCracker.exe"
    CreateShortcut "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\WifiCracker.exe"
SectionEnd

; ---------------------------------------------------------------------------
; 卸载
; ---------------------------------------------------------------------------
Section "Uninstall"
    Delete "$DESKTOP\${APPNAME}.lnk"
    RMDir /r "$SMPROGRAMS\${APPNAME}"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir /r "$INSTDIR"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}"
    DeleteRegKey HKCU "Software\${APPNAME}"
SectionEnd