@echo off
setlocal EnableExtensions

rem Longmode: the disk for a Windows with Secure Boot and a driver signature of your own (docs/secure-boot.md).
rem Runs in Windows PE, before Windows Setup, and only when the tools carry such a policy (tools\secure-boot).
rem
rem Windows decides at the very first start of a new installation whether it trusts a policy signed by the
rem owner of the firmware, and keeps that answer for good. The policy has to be on the EFI partition by then.
rem Windows Setup makes that partition itself and restarts right after it is done, so nobody could put the
rem policy there in time. This script makes the partitions first (the same three as Autounattend.xml makes
rem otherwise), adds the policy, and Windows Setup installs to the third one. Pure ASCII, CRLF.

set "MEDIA=%~1"
set "STEPS=%SystemDrive%\secure-boot-disk.txt"
set "ACTIVE=S:\EFI\Microsoft\Boot\CiPolicies\Active"

> "%STEPS%" (
    echo select disk 0
    echo clean
    echo convert gpt
    echo create partition efi size=260
    echo format quick fs=fat32 label=System
    echo assign letter=S
    echo create partition msr size=16
    echo create partition primary
    echo format quick fs=ntfs label=Windows
)
diskpart /s "%STEPS%" || goto :failed
mkdir "%ACTIVE%" || goto :failed
copy /y "%MEDIA%\tools\secure-boot\*.cip" "%ACTIVE%\" || goto :failed
dir "%ACTIVE%"

rem Give the letter back, so Windows Setup finds the partition as if it had made it.
> "%STEPS%" (
    echo select disk 0
    echo select partition 1
    echo remove letter=S
)
diskpart /s "%STEPS%" || goto :failed
exit /b 0

:failed
echo.
echo The disk for Windows could not be prepared. The messages above say why.
pause
exit /b 1
