<div align="center">
  <img src="assets/banner.png" alt="Claude Usage Monitor" width="520" />

  <p>
    <a href="https://github.com/luanwolf/ClaudeUsageMonitor/releases/latest"><img alt="Versão" src="https://img.shields.io/github/v/release/luanwolf/ClaudeUsageMonitor?label=vers%C3%A3o&color=D97757&style=flat-square" /></a>
    <img alt="Plataforma" src="https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4?style=flat-square&logo=windows&logoColor=white" />
    <img alt="C++" src="https://img.shields.io/badge/C%2B%2B-Win32-00599C?style=flat-square&logo=cplusplus&logoColor=white" />
    <img alt="Tamanho" src="https://img.shields.io/badge/tamanho-~480%20KB-2b3140?style=flat-square" />
    <a href="LICENSE"><img alt="Licença" src="https://img.shields.io/badge/licença-GPL--3.0-2b3140?style=flat-square" /></a>
  </p>
</div>

Veja quanto do seu limite do Claude você já gastou sem abrir nada: o Claude Usage Monitor fica na **barra de
tarefas do Windows**, ao lado do relógio, com o uso da janela de 5 horas (`5h`) e do limite semanal (`7d`).
Passe o mouse para ver o detalhe e quando cada limite renova.

Feito pela **Heyash Softwares**, a mesma do GlowBar e do LED Controller.

<p align="center">
  <img src="assets/barra.png" alt="Uso do Claude na barra de tarefas" />
</p>

<p align="center">
  <img src="assets/card-5h.png" alt="Detalhe da janela de 5 horas" width="320" />
  <img src="assets/card-semanal.png" alt="Detalhe do limite semanal" width="320" />
</p>

> [!NOTE]
> Projeto pessoal e **não oficial**, sem vínculo com a Anthropic. "Claude" é marca da Anthropic.

## Começando

