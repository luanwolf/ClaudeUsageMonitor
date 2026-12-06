# Claude Usage Monitor

Mostra na barra de tarefas do Windows quanto você já gastou dos limites do Claude: a janela de 5 horas (`5h`) e o
limite semanal (`7d`). Em 85% ou mais o `5h` fica vermelho. Passe o mouse para ver quando cada limite renova.

![Claude Usage Monitor na barra de tarefas](res/screenshot.png)

> Projeto pessoal e **não oficial**, sem vínculo com a Anthropic. "Claude" é marca da Anthropic.

## Instalar

1. Baixe o `ClaudeUsageMonitor.zip` da [última versão](https://github.com/luanwolf/ClaudeUsageMonitor/releases/latest).
2. Extraia e dê dois cliques em `install.cmd` (não precisa de administrador). Ele:
   - copia o `ClaudeUsage.exe` para `%LOCALAPPDATA%\ClaudeUsage` e faz ele abrir junto com o Windows;
   - instala o Claude Code de terminal (`winget install Anthropic.ClaudeCode`) se faltar;
   - configura a barra de status do Claude Code (backup em `%USERPROFILE%\.claude\settings.json.bak`).
3. Se o instalador pedir, abra um PowerShell comum (não o terminal do app Claude), rode `claude` e faça `/login`
   com a sua conta Claude (Pro/Max).

O app é um único `.exe` sem assinatura digital: o Windows pode avisar ao abrir um arquivo baixado da internet.

## Menu

Clique na tira: *Atualizar agora*, *Verificar atualização* e *Sair*. O menu segue o tema claro / escuro do Windows.

## Atualização automática

Um minuto depois de abrir e a cada 6 horas, o app consulta a última release deste repositório. Se houver uma versão
mais nova, baixa o `ClaudeUsage.exe` dela, confere o SHA-256 com o que o GitHub publica para o arquivo, troca o
executável e reinicia sozinho. *Verificar atualização* faz isso na hora.

## Como os dados são lidos

- A cada 5 minutos o app consulta `api.anthropic.com/api/oauth/usage` (o mesmo dado do `/usage` do Claude Code) com o
  login que o Claude Code de terminal salva em `%USERPROFILE%\.claude\.credentials.json`. Quando esse login expira,
  o app o renova do mesmo jeito que o Claude Code e grava o novo no mesmo arquivo.
- O Claude Code de terminal também chama `ClaudeUsage.exe --statusline` como barra de status, que mostra
  `5h: 23% usado | semana: 88% usado` e grava os mesmos números.
- Esses endereços não são documentados. Se a Anthropic mudar algo, os números ficam esmaecidos com o último valor;
  rodar `claude` e fazer `/login` de novo costuma resolver.

## Desinstalar

*Sair* no menu, apague `%LOCALAPPDATA%\ClaudeUsage`, o valor `ClaudeUsageMonitor` em
`HKCU\Software\Microsoft\Windows\CurrentVersion\Run` e o `statusLine` do `%USERPROFILE%\.claude\settings.json`.

## Compilar e publicar

- `build.bat` compila com o Visual Studio 2022 Build Tools. `ClaudeUsage.exe --selftest` roda os testes.
- `release.ps1 1.2.3` compila a versão, gera o zip e publica a release `v1.2.3` com `gh`. Os apps instalados se
  atualizam sozinhos a partir dela.
- `python res/make_icon.py` redesenha o ícone.

## Créditos

Inspirado no [BatteryHub](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor) de krisgfx9. A tira da barra
de tarefas (`src/widget.cpp` e os arquivos que ele usa: `brands`, `i18n`, `devices.h`, `myfinder_layout.h`,
`native/`) vem desse projeto, só com o ícone trocado. Por isso este projeto também é **GPLv3** (veja `LICENSE`).
