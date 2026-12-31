# Packs a finished build as an installer (.exe) and as a plain .zip, both in <build folder>\dist.
# Usage: installer\windows\package.ps1 <build folder>
#
# Certificates for Windows live in hardware or in the cloud, and every provider has its own tool to sign with them. Programs,
# installer and uninstaller are signed if the environment has its command:
#   WINDOWS_SIGN_COMMAND   the program and its arguments up to the file name, one per line
param ([Parameter (Mandatory)] [string] $Build)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

$root = Resolve-Path "$PSScriptRoot\..\.."
$Build = Resolve-Path $Build
$artefacts = "$Build\MigueloSynth_artefacts\Release"
$version = (Select-String -Path "$Build\CMakeCache.txt" -Pattern '^CMAKE_PROJECT_VERSION:STATIC=(.+)$').Matches[0].Groups[1].Value
$name = "MigueloSynth-$version-Windows"

$dist = "$Build\dist"
$work = "$Build\package"
$package = "$work\$name"
$icon = "$root\assets\icons\icon.png"

function Copy-Artefacts
{
    # Only the plugins: the linker leaves other files next to them
    foreach ($item in 'VST3\Miguelo Synth.vst3', 'CLAP\Miguelo Synth.clap', 'LV2\Miguelo Synth.lv2', 'Standalone\Miguelo Synth.exe')
    {
        $destination = "$package\$item"
        New-Item -ItemType Directory -Force (Split-Path $destination) | Out-Null
        Copy-Item -Recurse "$artefacts\$item" $destination
    }

    cmake "-DBUILD_DIR=$Build" "-DOUTPUT=$package\Third-party licences.txt" -P "$root\cmake\third-party-licences.cmake"
}

# Miguelo's icon on the dark grey of the plugin's panels, in the proportions that Inno Setup asks for
function New-WizardImage ([string] $Path)
{
    Add-Type -AssemblyName System.Drawing
    $image = [System.Drawing.Bitmap]::new(551, 1055)
    $canvas = [System.Drawing.Graphics]::FromImage($image)
    $canvas.Clear([System.Drawing.ColorTranslator]::FromHtml('#26282b'))
    $canvas.InterpolationMode = 'HighQualityBicubic'
    $canvas.DrawImage([System.Drawing.Image]::FromFile($icon), 65, 317, 421, 421)
    $image.Save($Path)
}

Remove-Item -Recurse -Force $dist, $work -ErrorAction Ignore
New-Item -ItemType Directory $dist, $work | Out-Null
Copy-Artefacts

$options = "/DVersion=$version", "/DPackage=$package", "/DIcon=$icon", "/DWizardImage=$work\wizard.png", "/O$dist", '/Qp'

if ($env:WINDOWS_SIGN_COMMAND)
{
    $sign = $env:WINDOWS_SIGN_COMMAND.Trim() -split '\s*\n'
    $program, $arguments = $sign
    Get-ChildItem -Recurse -File $package -Include *.vst3, *.clap, *.dll, *.exe | ForEach-Object { & $program $arguments $_.FullName }
    # Inno Setup reads $q as a quotation mark, $f as the file and $$ as a dollar
    $options += '/DSign', "/Ssign=$($sign.ForEach({ '$q' + $_.Replace('$', '$$') + '$q' })) `$f"
}

7z a -bso0 "$dist\$name.zip" $package

New-WizardImage "$work\wizard.png"
iscc $options "$PSScriptRoot\MigueloSynth.iss"
