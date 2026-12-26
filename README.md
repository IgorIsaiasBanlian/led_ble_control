# LED BLE Control

Controle uma fita de LEDs RGB endereçável (WS2812B / NeoPixel) por **Bluetooth**, pelo navegador, com um **ESP32-C3**: sem Wi-Fi e sem instalar aplicativo. A página de controle usa **Web Bluetooth** e fica hospedada na internet (por exemplo, no GitHub Pages deste repositório). Os comandos vão direto do seu aparelho para a placa.

![Plataforma](https://img.shields.io/badge/plataforma-ESP32--C3-blue)
![IDE](https://img.shields.io/badge/IDE-Arduino-00979D)
![LEDs](https://img.shields.io/badge/LEDs-WS2812B%20%2F%20NeoPixel-green)
![Licença](https://img.shields.io/badge/licen%C3%A7a-GPLv3-blue)
![Versão](https://img.shields.io/badge/vers%C3%A3o-1.4.3-orange)

<p align="center"><img src="imagens/tela.png" alt="Página de controle no celular: liga e desliga, cor, brilho, velocidade e os 12 efeitos animados" width="300"></p>

Criado por **Igor Isaias Banlian**, com a ajuda do **Claude Sonnet 5.5** e do **Claude Opus 5.6**. Licença: [GNU GPL v3](#licença).

> [!NOTE]
> As versões anteriores foram compiladas, gravadas e usadas em placa pelo autor, com a página aberta no iPhone (Bluefy) e em outros aparelhos. As mudanças da 1.4.0 em diante foram testadas só em simulação até agora. Alguns itens ainda não foram medidos, como o alcance, a velocidade da atualização pelo Bluetooth e o uso com fitas muito longas. Veja [Estado dos testes](#estado-dos-testes).

Prefere controlar por Wi-Fi, com a página hospedada na própria placa? Veja o projeto irmão, [led_web_control](https://github.com/IgorIsaiasBanlian/led_web_control).

## Sumário

- [Visão geral](#visão-geral)
- [Funcionalidades](#funcionalidades)
- [Hardware necessário](#hardware-necessário)
- [Ligações (fiação)](#ligações-fiação)
- [Bibliotecas e configuração da IDE](#bibliotecas-e-configuração-da-ide)
- [Publicar a página no GitHub Pages](#publicar-a-página-no-github-pages)
- [Instalação e primeiro uso](#instalação-e-primeiro-uso)
- [Navegadores compatíveis](#navegadores-compatíveis)
- [O que você pode mudar pela página](#o-que-você-pode-mudar-pela-página)
- [O que você pode mudar editando o código](#o-que-você-pode-mudar-editando-o-código)
- [Atualização pelo Bluetooth (OTA)](#atualização-pelo-bluetooth-ota)
- [Segurança](#segurança)
- [Limitações](#limitações)
- [Solução de problemas](#solução-de-problemas)
- [Para desenvolvedores](#para-desenvolvedores)
- [Estrutura do repositório](#estrutura-do-repositório)
- [Estado dos testes](#estado-dos-testes)
- [Versões](#versões)
- [Autoria](#autoria)
- [Licença](#licença)
- [Créditos](#créditos)

## Visão geral

O ESP32-C3 se anuncia por Bluetooth Low Energy (BLE) com o nome `LED-Controller`. Você abre a página no celular ou no computador, toca em **Conectar por Bluetooth**, entra com usuário e senha e controla a fita em tempo real: cor, brilho, velocidade, 19 efeitos (12 animados e 7 que reagem à música), quantidade de LEDs e até o pino de dados da fita.

Como funciona, em resumo:

- A página (pasta `docs/`) é entregue por um servidor de páginas, como o GitHub Pages. Depois da primeira visita ela fica guardada no aparelho e abre mesmo sem internet. Com internet, ela confere sozinha se há uma versão mais nova.
- A página conversa com a placa por um serviço BLE próprio. Os comandos não passam pela internet.
- Para os efeitos musicais, o **navegador** analisa o som e envia à placa apenas níveis de volume e de frequência. O áudio em si não sai do aparelho.
- Os ajustes ficam salvos na memória flash da placa e voltam depois de desligar.

## Funcionalidades

### Controle da fita

- Liga e desliga, escolha de cor (seletor livre e 7 cores prontas), brilho e velocidade dos efeitos.
- Brilho com curva de gama: cada passo do slider parece o mesmo aumento. Em 1% a fita já acende, e em 0% apaga de verdade.
- Em brilho baixo, as cores fixas usam *dithering* (alternância entre níveis vizinhos) para manter a cor correta.
- Velocidade em escala exponencial, de 6 a 150 passos por segundo.
- Com a cor parada, o quadro é reenviado à fita a cada segundo: ela se recupera sozinha se a fonte for ligada depois da placa.
- Botão físico opcional para ligar e desligar (por padrão usa o botão BOOT da placa).
- Até 3 aparelhos podem ficar conectados ao mesmo tempo: uma mudança feita em um aparece nos outros.

### Quantidade de LEDs e pino de dados

- Você escolhe pela página quantos LEDs a fita tem (de 1 a 512 por padrão). Todos os efeitos se adaptam ao comprimento: uma varredura leva o mesmo tempo numa fita curta ou longa, e caudas, faíscas e ondas acompanham o tamanho. A placa confere a memória livre antes de criar a fita e só aceita o que cabe: a página oferece o máximo possível naquele momento e avisa se um pedido for recusado.
- Você escolhe pela página em qual pino da placa está o fio de dados. Ao aplicar, a placa reinicia sozinha e a página reconecta em alguns segundos, sem pedir a senha de novo.

### Efeitos

Efeitos animados (a cor escolhida vale onde indicado):

| # | Efeito | Descrição | Usa a cor escolhida |
|---|--------|-----------|---------------------|
| 0 | Cor sólida | A fita inteira na cor escolhida | Sim |
| 1 | Arco-íris | Cores distribuídas pelo comprimento, deslizando (o sentido do movimento e a ordem das cores são escolhidos por `RAINBOW_REVERSE` e `RAINBOW_REVERSE_COLORS`) | Não |
| 2 | Respirar | O brilho sobe e desce suavemente | Sim |
| 3 | Perseguir | Um cometa com cauda percorre a fita | Sim |
| 4 | Cintilar | Pontos acendem ao acaso e se apagam aos poucos | Sim |
| 5 | Varredura | A fita se preenche e depois se apaga | Sim |
| 6 | Fogo | Simulação de chama | Não |
| 7 | Meteoro | Um ponto com cauda que se apaga de forma irregular | Sim |
| 8 | Scanner | Um ponto vai e volta, deixando rastro | Sim |
| 9 | Fogos de artifício | Um foguete sobe e explode em faíscas coloridas | Não |
| 10 | Nascer do sol | Do vermelho escuro ao branco quente; o slider de velocidade define a duração, de 60 minutos a 1 minuto | Não |
| 11 | Giroflex da polícia | Imita um giroflex em régua: a metade do começo da fita dá 3 piscadas vermelhas, depois a metade do fim dá 3 piscadas azuis, e assim por diante. O slider de velocidade muda o ritmo. Com quantidade ímpar, o LED do meio acompanha a cor da vez | Não (é sempre vermelho e azul) |

Cada efeito em três momentos, de cima para baixo, numa fita de 32 LEDs (o começo da fita fica à esquerda). As imagens foram geradas pelo próprio código dos efeitos, em simulação:

![Os 12 efeitos animados em uma fita de 32 LEDs](imagens/efeitos.png)

> [!WARNING]
> O **Giroflex da polícia** pisca forte: são cerca de 3,5 piscadas por segundo com a velocidade em 50, e 18 por segundo em 100. Luzes piscando mais de 3 vezes por segundo podem provocar crises em pessoas com epilepsia fotossensível; com a velocidade abaixo de 45 ele fica dentro desse limite. O efeito é decorativo: não use em veículos, porque luzes que imitam as de emergência costumam ser proibidas nas vias públicas.

Efeitos que reagem à música (precisam do áudio capturado pela página):

| # | Efeito | Descrição | Usa a cor escolhida |
|---|--------|-----------|---------------------|
| 12 | VU (barra) | Barra do verde ao vermelho com marcador de pico | Não |
| 13 | Espectro | 16 faixas de frequência espelhadas: graves no centro, agudos nas pontas | Não |
| 14 | Pulso (graves) | O brilho acompanha os graves | Sim |
| 15 | VU do centro | Barra que cresce do centro para as pontas, com marcador de pico | Não |
| 16 | VU por frequência | Como o VU do centro, mas a cor segue a frequência dominante | Não |
| 17 | Ondas na batida | A cada batida detectada nasce uma onda no centro | Não |
| 18 | Cor pelo som | A fita toda muda de cor: graves em vermelho, médios em verde, agudos em azul | Não |

![Os 7 efeitos que reagem à música, com um som de teste](imagens/efeitos-musica.png)

### Música

- **Áudio do PC**: captura o som que o computador está tocando.
- **Microfone**: captura o som do ambiente (é a única opção nos celulares, que não deixam a página capturar o áudio interno).
- Controle de sensibilidade (que também ajusta a detecção de batidas) e ajuste automático de ganho.
- Como a página é servida por HTTPS, o navegador libera a captura de áudio normalmente, só pedindo a sua permissão. Não é preciso mexer em `chrome://flags`.

### Bluetooth

- Conexão direta entre o aparelho e a placa, sem roteador.
- Se a conexão cair (ou a placa reiniciar), a página tenta reconectar sozinha e entra com a mesma conta. Um botão permite cancelar e escolher outra placa.
- A página mostra a versão do firmware e avisa se a placa estiver com um firmware de outra versão.
- O **nome da placa** pode ser trocado pela página, útil quando há mais de uma por perto.
- A **potência do rádio** é ajustável pela página: a nova potência é testada por 25 segundos e volta sozinha ao valor anterior se você não confirmar. Se a placa reiniciar por queda de tensão, ela reduz a potência sozinha.

### Segurança e manutenção

- Login com usuário e senha (a nova senha precisa ter pelo menos 6 caracteres), trocáveis pela página. Há bloqueio temporário após erros seguidos.
- Atualização do firmware pelo Bluetooth (OTA), com senha própria.
- Modo de debug opcional, que liga os dados da placa na página e logs no Serial Monitor (desligado por padrão).

## Hardware necessário

| Item | Observação |
|------|------------|
| Placa com ESP32-C3 | Placas do autor: **LILYGO T8-C3 V1.0** e **ESP32-C3 Super Mini** (duas unidades) |
| Fita de LEDs endereçável WS2812B (ou compatível) | 5 V, ordem de cores GRB, protocolo de 800 kHz. Outros tipos podem funcionar editando `LED_TYPE` |
| Fonte de 5 V | Dimensione pela quantidade de LEDs (veja o aviso abaixo) |
| Cabo USB | Para a primeira gravação |
| Resistor de 300 a 500 Ω (recomendado) | Em série no fio de dados, perto da placa |
| Capacitor de 1000 µF, 6,3 V ou mais (recomendado) | Entre 5 V e GND, na entrada de energia da fita |
| Botão (opcional) | Só se não quiser usar o botão BOOT da placa |

> [!WARNING]
> Cada LED pode puxar até 60 mA no branco total. Uma fita de 144 LEDs pode chegar a cerca de 8,6 A, e uma de 300 LEDs, a cerca de 18 A. Use uma fonte compatível e, em fitas longas, injete energia em mais de um ponto. O autor mediu cerca de 1,15 A na alimentação com 32 LEDs em branco total e brilho máximo.

> [!NOTE]
> Resistor e capacitor são boas práticas gerais para fitas WS2812B e não foram testados como exigência deste projeto. Em muitas montagens o sinal de 3,3 V da placa funciona direto na fita. Se a sua fita for mais exigente, use um conversor de nível (por exemplo, um 74AHCT125).

Placas ESP32 de outras famílias (ESP32 clássico, S2, S3) **não foram testadas**: a lista de pinos, os pinos de inicialização e o botão padrão foram pensados para o ESP32-C3.

## Ligações (fiação)

| Fita de LEDs | Ligar em |
|--------------|----------|
| DIN (dados) | GPIO `1` na LILYGO T8-C3, ou GPIO `4` com o perfil Super Mini (pino padrão da primeira vez; depois você escolhe pela página) |
| 5 V | Fonte de 5 V (**não** pelo pino da placa em fitas grandes) |
| GND | GND da fonte **e** GND da placa (sempre em comum) |

![Ligações: a fonte de 5 V alimenta a fita, o GND da fonte, da fita e da placa fica em comum, e o GPIO da placa vai ao DIN da fita passando por um resistor de 330 ohms. O cabo USB alimenta só a placa.](imagens/ligacao.png)

Observações:

- O pino `5V` dessas placas é o 5 V que vem da USB (as placas não têm conversor elevador). Confira o esquema da sua placa antes de alimentar uma fita por ele.
- Para o botão externo opcional, ligue um lado ao GPIO escolhido em `BUTTON_PIN` e o outro lado ao GND. Não use resistor, porque o código usa o resistor interno.
- Não segure o botão BOOT ao ligar ou reiniciar a placa: ela entraria no modo de gravação.

## Bibliotecas e configuração da IDE

### Programa e suporte à placa

1. Instale a [Arduino IDE](https://www.arduino.cc/en/software).
2. Instale o suporte ao ESP32 em **Ferramentas > Placa > Gerenciador de Placas**, procurando por `esp32` (pacote **esp32 by Espressif Systems**). Se precisar adicionar o endereço manualmente, ele está em **Arquivo > Preferências > URLs Adicionais**: `https://espressif.github.io/arduino-esp32/package_esp32_index.json`.
3. Use o **Arduino-ESP32 4.0.0**.

### Bibliotecas a instalar

Instale em **Ferramentas > Gerenciar Bibliotecas**:

| Biblioteca | Autor | Para que serve |
|------------|-------|----------------|
| `Adafruit NeoPixel` | Adafruit | Controle dos LEDs |
| `NimBLE-Arduino` (**2.6.0 ou mais nova**) | h2zero | Bluetooth LE |

Versões da NimBLE-Arduino anteriores à 2.6.0 não compilam no Arduino-ESP32 4.x. A 2.6.1 só traz correções e pode ser usada. A biblioteca `BLE` que vem com o núcleo **não** é usada. `Update`, `Preferences` e as funções `esp_*` já vêm com o suporte ao ESP32.

A biblioteca `WebSockets`, da versão Wi-Fi, não é mais necessária.

### Configuração da placa

| Ajuste | Valor |
|--------|-------|
| Placa | `ESP32C3 Dev Module` |
| USB CDC On Boot | `Enabled` (para ver o Serial Monitor pela USB) |
| Esquema de partição | O padrão da placa (a atualização OTA precisa de duas áreas de aplicativo) |

## Publicar a página no GitHub Pages

1. Envie o repositório para o GitHub, com a pasta `docs/`.
2. No repositório, abra **Settings > Pages**.
3. Em **Build and deployment**, escolha **Deploy from a branch**, a branch `main` e a pasta `/docs`, e salve.
4. Em alguns minutos a página estará em `https://SEU-USUARIO.github.io/NOME-DO-REPOSITORIO/`.

Qualquer outra hospedagem de arquivos estáticos com **HTTPS** também serve. O Web Bluetooth não funciona em páginas `http://` (com exceção de `localhost`).

Para um endereço mais fácil de digitar, você pode usar um encurtador de links ou um QR code que aponte para a página. Como o navegador termina no mesmo endereço do GitHub Pages, o Bluetooth e o login salvo funcionam como antes. Se for renomear o repositório, faça isso **antes** de criar o link curto, porque o endereço antigo deixa de funcionar.

## Instalação e primeiro uso

1. Abra o arquivo `led_ble_control/led_ble_control.ino` na Arduino IDE. A pasta e o arquivo precisam manter o mesmo nome.
2. Se for usar a **ESP32-C3 Super Mini**, mude `BOARD_PROFILE_SUPERMINI` para `1` na seção de configurações.
3. Troque `OTA_PASS`, selecione a placa e a porta, e grave pelo cabo USB.
4. No celular ou no computador, com o Bluetooth ligado, abra a página publicada.
5. Toque em **Conectar por Bluetooth** e escolha **`LED-Controller`** na janela do navegador. Não é preciso parear antes nas configurações do aparelho.
6. Entre com o login de fábrica: usuário `admin` e senha `mudar123`.
7. **Troque a senha** no cartão **Conta**, em **Alterar usuário / senha**.
8. No cartão **Fita de LEDs**, informe a quantidade de LEDs da sua fita. Se o fio de dados estiver em outro pino, escolha o pino correto.

<p align="center">
  <img src="imagens/conectar.png" alt="Tela inicial, com o botão Conectar por Bluetooth" width="38%">
  <img src="imagens/login.png" alt="Tela de login, com usuário, senha e a opção de manter conectado" width="38%">
</p>

> [!NOTE]
> Se a placa já rodava a versão Wi-Fi, o usuário e a senha, a cor, o efeito, a quantidade de LEDs e o pino costumam ser aproveitados, porque ficam salvos nos mesmos lugares da memória.

## Navegadores compatíveis

| Sistema | Funciona em | Observações |
|---------|-------------|-------------|
| Android | Chrome, Edge, Samsung Internet | No Android 11 ou anterior, o navegador também pede a permissão de localização e ela precisa estar ligada |
| Windows 10 ou 11, macOS, ChromeOS | Chrome, Edge | |
| Linux | Chrome, Edge | Ative `chrome://flags/#enable-experimental-web-platform-features` |
| iPhone e iPad | **Bluefy** (grátis na App Store) | O Safari, o Chrome e o Firefox do iPhone **não** têm Web Bluetooth. O Bluefy resolve isso com um suporte a Bluetooth próprio. Abra o link da página dentro do Bluefy e permita o Bluetooth para ele em **Ajustes > Bluefy**. Testado pelo autor num iPhone. Outra opção é a extensão **beacio** para o Safari (iOS 18 ou mais novo), que **não** foi testada com este projeto |
| Firefox e Safari (computador) | Não funcionam | Não têm Web Bluetooth |

## O que você pode mudar pela página

Tudo abaixo é feito sem regravar a placa, e os valores ficam salvos na memória flash.

| Cartão | O que dá para mudar |
|--------|---------------------|
| Liga/desliga | Liga ou desliga a fita |
| Cor | Cor livre e 7 cores prontas (vermelho, verde, azul, ciano, magenta, amarelo, branco) |
| Brilho e velocidade | Brilho de 0 a 100% e velocidade dos efeitos de 1 a 100 |
| Efeito | Os 12 efeitos animados |
| Música (VU) | Fonte do som (Áudio do PC ou Microfone), os 7 efeitos musicais, sensibilidade e ajuste automático de ganho |
| Fita de LEDs | Quantidade de LEDs (de 1 até o menor valor entre `MAX_LEDS` e o que a memória livre comporta) e pino de dados da fita (a placa reinicia ao aplicar o pino) |
| Bluetooth | Nome da placa, potência do rádio e desconectar |
| Atualização do firmware | Enviar um arquivo `.bin` |
| Conta | Alterar usuário e senha e sair |

<p align="center">
  <img src="imagens/musica.png" alt="Cartão Música: fonte do som, nível, efeitos musicais e sensibilidade" width="31%">
  <img src="imagens/fita.png" alt="Cartão Fita de LEDs: quantidade de LEDs e pino de dados" width="31%">
  <img src="imagens/bluetooth.png" alt="Cartão Bluetooth: conexão, versões, nome da placa e potência do rádio" width="31%">
</p>

A lista de pinos oferecida pela página **não inclui** o GPIO 9 (botão BOOT), os GPIO 11 a 19 (memória flash e USB) nem o pino do botão físico. Com `DEBUG_TELEMETRY` ligado e sem USB CDC ativo, os GPIO 20 e 21 também ficam de fora, porque o Serial os usa. O pino do LED comum da placa (`ONBOARD_LED_PIN`) aparece na lista com uma marcação, porque escolhê-lo faz o LED acender junto com os dados da fita.

## O que você pode mudar editando o código

Quase todas as opções ficam na seção `CONFIGURAÇÕES`, no topo de `led_ble_control.ino` (`DEBUG_TELEMETRY` fica logo antes dela; `FIRE_*` e `POLICE_*`, junto dos efeitos). Altere o valor da linha `#define` (ou da constante) correspondente e grave de novo.

### Placa e desempenho

| Opção | Padrão | Descrição |
|-------|--------|-----------|
| `BOARD_PROFILE_SUPERMINI` | `0` | `1` ativa o perfil da ESP32-C3 Super Mini: pino de dados padrão GPIO4 e LED da placa no GPIO8 |
| `LED_PIN` | `1` | Pino de dados **padrão** da primeira vez (depois você escolhe pela página). Aceita 0 a 8, 10, 20 e 21 |
| `ONBOARD_LED_PIN` | `3` | GPIO do LED comum da placa (3 na LILYGO T8-C3, onde há um LED verde; 8 com o perfil Super Mini; `-1` desliga a marcação). A página marca esse pino na lista: se você ligar o fio de dados nele, o LED da placa acende junto com os dados da fita |
| `CPU_MHZ` | `160` | Frequência da CPU: 160, 120 ou 80. Menos MHz esquenta menos |
| `DEBUG_TELEMETRY` | `0` | `1` liga o cartão **Recursos da placa** na página e os logs no Serial Monitor |

### Fita de LEDs, brilho e efeitos

| Opção | Padrão | Descrição |
|-------|--------|-----------|
| `MAX_LEDS` | `512` | Limite máximo do programa (de 1 a 2000). A quantidade realmente aceita também depende da memória livre. Cada LED usa cerca de 130 bytes de RAM (cerca de 30 do programa e cerca de 100 da biblioteca): com 512 LEDs são cerca de 65 KB. Veja a limitação de memória abaixo |
| `LED_HEAP_RESERVE` | `32768` | Memória livre, em bytes, que o programa sempre deixa de folga para o Bluetooth e o resto do programa ao calcular quantos LEDs cabem. Aumente se a placa ficar instável com fitas longas |
| `DEFAULT_LEDS` | `32` | Quantidade inicial, antes de você escolher pela página |
| `LED_TYPE` | `NEO_GRB + NEO_KHZ800` | Ordem das cores e velocidade da fita. Se as cores saírem trocadas, tente `NEO_RGB` |
| `BRIGHTNESS_LIMIT` | `255` | Brilho real (0 a 255) que corresponde a 100% no slider |
| `BRIGHTNESS_GAMMA` | `2.2` | Curva do brilho. `1.0` deixa o slider linear |
| `BRIGHTNESS_MIN_LEVEL` | `2.0` | Nível mínimo do canal mais forte com o slider em 1% |
| `DITHER_BELOW` | `8224` | Abaixo deste brilho (cerca de 12% do máximo real) as cores fixas usam dithering |
| `RATE_MIN` | `6.0` | Velocidade com o slider em 1 (passos por segundo) |
| `RATE_MAX` | `150.0` | Velocidade com o slider em 100 (passos por segundo) |
| `RAINBOW_REVERSE` | `1` | Sentido do **movimento** do Arco-íris: `0` = as cores andam em direção ao início da fita (o lado da placa, onde entra o fio de dados); `1` = em direção ao fim. Não altera a ordem das cores. Aceita só 0 ou 1 |
| `RAINBOW_REVERSE_COLORS` | `1` | **Ordem** das cores do Arco-íris ao longo da fita, do início para o fim: `0` = vermelho, amarelo, verde, ciano, azul, magenta; `1` = vermelho, magenta, azul, ciano, verde, amarelo. Não altera o sentido do movimento. Aceita só 0 ou 1 |
| `FRAME_MS` | `10` | Intervalo entre quadros das animações, em milissegundos |
| `IDLE_REFRESH_MS` | `1000` | De quanto em quanto tempo, em milissegundos, o quadro é reenviado com a fita parada (cor fixa ou apagada) |
| `FIRE_COOLING` | `90` | Quanto o fogo esfria (maior deixa a chama mais baixa) |
| `FIRE_SPARKING` | `200` | Chance de nascer uma faísca nova no fogo (0 a 255) |
| `POLICE_CYCLE` | `50.0` | Duração do ciclo do Giroflex (vermelho + azul), em passos. Menor deixa mais rápido (veja o aviso sobre piscadas). O mínimo é 10 |
| `POLICE_FLASHES` | `3` | Piscadas de cada lado do Giroflex, por ciclo (1 a 8) |

As duas opções do Arco-íris são independentes, então dá para combinar as quatro formas:

| Combinação | Movimento das cores | Ordem das cores, do início para o fim da fita |
|------------|---------------------|-----------------------------------------------|
| 0 e 0 | Para o início da fita | Vermelho, amarelo, verde, ciano, azul, magenta |
| 1 e 0 | Para o fim da fita | Vermelho, amarelo, verde, ciano, azul, magenta |
| 0 e 1 | Para o início da fita | Vermelho, magenta, azul, ciano, verde, amarelo |
| 1 e 1 (padrão) | Para o fim da fita | Vermelho, magenta, azul, ciano, verde, amarelo |

A primeira coluna mostra o valor de `RAINBOW_REVERSE` e depois o de `RAINBOW_REVERSE_COLORS`.

### Botão físico

| Opção | Padrão | Descrição |
|-------|--------|-----------|
| `BUTTON_ENABLED` | `1` | `0` remove o botão do programa |
| `BUTTON_PIN` | `9` | GPIO do botão. `9` é o botão BOOT da placa |
| `BUTTON_ACTIVE_LOW` | `1` | `1` se o botão liga o pino ao GND (o normal), `0` se liga ao 3,3 V |
| `BUTTON_DEBOUNCE_MS` | `40` | Tempo de estabilização do sinal, que filtra o tremido do botão |

### Bluetooth, login e atualização

| Opção | Padrão | Descrição |
|-------|--------|-----------|
| `BLE_NAME` | `LED-Controller` | Nome de fábrica da placa no Bluetooth |
| `BLE_TX_DBM` | `9` | Potência inicial do rádio em dBm: -12, -6, 0, 3, 9, 15 ou 18. Também ajustável pela página |
| `BLE_CONN_MIN_INTERVAL` / `BLE_CONN_MAX_INTERVAL` | `12` / `24` | Intervalo de conexão pedido, em unidades de 1,25 ms (15 a 30 ms). Valores maiores economizam energia e deixam os comandos mais lentos |
| `BLE_MAX_CLIENTS` | `3` | Aparelhos conectados ao mesmo tempo (1 a 3) |
| `BLE_AUTH_TIMEOUT_MS` | `120000` | Quem conecta e não faz login é desconectado depois deste tempo |
| `DEFAULT_USER` | `admin` | Usuário de fábrica |
| `DEFAULT_PASS` | `mudar123` | Senha de fábrica. **Troque pela página** |
| `RESET_AUTH_ON_BOOT` | `0` | `1` volta ao login de fábrica no próximo boot |
| `OTA_ENABLED` | `1` | `0` remove a atualização pelo Bluetooth |
| `OTA_PASS` | `ledota1234` | Senha da atualização pelo Bluetooth. **Troque.** |

### Outras alterações possíveis no código

- **Cores prontas** da página: a lista `presets`, em `docs/index.html`.
- **Novos efeitos**: exigem acrescentar o efeito no firmware (função de desenho e número) e na lista da página, que precisam ter a mesma numeração. Os efeitos de música ficam sempre depois dos demais, por isso um efeito animado novo desloca a numeração deles (o Giroflex, por exemplo, empurrou os de música do 11–17 para o 12–18). Ajuste `FIRST_AUDIO_MODE`, `MODE_BEAT_RIPPLES` e `NUM_MODES` no firmware. A placa informa `NUM_MODES` à página, que avisa se a lista dela tiver outro tamanho. Se a numeração mudar, aumente também `FX_NUMBERING` e trate a versão antiga em `loadState()`: assim uma placa atualizada não liga num efeito diferente do que estava salvo.

O código valida várias opções na compilação e mostra um erro claro quando o valor é inválido (por exemplo, `LED_PIN` entre 11 e 19 ou `BLE_TX_DBM` fora da lista).

## Atualização pelo Bluetooth (OTA)

Depois da primeira gravação por USB, é possível atualizar o firmware sem cabo:

1. Na Arduino IDE, use **Sketch > Exportar Binário Compilado**.
2. Na pasta do sketch, dentro de `build/`, localize o arquivo **`led_ble_control.ino.bin`**. Não use o `merged.bin`, o `bootloader.bin` nem o `partitions.bin`.
3. Na página, abra o cartão **Atualização do firmware**, escolha o arquivo, informe a `OTA_PASS` e toque em **Atualizar a placa**.

Durante a atualização a fita mostra uma barra azul de progresso. Ao terminar fica verde, e vermelha indica erro. Pacotes perdidos são reenviados, e a placa só troca de programa depois de conferir o SHA-256 do arquivo inteiro. Se a transferência falhar, o programa anterior continua.

> [!TIP]
> A página se atualiza sozinha pela internet, mas a placa não. Ao publicar uma versão nova, atualize também o firmware. Enquanto os dois forem diferentes, a página avisa e continua funcionando, inclusive para enviar a atualização.

A velocidade depende do aparelho e do sinal, e ainda não foi medida em placa. Se o firmware novo iniciar mas não anunciar o Bluetooth, será preciso gravar pelo cabo USB.

## Segurança

Este projeto foi pensado para uso **doméstico**.

- O Bluetooth **não usa pareamento nem criptografia da conexão**. Alguém com equipamento de captura por perto pode observar os comandos.
- Qualquer aparelho ao alcance consegue conectar e **tentar** o login, mas só controla a fita depois de entrar.
- O login usa desafio e resposta (HMAC-SHA256), então a senha não trafega. Na troca de senha, a chave nova vai cifrada. São implementações próprias do projeto, **não auditadas**. Quem capturar um login pode tentar adivinhar a senha fora da placa, então use uma **senha longa**.
- A autorização vale só para a conexão em que o login foi feito.
- Após 5 erros seguidos de senha, o login é bloqueado por 15 segundos, depois 30, 60 e assim por diante, até 5 minutos. O bloqueio vale para todos: alguém por perto pode, de propósito, atrasar o seu login.
- Com **Manter conectado neste aparelho**, a chave derivada da senha fica salva no navegador. No GitHub Pages, esse armazenamento é compartilhado entre todos os projetos do mesmo `usuario.github.io`.
- Quem controla a página controla a placa de quem a usa: proteja a sua conta do GitHub.
- Troque as senhas de fábrica: a do login (pela página) e a `OTA_PASS`.

## Limitações

- **Placas**: pensado para ESP32-C3. Outras famílias do ESP32 não foram testadas.
- **Alcance**: o BLE alcança menos que o Wi-Fi, principalmente através de paredes e nas placas com antena pequena.
- **Navegadores**: depende do Web Bluetooth (veja [Navegadores compatíveis](#navegadores-compatíveis)).
- **Primeira conexão manual**: depois de abrir ou recarregar a página, o navegador exige que você toque em **Conectar** e escolha a placa.
- **Tela e segundo plano**: em celulares, o sistema pode suspender a página e derrubar a conexão ou o microfone quando a tela apaga.
- **Uma placa por página**: para controlar duas ao mesmo tempo, abra duas guias.
- **Quantidade de LEDs**: o limite é `MAX_LEDS` (512 por padrão, até 2000 editando o código). Fitas longas atualizam menos vezes por segundo, porque o envio leva cerca de 30 µs por LED: com 512 LEDs são cerca de 43 quadros por segundo, contra 100 com fitas curtas. O comportamento do Bluetooth com fitas muito longas não foi medido em placa.
- **Fogo em fitas longas**: para não sobrecarregar a CPU, o Fogo tem um limite de velocidade próprio. Com 512 LEDs, ele para de acelerar por volta de 68 no slider.
- **Troca da quantidade de LEDs**: a fita é destruída e recriada com `new`, que é o jeito que o README da biblioteca Adafruit NeoPixel recomenda no lugar de `updateLength()`. Durante alguns milissegundos o pino de dados fica solto, o que pode causar um tremido breve na fita. Trocas muitas vezes seguidas não foram testadas em placa.
- **Memória em fitas longas**: no ESP32, a biblioteca Adafruit NeoPixel aloca, no primeiro envio, um bloco contínuo de cerca de 96 bytes por LED (estimativa a partir do código da biblioteca: cerca de 48 KB com 512 LEDs) e, se não conseguir, **não envia nada e não avisa**. Para evitar isso, o programa mede a memória livre e o maior bloco contínuo antes de criar a fita, deixa `LED_HEAP_RESERVE` bytes de folga e recusa o que não couber: a página oferece só o máximo possível naquele momento e mostra uma mensagem se um pedido for recusado. No boot, se a quantidade salva não couber, ela é reduzida e a página avisa. Essas contas são estimativas e não foram validadas em placa, e a folga padrão de 32 KB é um palpite razoável, não uma medida. Com `DEBUG_TELEMETRY` ligado, o cartão **Recursos da placa** mostra a memória livre e o maior bloco, para você conferir a folga.
- **Alternativa que não foi adotada**: existe uma forma de enviar os dados sem esse bloco grande, usada pelo componente `led_strip` da Espressif (periférico RMT com *encoder* em fluxo, ou SPI com DMA). Ela exige um driver próprio, não existe na biblioteca da Adafruit e depende da versão do Arduino-ESP32; com o RMT em fluxo, a Espressif alerta para falhas se as interrupções atrasarem, e o rádio fica sempre ativo neste projeto. Por isso não foi incluída sem testes em placa.
- **Uma única fita**, em um único pino de dados.
- **Interface somente em português.**
- **Sem integrações externas**: não há MQTT, aplicativo, controle por voz ou agendamento (exceto a duração do efeito Nascer do sol).
- **Consumo elétrico**: a corrente cresce com a quantidade de LEDs e o brilho, e a fonte precisa suportar isso.

## Solução de problemas

| Problema | O que fazer |
|----------|-------------|
| A placa não aparece na lista | Confira o Bluetooth do aparelho, chegue mais perto e veja se já há 3 aparelhos conectados. No Android 11 ou anterior, ligue a localização. Reinicie a placa |
| Aparece "Este navegador não tem Web Bluetooth" ou "só funciona em páginas seguras" | Use um navegador da tabela [Navegadores compatíveis](#navegadores-compatíveis) e abra a página pelo endereço `https://` |
| Toquei em **Conectar** e a lista de dispositivos não aparece (iPhone) | Em **Ajustes > Bluefy**, confirme que o Bluetooth está permitido. Feche o Bluefy por completo e abra o link de novo. Se a placa não aparecer, toque em **Mostrar todos os dispositivos** e escolha `LED-Controller` |
| A página mostra "A página não carregou direito" | Feche o navegador, abra o link de novo e atualize a página. No fim da tela inicial há um pequeno "v" com o número da versão da página, útil para conferir se o navegador está com a versão nova |
| A página fica em "Reconectando..." | A placa está desligada, reiniciando ou longe. A página continua tentando; para desistir, toque em **Cancelar e escolher outra placa** |
| "A conexão foi encerrada. Toque em Entrar para conectar de novo" | A placa desconecta quem fica 2 minutos na tela de login, para liberar a vaga. Digite a senha e toque em **Entrar** |
| "A placa está com um firmware de outra versão" | Grave o firmware da mesma versão da página, pelo cabo ou pelo cartão **Atualização do firmware**. Até lá, os efeitos podem aparecer trocados |
| A página conecta e cai | Chegue mais perto, aumente a potência no cartão **Bluetooth** e use uma fonte melhor. No computador, desligue e ligue o Bluetooth |
| Depois de atualizar o firmware, a página não acha as características | Desligue e ligue o Bluetooth do aparelho (alguns sistemas guardam a lista antiga de serviços) |
| A lista do navegador mostra o nome antigo da placa | O sistema guarda o nome por um tempo. Desligue e ligue o Bluetooth |
| "A página e o firmware são de versões diferentes" (e a página não conecta) | O formato das mensagens mudou entre as versões. Recarregue a página e, se continuar, grave pelo cabo USB o firmware da mesma versão da página |
| As cores aparecem trocadas | Em `LED_TYPE`, troque `NEO_GRB` por `NEO_RGB` (ou outra ordem) |
| A fita não acende | Confira o GND em comum, o pino escolhido no cartão **Fita de LEDs**, a quantidade de LEDs e se o fio está no pino de dados (DIN) |
| A fita só acende no pino antigo depois de trocar o pino | Passe o fio de dados para o pino novo. Se persistir, desligue a placa da USB e ligue de novo |
| Esqueci a senha | Coloque `RESET_AUTH_ON_BOOT` em `1`, grave, entre com `admin` e `mudar123`, troque a senha e volte o valor para `0` |
| O LED verde da LILYGO T8-C3 fica aceso | Ele fica no GPIO3. Se o pino de dados escolhido no cartão **Fita de LEDs** for o 3, o LED acende junto com os dados da fita: escolha outro pino. Fora isso, ele não deve ficar aceso com este firmware, porque os pinos que a página oferece e que não estão em uso ficam flutuantes, sem pull-up |
| O Arco-íris flui para o lado oposto ao que eu quero | Em `RAINBOW_REVERSE`, troque `0` por `1` (ou `1` por `0`) e grave de novo. Isso só inverte o movimento das cores, sem mudar a ordem delas; se as cores estiverem trocadas (por exemplo, o vermelho aparece verde), o problema é `LED_TYPE` |
| A ordem das cores do Arco-íris está oposta à que eu quero (depois do vermelho vem o magenta, e eu queria o amarelo) | Troque `RAINBOW_REVERSE_COLORS` (`0` por `1`, ou o contrário) e grave de novo. Isso não muda o sentido do movimento, que é escolhido por `RAINBOW_REVERSE` |
| A placa não inicia ao ligar | Verifique se o botão BOOT está solto e se a fita não está ligada em um pino de inicialização (GPIO 2, 8 ou 9) |

## Para desenvolvedores

O firmware é um único sketch, e a página é um único arquivo HTML, sem bibliotecas externas.

### Serviço BLE

Serviço `6f1d0000-8a4b-4c6e-9f3a-2b7c5d1e90a4`. As características trocam o final do primeiro bloco:

| Característica | UUID começa com | Sentido | Conteúdo |
|----------------|-----------------|---------|----------|
| Comandos | `6f1d0001` | página para placa (escrita com resposta) | Texto `verbo chave=valor&chave=valor` |
| Eventos | `6f1d0002` | placa para página (notificação) | JSON terminado em `\n`, dividido conforme o MTU |
| Áudio | `6f1d0003` | página para placa (sem resposta) | 1 byte de nível, 16 bytes de bandas e 1 byte com a força da batida |
| Firmware | `6f1d0004` | página para placa (sem resposta) | 4 bytes de posição (little-endian) e os dados |

### Comandos

Antes do login só valem `nonce` e `auth`.

| Comando | Função | Resposta (`t`) |
|---------|--------|----------------|
| `nonce` | Pede o desafio e o salt | `nonce` ou `locked` |
| `auth u=&r=` | Login: `r = HMAC(K, "auth\|" + nonce)` | `auth`, e depois `state` e `status` |
| `set on=&r=&g=&b=&br=&sp=&mode=&pin=` | Altera a fita (envie só o que mudou) | nenhuma (os outros aparelhos recebem `state`). Durante uma atualização o comando é ignorado e a resposta é `state` |
| `state` / `status` | Estado da fita (inclui `modes`, o total de efeitos) / do Bluetooth (inclui `fw`, a versão do firmware) | `state` / `status` |
| `leds n=` | Troca a quantidade de LEDs | `leds` |
| `passwd nu=&ns=&c=&r=` | Troca usuário e senha | `passwd` |
| `name h=` | Nome da placa (UTF-8 em hexadecimal) | `name` |
| `power q=` / `keep` | Testa / confirma a potência | `power` / `keep` |
| `ota size=&sha=&r=` | Inicia a atualização | `ota` |
| `ota_sync` / `ota_abort` | Retoma / cancela a atualização | `ota` (só o `ota_sync`) |
| `logout` | Encerra o login da conexão | `logout` |
| `info` | Dados da placa (só com `DEBUG_TELEMETRY` em `1`) | `info` |

Exemplo:

```text
set r=255&g=80&b=0&br=70&mode=3
```

Os avisos do NimBLE chegam em outra tarefa do FreeRTOS. Conexões e comandos passam por uma fila e são tratados no `loop()`, para nada alterar a fita enquanto ela é desenhada. Se mudar o formato das mensagens, aumente `PROTOCOL_VERSION` no firmware e o número conferido em `startSession()` na página.

Para testar a página no computador, sirva a pasta `docs/` em `localhost` (por exemplo, `python3 -m http.server -d docs`).

Sobre a página (`docs/index.html`):

- O script principal fica dentro de uma função própria, para os nomes dele não colidirem com scripts que alguns navegadores injetam (como o Bluefy). Um pequeno script separado, no começo, avisa na tela se o principal não chegar ao fim (`mainReady`). Erros de scripts injetados não contam.
- As mensagens de erro mostradas à pessoa são curtas e em português. Os detalhes técnicos vão para o console do navegador.
- Os navegadores nem sempre têm os métodos novos de escrita do Web Bluetooth (`writeValueWithResponse` e `writeValueWithoutResponse`, por exemplo no Bluefy). Quando faltam, a página usa o método antigo `writeValue`.
- Se a lista filtrada de dispositivos não funcionar no navegador, o botão **Mostrar todos os dispositivos** procura sem filtro.
- `PAGE_VERSION` (na página) e `FW_VERSION` (no firmware) são só informativos: aumente os dois juntos a cada versão. Eles não têm relação com `PROTOCOL_VERSION`, que só muda quando o formato das mensagens deixa de ser compatível.
- `docs/sw.js` guarda a página no aparelho. Com internet, ele sempre confere se há versão nova; se a rede demorar mais de 4 segundos, abre a cópia guardada e deixa a versão nova para a próxima vez.

## Estrutura do repositório

```text
.
├── LICENSE
├── README.md
├── docs/
│   ├── index.html      (página de controle, publicada no GitHub Pages)
│   └── sw.js           (faz a página abrir sem internet depois da 1ª visita)
├── imagens/            (imagens usadas neste README)
└── led_ble_control/
    └── led_ble_control.ino
```

O arquivo `LICENSE` contém o texto completo da GNU GPL v3.

## Estado dos testes

**Em placa, pelo autor**: as versões anteriores à 1.4.0 foram compiladas, gravadas e usadas, com a página aberta no iPhone (Bluefy) e em outros aparelhos. Não houve um registro detalhado, aparelho por aparelho. As versões da 1.4.0 em diante ainda precisam dessa conferência.

**Em simulação, no computador**: o firmware também é compilado contra imitações das bibliotecas e do hardware, e usado com a página real em um navegador Chromium com Bluetooth simulado, em quatro tamanhos de pacote Bluetooth. Login, comandos, efeitos, áudio, vários aparelhos, troca de pino com reinício, troca de senha, potência e atualização do firmware (inclusive com pacotes perdidos) passaram, assim como os casos corrigidos da 1.4.0 em diante. Esses testes não substituem a placa: por exemplo, o tempo real da atualização e a memória com fitas longas só podem ser conferidos nela.

**Ainda falta medir**: o alcance, a velocidade e a confiabilidade da atualização pelo Bluetooth, o comportamento com fitas longas, o microfone e a captura de áudio no Bluefy, e a extensão beacio no Safari.

## Versões

### 1.4.3

- **Página**
  - Corrigido: o microfone podia continuar ligado, com a tela dizendo "Parado", depois de dois toques seguidos em **Microfone**, de um **Parar** durante o pedido de permissão ou de um erro ao iniciar.
- **Firmware**
  - Corrigido: uma placa que tinha o antigo efeito 11 (VU em barra) salvo ligava no Giroflex depois da atualização. Se você já tinha escolhido o Giroflex, a placa volta uma única vez em cor sólida depois de atualizar: basta escolher o efeito de novo.
  - `BUTTON_PIN` não aceita mais o GPIO 11, e `POLICE_CYCLE` e `POLICE_FLASHES` são conferidos na compilação.

### 1.4.2

- **Página**
  - Corrigido: ao escolher uma cor na paleta com a fita desligada, ela acendia, mas o botão continuava em "Desligado".
- **Firmware**
  - A cor fixa não herda mais o arredondamento que o efeito anterior deixou em cada LED.
- **README**: imagens dos efeitos, das ligações e da página.

### 1.4.1

- **Firmware**
  - Corrigido: com fitas muito longas, o Meteoro parava de acelerar perto do fim do slider de velocidade (com 512 LEDs, a partir de 88).
  - O Fogo e o Meteoro usam um sorteio mais rápido, para aliviar a CPU em fitas longas. O login continua com o gerador do hardware.

### 1.4.0

Revisão geral do projeto.

- **Firmware**
  - Corrigido: a atualização pelo Bluetooth podia, em casos raros, ser cancelada por "tempo demais" com a transferência andando.
  - Corrigido: ao escolher o Scanner, um trecho inteiro da fita acendia de uma vez. Agora todo efeito começa do início.
  - Corrigido: o Giroflex perdia piscadas em fitas com mais de 512 LEDs (`MAX_LEDS` aumentado) em velocidade alta.
  - Corrigido: em fitas longas e velocidade alta, os Fogos de artifício e as Ondas na batida ficavam mais lentos que em fitas curtas.
  - Novo: com a fita parada, o quadro é reenviado a cada segundo.
  - Mais robustez: uma conexão nova nunca herda o login da anterior, valores que não são números são ignorados e um aparelho que sumiu não trava mais a animação por um instante.
- **Página**
  - Corrigido: erros de scripts que o navegador injeta (como no Bluefy) mostravam um aviso de falha mesmo com a página funcionando.
  - Corrigido: o aviso de versões incompatíveis sumia antes de ser lido.
  - Corrigido: uma mudança feita em outro aparelho se perdia se chegasse enquanto você mexia num controle.
  - Corrigido: a potência escolhida na lista podia ser desfeita antes de você tocar em testar.
  - Novo: botão para cancelar a reconexão, versão do firmware no cartão **Bluetooth** e aviso quando a placa tem outra versão.
  - Versões novas da página aparecem no primeiro acesso com internet, e a página abre mesmo com a rede lenta.
  - Uma tela de login esquecida não ocupa mais uma vaga da placa. As cores prontas e os controles funcionam com teclado e leitor de tela.

### 1.3 e anteriores

Primeiras versões Bluetooth, com suporte ao Bluefy e o efeito Giroflex da polícia. O histórico completo está nos [commits](https://github.com/IgorIsaiasBanlian/led_ble_control/commits/main) do repositório.

## Autoria

Projeto criado por **Igor Isaias Banlian**, com a ajuda do **Claude Sonnet 5.5** e do **Claude Opus 5.6**, modelos de inteligência artificial da Anthropic, que colaboraram na escrita do código e desta documentação.

## Licença

O código deste projeto é distribuído sob a **GNU General Public License, versão 3** (GPL v3, identificador SPDX `GPL-3.0-only`). O texto completo está no arquivo [LICENSE](LICENSE) e em [gnu.org/licenses/gpl-3.0.html](https://www.gnu.org/licenses/gpl-3.0.html).

Resumo informal, que não substitui o texto da licença e não é aconselhamento jurídico:

**O que a licença permite**

- Usar o programa para qualquer finalidade, inclusive comercial.
- Estudar o código e modificá-lo como quiser.
- Compartilhar cópias do código e de versões modificadas, de graça ou cobrando.
- Gravar o firmware em quantas placas você quiser.

**Sob quais condições** (valem quando você *distribui* o código ou o firmware compilado):

- Quem receber o firmware compilado também deve receber o **código-fonte correspondente** (ou uma oferta por escrito para obtê-lo), sob a mesma GPL v3. Por isso, versões modificadas também ficam sob a GPL v3 (é o chamado *copyleft*).
- Mantenha o aviso de copyright e a licença, e inclua o texto da licença na distribuição.
- Informe claramente quais modificações você fez.
- Não acrescente restrições além das previstas na GPL v3.
- Se você entregar um aparelho pronto (um produto de consumo) com este firmware, o usuário precisa conseguir instalar versões modificadas nele.
- O código é fornecido **sem garantia** de qualquer tipo, e o autor não responde por danos decorrentes do uso.

Se você apenas modifica e usa o programa em casa, sem distribuí-lo, não precisa publicar nada. Quem não cumprir as condições perde os direitos concedidos pela licença, com a possibilidade de regularizar a situação nos termos do texto da licença.

**Bibliotecas de terceiros**: elas têm licenças próprias, que continuam valendo: Adafruit NeoPixel (LGPL 3), NimBLE-Arduino (Apache 2.0) e Arduino-ESP32 (LGPL 2.1). Ao distribuir um firmware compilado, respeite também os termos delas.

## Créditos

- [Adafruit NeoPixel](https://github.com/adafruit/Adafruit_NeoPixel), da Adafruit.
- [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino), de h2zero.
- [Arduino-ESP32](https://github.com/espressif/arduino-esp32), da Espressif.