1. Baixe o `ClaudeUsageMonitor.zip` na [página de releases](https://github.com/luanwolf/ClaudeUsageMonitor/releases/latest).
2. Extraia e dê dois cliques em `install.cmd`. Não precisa de administrador.
3. Se o instalador pedir, abra um **PowerShell comum** pelo menu Iniciar (não o terminal do app Claude), digite
   `claude` e faça `/login` com a sua conta Claude (Pro ou Max). Depois clique na tira e escolha _Atualizar agora_.

O instalador copia o app para `%LOCALAPPDATA%\ClaudeUsage`, faz ele abrir junto com o Windows, instala o
Claude Code de terminal (`winget install Anthropic.ClaudeCode`) se faltar e configura a barra de status do
Claude Code (com backup em `%USERPROFILE%\.claude\settings.json.bak`).

Também dá para abrir o `ClaudeUsage.exe` direto: ele se copia para a mesma pasta, cria o atalho no Menu Iniciar,
liga o início com o Windows e aparece em _Aplicativos instalados_.

> [!TIP]
> Atualização automática: um minuto depois de abrir e a cada 6 horas, o app consulta a última release aqui no
> GitHub. Se tiver versão nova, ele baixa, confere o SHA-256 do arquivo e reinicia sozinho já atualizado.

## O que dá pra fazer

### Na barra de tarefas

| Item | Detalhe |
| --- | --- |
| `5h` | Quanto você já gastou da janela de 5 horas. Fica **vermelho** a partir de 85% |
| `7d` | Quanto você já gastou do limite semanal |
| Passar o mouse | Cartão com o percentual, a barra de uso e quando o limite renova |
| Números esmaecidos | A última consulta falhou: o app mostra o último valor conhecido e tenta de novo em 30 s |

### No menu (clique na tira)

| Opção | Detalhe |
| --- | --- |
| Versão | Mostra a versão instalada |
| Atualizar agora | Consulta o uso na hora, sem esperar os 5 minutos |
| Verificar atualização | Procura uma versão nova no GitHub e instala se tiver |
| Iniciar com o Windows | Liga ou desliga a abertura junto com o Windows (vem ligado) |
| Sair | Fecha o app (ele volta a abrir no próximo login do Windows) |

O menu segue o tema **claro ou escuro** do Windows e troca na hora quando você muda o tema.

## Dicas do dia a dia

- **Números parados ou esmaecidos:** abra um PowerShell, rode `claude` e faça `/login` de novo. O app renova o
  login sozinho, mas um login revogado ou de outra conta precisa ser refeito.
- **Uso do site e do app desktop:** contam também. O app lê o mesmo dado do `/usage` do Claude Code, que soma
  tudo o que você usa com a sua conta.
- **Barra de status no terminal:** no Claude Code de terminal aparece `5h: 23% usado | semana: 88% usado`.
- **Outro PC:** é só repetir o _Começando_. Cada PC precisa do próprio login no Claude Code.

> [!IMPORTANT]
> O app usa endereços internos da Anthropic que não são documentados (`api.anthropic.com/api/oauth/usage` e a
> renovação de login do Claude Code). Se a Anthropic mudar algo, os números ficam esmaecidos até sair uma
> versão nova.
>
> O `.exe` não tem assinatura digital, então o Windows pode avisar ao abrir o download.
>
> Achou um bug? Abra uma [issue](https://github.com/luanwolf/ClaudeUsageMonitor/issues) com os passos e a
> versão do Windows.

## Desinstalar

Em _Configurações > Aplicativos > Aplicativos instalados_, procure **Claude Usage Monitor** e clique em
_Desinstalar_. O app fecha e apaga a pasta, o atalho e o início com o Windows. Se você usava a barra de status no
terminal, tire também o `statusLine` do `%USERPROFILE%\.claude\settings.json`.

## Desenvolvimento

<details>
<summary>Compilar e publicar o projeto</summary>

### Pré-requisitos

- Visual Studio 2022 Build Tools com o workload de C++ (MSVC e Windows SDK).
- [GitHub CLI](https://cli.github.com/) (`gh`) logado, só para publicar releases.
- Python com Pillow, só para redesenhar o ícone e o banner.

### Compilando

```powershell
.\build.bat
```

Gera o `ClaudeUsage.exe` na raiz com o ícone embutido. Para rodar os testes:

```powershell
Start-Process .\ClaudeUsage.exe -ArgumentList --selftest -Wait -PassThru | Select-Object ExitCode
```

`ExitCode` 0 significa que passou.

### Publicando uma versão

Suba o `APP_VERSION` no `build.bat`, faça commit e push, escreva as notas num `.md` e rode:

```powershell
.\release.ps1 notas.md
```

Compila, roda os testes, gera o zip e cria a release no GitHub com a versão do exe. Os apps instalados se
atualizam sozinhos a partir dela.

### Estrutura

```text
src/
  main.cpp               # o app: consulta do uso, renovação do login, menu e atualização automática
  widget.cpp / .h        # a tira da barra de tarefas (do BatteryHub)
  brands, i18n, ...      # o que o widget usa (do BatteryHub)
native/                  # cabeçalhos do widget (do BatteryHub)
res/
  app.ico, app.rc        # ícone e manifesto
  make_icon.py           # desenha o app.ico e o banner deste README
assets/                  # imagens deste README
build.bat                # compila com o MSVC
release.ps1              # publica uma release
install.ps1, install.cmd # instalador do zip
```

### Como funciona

- **Uso:** a cada 5 minutos, `GET api.anthropic.com/api/oauth/usage` com o login que o Claude Code de terminal
  salva em `%USERPROFILE%\.claude\.credentials.json`. O resultado vai para `%LOCALAPPDATA%\ClaudeUsage\usage.json`.
- **Login:** perto de expirar, o app renova o token do mesmo jeito que o Claude Code e grava o novo no mesmo
  arquivo, então o `claude` de terminal continua logado.
- **Barra de status:** `ClaudeUsage.exe --statusline` recebe o JSON da sessão do Claude Code e grava o mesmo
  arquivo.
- **Atualização:** lê a última release pela API do GitHub, baixa o `ClaudeUsage.exe`, confere o SHA-256 com o
  `digest` que o GitHub publica, renomeia o exe em uso para `.old`, coloca o novo no lugar e reinicia.

</details>

## Créditos

Inspirado no [BatteryHub](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor), de krisgfx9, que mostra a
bateria de mouses, fones e controles na barra de tarefas. A tira da barra de tarefas (`src/widget.cpp` e os
arquivos que ele usa) vem desse projeto, com o ícone trocado e a posição ajustada para dividir a barra com o
widget de música do GlowBar.

## Licença

GPL-3.0, a mesma do BatteryHub, de onde vem o widget. Os detalhes estão em [LICENSE](LICENSE).
