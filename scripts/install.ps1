# Installs JamesDSP for this user, without administrator permission.
#   install.ps1              copy to %LOCALAPPDATA%\Programs\JamesDSP and open it
#   install.ps1 -Uninstall   remove it (asks for administrator only if the effect is installed)
param([switch]$Uninstall, [switch]$Quiet)
$ErrorActionPreference = 'Stop'
$target = Join-Path $env:LOCALAPPDATA 'Programs\JamesDSP'
$exe = Join-Path $target 'JamesDSP.exe'
$link = Join-Path ([Environment]::GetFolderPath('Programs')) 'JamesDSP.lnk'
$entry = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\JamesDSP'
$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$spanish = (Get-UICulture).TwoLetterISOLanguageName -eq 'es'
function Say($en, $es) { if ($spanish) { $es } else { $en } }

# The program may be running, from the installed folder or from another one.
function Stop-JamesDsp($program) {
  if ((Test-Path $program) -and (Get-Process JamesDSP -ErrorAction SilentlyContinue)) { Start-Process $program '--quit' -Wait }
}

if ($Uninstall) {
  Stop-JamesDsp $exe
  if (Test-Path 'HKLM:\SOFTWARE\JamesDSP') {
    Say 'Removing the effect from the outputs (Windows asks for permission)...' 'Quitando el efecto de las salidas (Windows pide permiso)...'
    $p = Start-Process $exe '--apo-remove all' -Verb RunAs -Wait -PassThru
    if ($p.ExitCode) { throw (Say "The effect could not be removed (error $($p.ExitCode)). Nothing else was changed." "No se pudo quitar el efecto (error $($p.ExitCode)). No se cambió nada más.") }
  }
  Remove-ItemProperty $run JamesDSP -ErrorAction SilentlyContinue
  Remove-Item $link, $entry -Recurse -Force -ErrorAction SilentlyContinue
  Set-Location $env:TEMP
  Remove-Item $target -Recurse -Force
  Remove-Item (Join-Path $env:LOCALAPPDATA 'JamesDSP') -Recurse -Force -ErrorAction SilentlyContinue # cache of the window
  Say "JamesDSP was removed. Your settings stay in $env:APPDATA\JamesDSP and $env:ProgramData\JamesDSP." "JamesDSP se quitó. Tus ajustes siguen en $env:APPDATA\JamesDSP y $env:ProgramData\JamesDSP."
  return
}

if (-not [Environment]::Is64BitOperatingSystem -or $env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { throw (Say 'JamesDSP needs 64-bit Windows on an Intel or AMD processor.' 'JamesDSP necesita Windows de 64 bits en un procesador Intel o AMD.') }
Get-ChildItem $PSScriptRoot -Recurse -File | Unblock-File
Stop-JamesDsp (Join-Path $PSScriptRoot 'JamesDSP.exe')
if ($PSScriptRoot -ne $target) {
  New-Item -ItemType Directory -Force $target | Out-Null
  # Files of an older version that no longer exist must go.
  foreach ($old in 'ui', 'assets') { Remove-Item (Join-Path $target $old) -Recurse -Force -ErrorAction SilentlyContinue }
  Copy-Item (Join-Path $PSScriptRoot '*') $target -Recurse -Force
}
$s = (New-Object -ComObject WScript.Shell).CreateShortcut($link)
$s.TargetPath = $exe; $s.WorkingDirectory = $target; $s.Save()
New-Item $entry -Force | Out-Null
$command = "powershell -NoProfile -ExecutionPolicy Bypass -File `"$target\install.ps1`" -Uninstall"
@{ DisplayName = 'JamesDSP'; DisplayIcon = $exe; DisplayVersion = (Get-Item $exe).VersionInfo.ProductVersion; Publisher = 'JamesDSP for Windows (GPL-3.0)'; InstallLocation = $target; UninstallString = $command }.GetEnumerator() |
  ForEach-Object { Set-ItemProperty $entry $_.Key $_.Value }
Set-ItemProperty $entry NoModify 1 -Type DWord; Set-ItemProperty $entry NoRepair 1 -Type DWord
Say "JamesDSP is installed in $target. It is in the Start menu." "JamesDSP quedó instalado en $target. Está en el menú Inicio."
if (-not $Quiet) { Start-Process $exe }
