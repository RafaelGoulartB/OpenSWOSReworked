# REALISTIC V2

A V2 funciona nas partidas locais e no treino de posse. O modo clássico e as partidas em rede mantêm as regras anteriores. A página do jogo pode ser servida pela rede local para jogar no navegador de outro computador.

## Começar

No amistoso do navegador, escolha a pasta `assets` do OpenSWOS Setup, incluindo as subpastas. A versão para PC aceita `sound_dos`. Os arquivos são lidos no computador de quem joga. Se o navegador bloquear o controle na rede, use **Baixar para jogar offline**, abra o HTML baixado e pressione um botão com a página em foco.

Entre em **Friendly**, escolha as equipes e atribua um jogador humano ao seu time. Na versão nativa selecione **REALISTIC** em **Options → Settings → Gameplay** ou inicie com `--gameplay=realistic`. A página do amistoso já seleciona esse modo.

Para experimentar o ritmo, comece com as duas equipes em **Possession** e **Tempo** no nível 1 ou 2. Receba com o analógico solto para amortecer. Mantenha LT, espere o marcador se aproximar e use RB para oferecer uma opção curta. Passe e desloque o jogador com LB + A para uma tabela. Experimente depois o adversário em **Pressing** para comparar a pressão na saída de bola.

## Com a bola

A direção do analógico é contínua. As animações ainda representam oito orientações. O direcional digital e o teclado continuam com oito direções. Segure o botão da jogada e solte para bater. A carga chega ao máximo em 0,6 s.

| Jogada | Xbox | PlayStation | Teclado P1 |
| --- | --- | --- | --- |
| Passe rasteiro | A | ✕ | Ctrl |
| Passe forte | RB + A | R1 + ✕ | V + Ctrl |
| Passe em profundidade | Y | △ | G |
| Profundidade por cima | LB + Y | L1 + △ | Z + G |
| Lançamento ou cruzamento | X | □ | B |
| Cruzamento rasteiro | X duas vezes | □ duas vezes | B duas vezes |
| Pedir infiltração ou apoio curto | LB ou RB | L1 ou R1 | Z ou V |
| Tabela | LB + A | L1 + ✕ | Z + Ctrl |
| Proteger e girar | LT + direção | L2 + direção | C + direção |
| Condução técnica | LT + RT | L2 + R2 | C + Shift |
| Correr | RT | R2 | Shift |
| Corte direcionado | Analógico direito | Analógico direito | I J K L |
| Toque longo disputável | RT + analógico direito | R2 + analógico direito | Shift + I J K L |
| Chute | B | ○ | X |
| Chute colocado | RB + B | R1 + ○ | V + X |
| Cavadinha | LB + B | L1 + ○ | Z + X |
| Chute potente | RT + B | R2 + ○ | Shift + X |
| Chute rasteiro | B duas vezes | ○ duas vezes | X duas vezes |

Para finalizar de primeira, pressione o chute pouco antes de receber. Em um passe da própria equipe, o jogo guarda o pedido por até 240 ms quando a bola já está perto do receptor. Para fingir um chute, pressione passe enquanto ainda segura chute. A combinação inversa finge um passe. Para um toque duplo, solte o primeiro toque rapidamente e repita em até 120 ms. Remapeamentos de passe e banco têm prioridade sobre os botões padrão.

## Sem a bola

| Comando | Xbox | PlayStation | Teclado P1 |
| --- | --- | --- | --- |
| Conter ou conter em velocidade | LT ou LT + RT | L2 ou L2 + R2 | C ou C + Shift |
| Desarmar em pé | A | ✕ | Ctrl |
| Carrinho direcionado | B | ○ | X |
| Trocar de defensor | LB | L1 | Z |
| Escolher pela direção | Analógico direito | Analógico direito | I J K L |
| Pressão de companheiro | RB | R1 | V |
| Saída do goleiro | Y | △ | G |

No treino 4 × 3, use **Start / P** para ajustar a força, a linha de mira e as assistências. **L3 / Tab** alterna a marcação e **Back / R** reinicia a jogada. Espaço também passa e desarma. No amistoso, R continua sendo replay. O treino não tem goleiros, gols nem impedimento.

## Ajustes do amistoso

Abra **Options → Settings → REALISTIC V2**. As escolhas ficam no `SWOS.ini`. No navegador a persistência depende do armazenamento local.

- **Passing** reúne assistência de passe (manual, 6°, 8° ou 10°), força de 80% a 140% e linha de mira. A configuração inicial usa 8° e 110%. Dentro do ângulo disponível a direção pesa mais que a distância. Fora dele é possível passar no espaço.
- **Shot Assist** vai de 0° a 12°, com 6° inicialmente. Zero desativa a correção de mira. A execução ainda depende de postura, velocidade, pé, habilidade e pressão.
- **Offside** começa desligado. Quando ligado, a posição é registrada no passe e a infração é marcada quando o jogador em posição irregular toca na bola. A cobrança é indireta. A regra não avalia obstrução sem toque.
- **Camera Zoom** oferece Classic, Wide e Wider, limitados pela largura disponível. **Camera Lead**, radar e indicadores começam ligados. As barras mostram fôlego e carga. A indicação branca na defesa sugere a próxima troca.
- **Game Plan** define formações com e sem a bola, altura da linha, pressão, compactação, largura, ritmo, infiltrações, liberdade e transição. Os níveis vão de 0 a 4, com 2 neutro.
- **Player Orders** vale por posição de linha, de 2 a 11. As opções são automático, manter posição, apoiar, infiltrar, abrir e marcar. As ordens acompanham a posição quando há substituição.

O perfil técnico, físico e mental é calculado com os dados de cada jogador. O pé preferido é uma estimativa baseada na posição e no nome. Os dados de jogador, os saves e o formato dos comandos de rede continuam iguais.

## Medir o ritmo

No Linux x86-64, com as dependências do projeto disponíveis, rode os comandos na raiz do repositório.

```sh
make -j6 X86_64=1 NETPLAY=0 SHADERCC=0
bin/SWOS.x86_64 --realistic-training
bin/SWOS.x86_64 --realistic-selftest
bin/SWOS.x86_64 --realistic-sim 5400
```

A simulação usa dois elencos sintéticos em 4-4-2 e o motor de partida a 50 Hz. Aceita de 1 a 5400 segundos de bola em jogo e usa 300 por padrão. Distribui o tempo em duas metades, simula o intervalo e contabiliza paralisações à parte. Todos os jogadores ficam visíveis para a CPU. Não exige os arquivos de arte do jogo.

Para comparar planos, salve um arquivo de texto como `teste.ini` e rode `bin/SWOS.x86_64 --realistic-sim 5400 teste.ini`. A simulação lê somente o perfil indicado, sem alterar o arquivo.

```ini
[realistic]
offside=true
[realistic_team1]
style=1
tempo=1
[realistic_team2]
style=4
pressure=3
```

O valor de `style` seleciona automático (0), posse (1), contra-ataque (2), jogo direto (3), pressão alta (4), bloco baixo (5) ou pontas (6). O relatório inclui posse por jogador, passes por sequência, acerto por distância, finalizações, perdas, desarmes e deslocamento em unidades do campo. Pressão, interceptações e opções de passe são estimativas. Os totais de chute e passe consideram as batidas do modo REALISTIC em jogo corrido.

Com o Emscripten e o SDL configurados, é possível verificar as duas páginas sem importar arquivos do usuário.

```sh
make -j5 WASM=1 TRAINING=1
make -j5 WASM=1 LOCAL_MATCH=1
node --test tests/wasm_movement.cjs tests/wasm_local_match.cjs
```
