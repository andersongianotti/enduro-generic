# Enduro

Um jogo de motocross contra o tempo inspirado no clássico **Enduro** (Atari, 1982), feito em **C puro** usando apenas a API do Windows (Win32) — sem nenhuma biblioteca externa.

Pilotar a moto por um terreno ondulado que fica cada vez mais difícil: acelere nas subidas, decole nos lombos e aterrisse com o piloto inclinado certo. Desvie de pedras, troncos, cercas e árvores caídas. Cada batida custa **3 segundos** de penalidade.

## Como jogar

| Tecla | Ação |
|---|---|
| `↑` / `W` / `Espaço` | Acelerar |
| `↓` / `S` | Frear |
| `←` / `→` ou `A` / `D` | Inclinar o piloto no ar (estabilidade no pouso) |
| `Esc` | Sair |
| `Enter` | Jogar de novo (tela final) |

### Mecânica

- O motor só puxa com a seta para cima pressionada — solte para deixar a moto rolar
- A gravidade do terreno faz a velocidade: descidas aceleram, subidas freiam
- Se a subida for rápida demais, a moto **decola** — no ar use `←`/`→` para inclinar
- Pouso com impacto forte ou inclinação errada = **queda** (+3s de tempo)
- O cenário muda de **dia para o pôr do sol** conforme a distância
- Distância máxima da fase: **3 km** (60.000 px / 50)

## Como compilar

Precisa apenas de um compilador C para Windows (MinGW gcc, WinLibs, MSYS2 etc.).

### Opção 1 — linha de comando (MinGW)

```bash
gcc -O2 -o enduro.exe enduro.c -lgdi32 -luser32 -mwindows -lm
```

### Opção 2 — Baixar o executável pronto

O GitHub Actions compila o jogo a cada push e publica o `.exe` em **Releases**. Baixe `enduro.exe` e execute — não precisa instalar nada.

## Estrutura do código

Tudo em um único arquivo: `enduro.c`

- **Terreno**: heightfield gerado por funções senoidais + ruído, suavizado — dificuldade cresce com a distância
- **Física**: aceleração, gravidade do terreno, decolagem/aterrissagem com checagem de inclinação
- **Render**: desenho direto com GDI, ciclo dia/entardecer, paralaxe e cenografia procedural

## Requisitos

- Windows (qualquer versão moderna)
- Nenhuma dependência em runtime — o `.exe` é standalone
