# Testa, compila e publica a versao do APP_VERSION do build.bat. Os apps instalados se atualizam por ela.
#   .\release.ps1 notas.md
param([Parameter(Mandatory)][string]$NotesFile)
$ErrorActionPreference = 'Stop'
$notes = (Resolve-Path $NotesFile).Path
Set-Location $PSScriptRoot
# a tag nasce no commit do GitHub: o que esta so aqui nao entraria na release
if (git status --porcelain) { throw 'Ha mudancas sem commit' }
if (git log '@{u}..' --oneline) { throw 'Ha commits sem push' }

cmd /c "`"$PSScriptRoot\build.bat`""
if ($LASTEXITCODE) { throw 'build falhou' }
$test = Start-Process "$PSScriptRoot\ClaudeUsage.exe" -ArgumentList '--selftest' -Wait -PassThru
if ($test.ExitCode) { throw 'selftest falhou' }
$version = (Get-Item ClaudeUsage.exe).VersionInfo.ProductVersion

New-Item -ItemType Directory -Force dist | Out-Null
Compress-Archive -Force -Path ClaudeUsage.exe, install.ps1, install.cmd, LICENSE -DestinationPath dist\ClaudeUsageMonitor.zip
# o zip e para baixar; o atualizador baixa o ClaudeUsage.exe solto e confere o SHA-256 que o GitHub publica
gh release create "v$version" ClaudeUsage.exe dist\ClaudeUsageMonitor.zip --title "Claude Usage Monitor $version" --notes-file $notes
if ($LASTEXITCODE) { throw 'gh release falhou' }
