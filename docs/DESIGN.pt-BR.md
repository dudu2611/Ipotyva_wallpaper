# Ipotyva — Diretriz Artística e Visual

> Documento vivo de identidade, interface e experiência do usuário.
> Complementa [ARCHITECTURE.pt-BR.md](ARCHITECTURE.pt-BR.md) e respeita todas as restrições técnicas (C++20, Win32/Windows SDK puro, sem frameworks de UI de terceiros, binário < 500 KB).

---

## 1. Essência da Marca

**Ipotyva** vem do tupi antigo (*ybotyra* / *ipotyba*) e significa **"flor"** ou **"florescer"**.

A identidade nasce do equilíbrio entre dois opostos:
- **Orgânico e fluido:** uma flor em movimento contínuo — leveza, cor, vida botânica no plano de fundo da área de trabalho.
- **Precisão de sistema:** engenharia enxuta em C++20/Win32, < 1% de CPU, blindado, silencioso e respeitoso com os recursos do Windows.

### Princípio-guia: *"Presença Invisível"*
1. **O protagonista é o vídeo do usuário, nunca o software.** Durante o uso normal, o Ipotyva desaparece por completo.
2. **Nativo ao Windows 10 e 11.** Quando aberto, parece um utilitário nativo do sistema operacional — limpo, imediato, sem skins artificiais, sem estética "gamer/RGB", sem fontes embutidas e sem janelas lentas.
3. **Calmo e previsível.** Nenhuma janela pop-up inesperada, nenhum `MessageBox` roubando foco de jogos ou apresentações, nenhuma animação exagerada.

---

## 2. Símbolo e Paleta de Marca (*Flor do Amanhecer*)

### 2.1 Símbolo — *"Pétala-Obturador" (Bloom Loop)*
Uma **flor geométrica minimalista de 5 pétalas suaves** dispostas em rotação harmônica, inspirada simultaneamente em:
- uma **flor desabrochando** (referência direta ao nome *Ipotyva*);
- o **obturador/íris de uma lente de vídeo** em rotação contínua (referência a *vídeo em loop*).

Duas **sépalas/folhas translúcidas em Verde-Mata** abraçam discretamente a curva inferior da flor no ícone principal, trazendo equilíbrio botânico sem perder a silhueta compacta e limpa em tamanhos reduzidos.

### 2.2 Paleta Oficial de Marca (Aprovada)

A paleta de marca é aplicada no **ícone do aplicativo**, no **instalador MSI** e na **identidade do GitHub**. Na janela de configurações, respeitamos sempre o tema e a cor de destaque do Windows do usuário.

| Papel | Nome | Hex | Uso principal |
|---|---|---|---|
| **Luz / Calor** | **Âmbar-Pólen** | `#F28C52` | Borda iluminada das pétalas e gradiente quente |
| **Primária Floral** | **Rosa-Ipê** | `#D94E73` | Corpo principal das pétalas e destaque da marca |
| **Profundidade Floral** | **Orquídea** | `#8E3B7E` | Sobreposição e profundidade entre pétalas |
| **Contraste Botânico** | **Verde-Mata** | `#2EA67D` *(luz `#3DC496` · sombra `#1D755C`)* | Sépalas/folhas no ícone, equilíbrio cromático no instalador/banners e status "ativo" em peças de marca |
| **Base Escura** | **Ardósia-Noite** | `#161B22` | Fundos de banner, instalador MSI e social preview |
| **Base Clara** | **Pétala-Clara** | `#F7F8FA` | Fundos claros de documentação e apresentações |

> **Regra de proporção (70 / 20 / 10):** o gradiente floral quente (`Âmbar-Pólen → Rosa-Ipê → Orquídea`) conduz ~70% do destaque visual, o **Verde-Mata** entra como contraponto orgânico fresco (~20%, com subtom jade-esmeralda para nunca remeter a vermelho+verde natalino), e os neutros (`Ardósia-Noite` / `Pétala-Clara`) sustentam o espaço negativo.

