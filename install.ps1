# Installs Claude Usage Monitor for the current user (no admin): copies ClaudeUsage.exe to
# %LOCALAPPDATA%\ClaudeUsage, starts it with Windows and sets it as Claude Code's status line.
$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot 'ClaudeUsage.exe'
if (-not (Test-Path $src)) { throw "ClaudeUsage.exe nao encontrado ao lado do install.ps1" }
$dir = Join-Path $env:LOCALAPPDATA 'ClaudeUsage'
$exe = Join-Path $dir 'ClaudeUsage.exe'

Get-Process ClaudeUsage -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500
New-Item -ItemType Directory -Force $dir | Out-Null
Copy-Item $src $exe -Force
Unblock-File $exe

# Start with Windows
Set-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name 'ClaudeUsageMonitor' -Value "`"$exe`""

# Claude Code status line (backs up settings.json first)
$claudeDir = Join-Path $env:USERPROFILE '.claude'
$settings = Join-Path $claudeDir 'settings.json'
New-Item -ItemType Directory -Force $claudeDir | Out-Null
$json = if (Test-Path $settings) { Copy-Item $settings "$settings.bak" -Force; Get-Content $settings -Raw | ConvertFrom-Json } else { [pscustomobject]@{} }
if ($null -eq $json) { $json = [pscustomobject]@{} }
$cmd = '"' + ($exe -replace '\\', '/') + '" --statusline'
$json | Add-Member -NotePropertyName statusLine -NotePropertyValue ([pscustomobject]@{ type = 'command'; command = $cmd }) -Force
[IO.File]::WriteAllText($settings, ($json | ConvertTo-Json -Depth 50), (New-Object Text.UTF8Encoding $false))

# Claude Code CLI: its saved login is what the monitor uses to read the usage
if (-not (Get-Command claude -ErrorAction SilentlyContinue)) {
    Write-Host "Instalando o Claude Code de terminal..."
    winget install --id Anthropic.ClaudeCode -e --scope user --accept-package-agreements --accept-source-agreements
}

Start-Process $exe
Write-Host "Instalado em $exe (inicia com o Windows; barra de status do Claude Code configurada)."
if (-not (Test-Path (Join-Path $claudeDir '.credentials.json'))) {
    Write-Host ""
    Write-Host "FALTA UM PASSO para o monitor mostrar seu uso:" -ForegroundColor Yellow
    Write-Host "  1. Abra um NOVO PowerShell pelo menu Iniciar (nao o terminal do app Claude)."
    Write-Host "  2. Digite: claude   (se pedir, digite /login)"
    Write-Host "  3. Escolha a conta Claude (assinatura Pro/Max), nao a chave de API, e faca login no navegador."
    Write-Host "  4. Depois clique na tira do Claude na barra de tarefas e escolha 'Atualizar agora'."
}
