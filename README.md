<div align="center">

<img src="docs/logo.png" width="96" alt="Screen Time Desktop" />

# Screen Time Desktop

**O "Tempo de Uso" do celular, agora no seu PC.**
Saiba quanto tempo você *realmente* passa no computador, quanto disso é trabalho e quanto é lazer.

[![Download](https://img.shields.io/badge/Baixar%20para%20Windows-v1.0.0-1b1e26?style=for-the-badge&logo=windows&logoColor=white)](https://github.com/gustavocoimbradev/screen-time-desktop/releases/latest)

![Windows 10/11](https://img.shields.io/badge/Windows-10%20%7C%2011-2b2f3a?style=flat-square)
![Tamanho](https://img.shields.io/badge/instalador-~280%20KB-2b2f3a?style=flat-square)
![RAM](https://img.shields.io/badge/RAM%20na%20bandeja-~1%20MB-34d399?style=flat-square)
![Feito em C](https://img.shields.io/badge/feito%20em-C%20puro-2b2f3a?style=flat-square)
![Licença MIT](https://img.shields.io/badge/licen%C3%A7a-MIT-2b2f3a?style=flat-square)

<br/>

<img src="docs/month.png" width="860" alt="Visão mensal do Screen Time Desktop" />

</div>

---

## Por que existe

O computador fica ligado o dia inteiro, mas você não fica na frente dele o dia inteiro. Contar "tempo de PC ligado" engana.
O **Screen Time Desktop** mede só o **uso real**, e separa o que é necessário (trabalho, estudo) do que é lazer (jogos, vídeos, redes). Afinal, 8 horas trabalhando não é o mesmo que 8 horas jogando.

<table>
<tr>
<td width="50%" valign="top">

### Na bandeja, sempre à mão

Um clique no ícone abre um resumo flutuante: o tempo de hoje, a divisão por categoria, os últimos 7 dias e a comparação com a sua média.

O próprio ícone mostra o tempo de hoje **direto na barra de tarefas**, com uma barrinha que fica verde, âmbar ou vermelha.

<img src="docs/tray.png" width="300" alt="Tempo de hoje no ícone da bandeja" />

</td>
<td width="50%" align="center">

<img src="docs/popup.png" width="300" alt="Resumo flutuante na bandeja" />

</td>
</tr>
</table>

## Como ele sabe que você está usando

Nada de contar tempo com o PC ligado. O app pergunta ao Windows **quando foi o último input** (teclado, mouse, toque, caneta), uma consulta de custo zero, sem hooks e sem ler o que você digita.

```mermaid
flowchart LR
    A[Input<br/>teclado ou mouse] --> B{Quanto tempo<br/>desde o último input?}
    B -- "até 5 min" --> C[Conta tudo<br/>você estava lendo,<br/>pensando, assistindo]
    B -- "mais de 5 min" --> D[Você saiu<br/>conta só 30 s]
    E[Tela bloqueada,<br/>suspensão, desligado] --> F[Nunca conta]
    G[Vídeo em tela cheia<br/>mantendo a tela ligada] --> C
```

- **Pausas curtas contam.** Clicou e ficou lendo? Você estava ali, então o tempo entra.
- **Ausência não conta.** Saiu para almoçar com o PC ligado? Só os primeiros 30 segundos entram.
- **Filme em tela cheia conta**, mesmo sem mexer o mouse.
- **Bloqueio, suspensão e desligamento** nunca contam.

## Seu histórico desde o primeiro minuto

Instalou hoje? Os **últimos dias já aparecem**. Durante a instalação o app lê o registro de atividade que o próprio Windows mantém (SRUM) e reconstrói o uso dos dias anteriores **a partir de input real**, aplicando a mesma regra de pausas.

> Sem estimativas: se não há registro real de um dia, ele simplesmente não aparece. Dias importados mostram o selo *Histórico do Windows*.

## Trabalho é trabalho, lazer é lazer

Na primeira abertura você conta como usa o computador:

<div align="center">
<img src="docs/onboarding.png" width="760" alt="Escolha do perfil de uso" />
</div>

Cada app é classificado automaticamente em **Trabalho/Estudo**, **Jogos**, **Entretenimento** ou **Outros** (IDEs, Office, Slack, Steam, Valorant, Spotify, Netflix...). Nos navegadores vale o título da aba: YouTube é entretenimento, GitHub é trabalho.

Se o seu perfil inclui trabalho ou estudo, **só o lazer é julgado**. O tempo de trabalho aparece em cinza neutro, porque não tem escapatória.

## Cores que significam algo

Nada de cor decorativa. A cor diz como o dia foi **em relação à sua própria média**:

| | Significado |
|---|---|
| 🟩 **Verde** | abaixo da sua média |
| 🟨 **Âmbar** | na média (±10%) |
| 🟥 **Vermelho** | acima da sua média |
| ⬜ **Cinza** | o que não é bom nem ruim: trabalho, botões, estrutura |

## Um ano inteiro de relance

<div align="center">
<img src="docs/year.png" width="860" alt="Mapa do ano no estilo GitHub" />
</div>

Mapa do ano no estilo GitHub, média diária por mês, dia mais longo e comparação com o período anterior. Clique em qualquer dia para ver os detalhes hora a hora.

## Leve de verdade

Escrito em **C puro** sobre a API do Windows, sem Electron, sem .NET, sem runtime.

| | |
|---|---|
| Executável | **~200 KB** |
| Instalador | **~280 KB** |
| RAM parado na bandeja | **~0,5 a 1,5 MB** |
| RAM com a janela aberta | ~25 MB, liberados ao fechar |
| CPU | uma consulta a cada 2 s, praticamente zero |
| Gráficos | Direct2D carregado **só** enquanto uma janela está aberta |

## Privacidade

- **100% local.** O app não tem nenhum código de rede.
- Não registra teclas, telas nem conteúdo, só **quando** houve input e qual app estava em primeiro plano.
- Os dados ficam em `%LOCALAPPDATA%\Screen Time Desktop`, em arquivos de texto simples.

## Instalação

1. Baixe o **[instalador mais recente](https://github.com/gustavocoimbradev/screen-time-desktop/releases/latest)**.
2. Execute e aceite o pedido de administrador. Ele é necessário para instalar em *Arquivos de Programas* e para ler o histórico de atividade do Windows.
3. Pronto: o app inicia com o Windows e fica na bandeja, ao lado do relógio.

Para desinstalar, use *Configurações › Apps*. O desinstalador pergunta se você quer manter o seu histórico.

## Compilando

Requer `mingw-w64` (testado no Ubuntu/WSL). O NSIS é baixado localmente, sem root.

```bash
./build.sh              # build/ScreenTimeDesktop.exe
./build.sh --installer  # + dist/ScreenTimeDesktop-Setup-1.0.0.exe
```

<details>
<summary><b>Estrutura do código</b></summary>

| Arquivo | Responsabilidade |
|---|---|
| `src/tracker.c` | detecção de uso real (último input, pausas, mídia, bloqueio) |
| `src/category.c` | classificação de apps/abas e perfil de uso |
| `src/history.c` | importação do histórico do Windows (SRUM, via `esent.dll`) |
| `src/store.c` | armazenamento por dia, hora e categoria |
| `src/gfx.c` | camada Direct2D/DirectWrite carregada sob demanda e ícones SVG |
| `src/ui.c` | flyout da bandeja |
| `src/mainwin.c` | janela principal, calendário, mapa do ano e perfil |
| `src/main.c` | ciclo de vida, bandeja e ícone dinâmico |
| `tools/gen_icons.py` | converte os ícones [Lucide](https://lucide.dev) em caminhos vetoriais embutidos |

</details>

## Licença

[MIT](LICENSE). Ícones por [Lucide](https://lucide.dev) (ISC).