### 2.3 Pacote de Ícones do Aplicativo
- **Ícone principal (`res/ipotyva.ico`):** formato `.ico` com camadas PNG de `16, 20, 24, 32, 40, 48, 64, 128, 256 px`. Estilo Fluent moderno (profundidade sutil, translucidez suave entre pétalas e folhas, sem contorno preto duro). Em `16–20 px`, a silhueta é simplificada mantendo leitura imediata.
- **Ícone da bandeja (`res/tray_*.ico`):** glifo **monocromático geométrico** simplificado (flor de 5 pétalas em traço limpo, otimizado pixel a pixel para `16, 20, 24, 32 px`), adaptando-se automaticamente ao tema da barra de tarefas (`SystemUsesLightTheme`):
  - Barra de tarefas escura → `#FFFFFF` (92% opacidade)
  - Barra de tarefas clara → `#1A1A1A` (90% opacidade)

| Estado na Bandeja | Representação Visual | Tooltip (`pt-BR` / `en-US`) |
|---|---|---|
| **Reproduzindo** | Flor preenchida nítida | `Ipotyva — Em reprodução` / `Ipotyva — Playing` |
| **Pausado (manual ou auto)** | Contorno vazado da flor + indicador discreto `❚❚` no canto inferior direito | `Ipotyva — Pausado (tela cheia)` / `Ipotyva — Paused (fullscreen)` |
| **Sem vídeo** | Contorno suave de baixa opacidade | `Ipotyva — Nenhum vídeo selecionado` / `Ipotyva — No video selected` |
| **Erro / Alerta** | Flor + ponto âmbar `#F59E0B` ou vermelho `#EF4444` no canto inferior direito | `Ipotyva — Erro ao abrir vídeo` / `Ipotyva — Failed to open video` |

---

## 3. Sistema Visual da Interface (Win32 Puro)

A interface de configurações **não** usa bibliotecas externas (sem Qt, WinUI, Electron ou WebView2). Mesmo assim, entrega aparência nativa moderna de Windows 11/10 usando recursos do próprio DWM e Win32.

### 3.1 Temas, Superfícies e Acessibilidade

A janela consulta `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\AppsUseLightTheme`, a cor de destaque do DWM e `SPI_GETHIGHCONTRAST`, atualizando ao vivo em `WM_SETTINGCHANGE` e `WM_DWMCOLORIZATIONCOLORCHANGED`.

| Token | Modo Claro | Modo Escuro | Alto Contraste |
|---|---|---|---|
| **Fundo da janela** | Mica (Win11 22H2+) · fallback `#F3F3F3` | Mica Dark (Win11 22H2+) · fallback `#202020` | `GetSysColor(COLOR_WINDOW)` |
| **Superfície de cartão** | `#FFFFFF` (alpha 85% sobre Mica) | `#2B2B2B` (alpha 80% sobre Mica) | `GetSysColor(COLOR_WINDOW)` |
| **Borda de cartão (`1px`)** | `#E5E5E5` | `#383838` | `GetSysColor(COLOR_WINDOWFRAME)` |
| **Texto primário** | `#1B1B1B` | `#FFFFFF` | `GetSysColor(COLOR_WINDOWTEXT)` |
| **Texto secundário** | `#5C5C5C` | `#A6A6A6` | `GetSysColor(COLOR_GRAYTEXT)` |
| **Cor de destaque** | Accent Color do Windows (fallback `#0067C0`) | Accent Color do Windows (fallback `#60CDFF`) | `GetSysColor(COLOR_HIGHLIGHT)` |
| **Status: Ativo** | `#1D755C` *(Verde-Mata escuro)* | `#3DC496` *(Verde-Mata luminoso)* | `COLOR_HIGHLIGHT` |
| **Status: Pausado** | `#9D5D00` | `#FCE100` | `COLOR_GRAYTEXT` |
| **Status: Erro** | `#C42B1C` | `#FF99A4` | `COLOR_HIGHLIGHT` |

### 3.2 Recursos Nativos de Janela (DWM)
- **Barra de título escura:** `DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, ...)` (Win10 2004+ e Win11).
- **Material Mica:** `DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, DWMSBT_MAINWINDOW)` no Win11 22H2+ (build 22621+), degradando graciosamente para fundo sólido limpo no Win10 e Win11 21H2.
- **Cantos arredondados:** nativos do Windows 11 (`DWMWCP_DEFAULT`), retos no Windows 10.
- **Tema dos controles Win32:** `SetWindowTheme(ctrl, L"DarkMode_Explorer", nullptr)` no modo escuro (quando suportado) e pintura limpa via `WM_CTLCOLOR*` + Direct2D/GDI para cartões e controles sem serrilhado, preservando navegação por teclado (`Tab`, `Space`, `Enter`, `Esc`) e acessibilidade MSAA/UIA.

