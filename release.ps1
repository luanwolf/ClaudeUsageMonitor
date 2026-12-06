# Builds a version and publishes it as a GitHub release; installed apps update themselves from it.
#   .\release.ps1 1.2.3 ["notas da versao"]
param([Parameter(Mandatory)][ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version, [string]$Notes = "Versao $Version")
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

$env:APP_VERSION = $Version
cmd /c "`"$PSScriptRoot\build.bat`""
if ($LASTEXITCODE) { throw "build falhou" }
$test = Start-Process "$PSScriptRoot\ClaudeUsage.exe" -ArgumentList '--selftest' -Wait -PassThru
if ($test.ExitCode) { throw "selftest falhou" }

New-Item -ItemType Directory -Force dist | Out-Null
Compress-Archive -Force -Path ClaudeUsage.exe, install.ps1, install.cmd, LICENSE -DestinationPath dist\ClaudeUsageMonitor.zip
gh release create "v$Version" ClaudeUsage.exe dist\ClaudeUsageMonitor.zip --title "v$Version" --notes $Notes
if ($LASTEXITCODE) { throw "gh release falhou" }
