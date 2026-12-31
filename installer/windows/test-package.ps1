# Installs the package on this computer, starts the app and uninstalls everything again.
# Usage: installer\windows\test-package.ps1 <installer.exe>
param ([Parameter (Mandatory)] [string] $Installer)

$ErrorActionPreference = 'Stop'

$app = "$env:ProgramFiles\Miguelo Synth"
$files = "$env:CommonProgramFiles\VST3\Miguelo Synth.vst3\Contents\x86_64-win\Miguelo Synth.vst3",
         "$env:CommonProgramFiles\CLAP\Miguelo Synth.clap",
         "$env:CommonProgramFiles\LV2\Miguelo Synth.lv2\manifest.ttl",
         "$app\Miguelo Synth.exe"

function Invoke-Setup ([string] $Program)
{
    $process = Start-Process $Program '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait -PassThru
    if ($process.ExitCode) { throw "$Program ended with exit code $($process.ExitCode)" }
}

Invoke-Setup $Installer
$missing = $files | Where-Object { -not (Test-Path $_) }
if ($missing) { throw "Not installed: $missing" }

$process = Start-Process "$app\Miguelo Synth.exe" -PassThru
Start-Sleep 5
if ($process.HasExited) { throw "The app quit by itself with exit code $($process.ExitCode)" }
$process.Kill()
$process.WaitForExit()

Invoke-Setup "$app\unins000.exe"
$leftovers = $files | Where-Object { Test-Path $_ }
if ($leftovers) { throw "Not removed: $leftovers" }