### 3.3 Tipografia e Ícones de UI (100% Sistema)
- **Família tipográfica:** `SystemParametersInfoW(SPI_GETNONCLIENTMETRICS)` → `Segoe UI Variable` no Windows 11, `Segoe UI` no Windows 10. Zero fontes empacotadas.
- **Escala tipográfica (DIPs @ 96 DPI):**
  - Título do cabeçalho: `18 px` SemiBold (600)
  - Título de seção/cartão: `14 px` SemiBold (600)
  - Rótulos e controles: `13–14 px` Regular (400)
  - Metadados e descrições: `12 px` Regular (400), cor secundária
- **Iconografia de botões/controles:** glifos de `Segoe Fluent Icons` (Win11) com fallback automático para `Segoe MDL2 Assets` (Win10). Nitidez vetorial em qualquer DPI (100% a 300%).

### 3.4 Grade, Espaçamento e DPI
- **Unidade base:** grade de **4 DIPs** (múltiplos principais: `8, 12, 16, 20, 24 DIPs`).
- **Margem externa:** `20 DIPs` · **Entre cartões:** `12 DIPs` · **Padding interno:** `16 DIPs`.
- **Raio dos cantos internos:** `8 DIPs` nos cartões, `4 DIPs` nos botões/miniaturas.
- **DPI:** `PerMonitorV2` completo (`MulDiv(dip, dpi, 96)` na criação e em `WM_DPICHANGED`).

---

## 4. Layout da Janela de Configurações (Aprovado — Escopo v1)

Janela única enxuta (**`500 × 620 DIPs`**), sem abas nem menus laterais na v1:

```text
┌──────────────────────────────────────────────────────────┐
│  [🌸] Ipotyva                                      v1.0  │
│  ● Em reprodução · 2 monitores                           │
├──────────────────────────────────────────────────────────┤
│  VÍDEO ATUAL                                             │
│  ┌──────────────────────┐  aurora_boreal.mp4             │
│  │                      │  1920×1080 · 60 fps · H.264    │
│  │  (miniatura estática │  14,2 MB                       │
│  │     16:9 do vídeo)   │                                │
│  └──────────────────────┘  [ Escolher vídeo… ]           │
│                            [ Pausar ]  [ Remover ]       │
├──────────────────────────────────────────────────────────┤
│  EXIBIÇÃO                                                │
│  Ajuste na tela            [ Preencher (recortar)  ▾ ]   │
│  Monitores                 Mesmo vídeo em loop (2 telas) │
├──────────────────────────────────────────────────────────┤
│  ECONOMIA E PAUSAS AUTOMÁTICAS                           │
│  [✓] Pausar com aplicativo em tela cheia                 │
│  [✓] Pausar na bateria ou economia de energia            │
│  [✓] Pausar em Área de Trabalho Remota (RDP)             │
│  Tela bloqueada e monitor desligado pausam sempre.       │
├──────────────────────────────────────────────────────────┤
│  SISTEMA                                                 │
│  [✓] Iniciar com o Windows                               │
│  Idioma                    [ Automático (Sistema)  ▾ ]   │
│                                                          │
│  Pasta de logs  ·  Restaurar wallpaper  ·  Sobre (GPLv3) │
└──────────────────────────────────────────────────────────┘
```

### Decisões de UX na Janela
- **Miniatura estática, não um segundo player:** ao carregar um vídeo, capturamos 1 frame estático para o preview da janela. Zero consumo extra de GPU enquanto a janela está aberta.
- **Aplicação instantânea (sem botão "Salvar"):** toda mudança (vídeo, modo de ajuste, toggles, idioma) é aplicada imediatamente e gravada atomicamente no INI.
- **Acessibilidade por teclado:** ordem de `Tab` lógica de cima para baixo, `Esc` e `Alt+F4` fecham a janela mantendo o app rodando na bandeja. Somente "Sair" no menu da bandeja encerra o processo.

---

## 5. Internacionalização (`pt-BR` e `en-US`)

A v1 oferece suporte nativo completo a **Português (Brasil)** e **Inglês (EUA)** sem nenhuma biblioteca externa:
- **Detecção automática:** na inicialização, consulta `GetUserDefaultUILanguage()`. Se `PRIMARYLANGID(lang) == LANG_PORTUGUESE`, usa `pt-BR`; caso contrário, usa `en-US`.
- **Sobrescrita opcional:** no cartão *Sistema* da janela de configurações (e em `config.ini` via `language = auto | pt-BR | en-US`), o usuário pode fixar o idioma desejado, com atualização imediata da interface e do menu da bandeja sem reiniciar.
- **Implementação (módulo `i18n/Strings`):** tabela tipada `constexpr` indexada por `enum class StringId` com checagem em tempo de compilação (`static_assert` garantindo 100% de paridade entre `pt-BR` e `en-US`), zero alocações no heap e cobertura por testes unitários.
- **Layout resiliente:** rótulos e botões são dimensionados com folga para ambos os idiomas (textos em português tendem a ser ~15–20% mais longos que em inglês), sem truncamento em nenhuma escala de DPI.

---

## 6. Menu da Bandeja (Tray) e Comportamento Visual no Desktop

### 6.1 Interação na Bandeja
- **Clique esquerdo (ou duplo clique):** abre/traz para frente a janela de configurações.
- **Clique direito:** menu nativo compacto (respeitando modo escuro do Windows):
  1. **Configurações…** / **Settings…** *(negrito / padrão)*
  2. **Escolher vídeo…** / **Choose video…**
  3. ─────────
  4. **Pausar** / **Retomar** *(com motivo se pausado automaticamente, ex.: `Pausado (tela cheia)`)*
  5. ─────────
  6. **Sair e restaurar wallpaper** / **Exit and restore wallpaper**

### 6.2 Micro-transições no Wallpaper (Direct3D 11)
- **Entrada suave (fade-in):** ao anexar o wallpaper ou trocar de vídeo, fade-in rápido de **`~240 ms`** (curva ease-out) para eliminar qualquer piscada preta no `WorkerW`.
- **Pausa limpa:** congela o último frame nítido na tela com **0% de CPU/GPU** (sem piscar nem apagar o fundo).
- **Saída limpa:** restaura o wallpaper estático original do Windows via `SystemParametersInfoW(SPI_SETDESKWALLPAPER)` e encerra a janela do `WorkerW` sem resíduos visuais.
- **Notificações de erro:** via notificação discreta da bandeja (`NIF_INFO`), localizada em `pt-BR`/`en-US`, nunca `MessageBox` roubando foco fora da janela de configurações.

---

## 7. Diretriz do Instalador (MSI / WiX) e Marca no GitHub

### 7.1 Instalador MSI (M5)
- **Fluxo mínimo:** Boas-vindas → Pasta de destino & opções (`Iniciar com o Windows`) → Progresso → Concluído (`Abrir Ipotyva agora`).
- **Artes do instalador:**
  - Dialog bitmap (`493×312 px`): painel esquerdo em **Ardósia-Noite (`#161B22`)** com o símbolo *Flor do Amanhecer* (pétalas coral-ipê + folhas Verde-Mata) em destaque limpo e halo botânico sutil; área direita em branco puro para legibilidade nativa do MSI.
  - Top banner (`493×58 px`): faixa branca limpa com o mini-símbolo *Ipotyva* alinhado à direita.
- **Desinstalação limpa:** encerra instância em execução, restaura o wallpaper original e pergunta se deseja remover `%LOCALAPPDATA%\Ipotyva`.

### 7.2 Identidade Open-Source (GitHub)
- **Social Preview (`1280×640 px`):** fundo `#0D1117` / `#161B22`, símbolo *Flor do Amanhecer* com acento **Verde-Mata**, nome em sans-serif geométrica limpa e subtítulo curto (*"Lightweight, hardened video wallpaper for Windows 10/11 · C++20 & Win32"*).
- **README:** logo centralizado, badges discretos (CI, License GPLv3, Windows 10/11 x64/ARM64), screenshot real lado a lado (Claro + Escuro) e medição real de CPU/RAM.

---

## 8. Checklist de Assets por Marco

| Marco | Assets necessários |
|---|---|
| **M2 / M3** | Fade-in de 240 ms no compositor D3D11 |
| **M5 (UX & Instalador)** | Módulo `i18n/Strings` (`pt-BR` + `en-US`), `res/ipotyva.ico` (multi-res), `res/tray_{light,dark}_{active,paused,idle,error}.ico`, janela de configurações Win32 com Claro/Escuro/Mica/Alto Contraste, banners do instalador WiX |
| **v1.0 (Público)** | Social preview do GitHub, screenshots reais (Claro + Escuro), arte do README |
