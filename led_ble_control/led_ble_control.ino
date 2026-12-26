/*
  LED BLE Control
  Controle de fita de LEDs RGB endereçável (WS2812B / NeoPixel) por Bluetooth LE, a partir de uma página
  Web (Web Bluetooth) hospedada na internet, por exemplo no GitHub Pages. A placa (ESP32-C3) não usa Wi-Fi.

  Autoria: Igor Isaias Banlian, com a ajuda do Claude Sonnet 5.5 e do Claude Opus 5.6 (Anthropic).

  Copyright (C) 2026 Igor Isaias Banlian
  SPDX-License-Identifier: GPL-3.0-only

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, version 3 of the License.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <https://www.gnu.org/licenses/>.

  Placas usadas pelo autor: LILYGO T8-C3 V1.0 e ESP32-C3 Super Mini (para a Super Mini, ative
  BOARD_PROFILE_SUPERMINI mais abaixo). Outras placas e outras famílias do ESP32 não foram testadas.

  Bibliotecas necessárias (Gerenciador de Bibliotecas):
    - "Adafruit NeoPixel"  (Adafruit)
    - "NimBLE-Arduino"     (h2zero), versão 2.6.0 ou mais nova

  Configuração da placa na Arduino IDE (Arduino-ESP32 4.0.0):
    Placa: "ESP32C3 Dev Module"
    USB CDC On Boot: "Enabled"   (para ver o Serial Monitor pela USB)

  Como usar:
    1) Grave o código (1ª vez pelo cabo USB).
    2) Abra a página do projeto (pasta "docs", publicada no GitHub Pages) num navegador com Web
       Bluetooth (Chrome ou Edge; no iPhone, o Bluefy), toque em "Conectar por Bluetooth" e escolha
       "LED-Controller".
    3) Login de fábrica: usuário "admin" / senha "mudar123" (troque na própria página,
       cartão "Conta"). Esqueceu a senha? Coloque RESET_AUTH_ON_BOOT em 1, grave,
       entre com o login de fábrica, troque a senha e volte para 0.

  PINO DE DADOS DA FITA: escolhido na página (cartão "Fita de LEDs"); ao aplicar, a placa reinicia.
  LED_PIN é só o padrão da 1ª vez.
  QUANTIDADE DE LEDS: escolhida na página (cartão "Fita de LEDs"), de 1 até MAX_LEDS, e fica salva.
  Todos os efeitos se adaptam ao comprimento escolhido. O máximo oferecido depende da memória livre da placa:
  o programa confere a memória antes de criar a fita e recusa o que não couber (veja LED_HEAP_RESERVE).

  BOTÃO FÍSICO: um aperto liga/desliga a fita. Por padrão usa o botão BOOT da placa (GPIO9); para
  usar um botão externo, troque BUTTON_PIN na seção CONFIGURAÇÕES. O botão RST não pode ser usado:
  ele só reinicia o chip. Não segure o BOOT ao ligar/reiniciar a placa (entraria no modo de gravação).

  PRODUÇÃO x DEBUG: DEBUG_TELEMETRY (na seção CONFIGURAÇÕES) liga/desliga TODA a telemetria
  e os logs do Serial. Padrão = 0 (produção).

  Atualização pelo Bluetooth (OTA), depois da 1ª gravação: na Arduino IDE use
  Sketch > Exportar Binário Compilado e envie o arquivo "led_ble_control.ino.bin" (NÃO o "merged")
  pelo cartão "Atualização do firmware" da página. A senha pedida é OTA_PASS (abaixo). Durante a
  atualização a fita mostra uma barra azul de progresso; ao terminar fica verde (vermelha = erro).
*/

// Versão deste firmware. A página mostra este número no cartão "Bluetooth", ao lado da versão dela (PAGE_VERSION).
#define FW_VERSION "1.4.3"

// ----- DEBUG / TELEMETRIA -----
//  0 = PRODUÇÃO (padrão): sem telemetria, sem informações de debug na página e sem logs no Serial.
//  1 = DEBUG: liga o cartão "Recursos da placa" da página (memória, temperatura, CPU, tempo ligada,
//      último reinício) e os logs no Serial Monitor.
// Com 0, esse código nem é incluído no programa gravado.
#ifndef DEBUG_TELEMETRY
#define DEBUG_TELEMETRY 0
#endif
#if DEBUG_TELEMETRY
  #define DBG_PRINT(x)      Serial.print(x)
  #define DBG_PRINTLN(x)    Serial.println(x)
  #define DBG_PRINTF(...)   Serial.printf(__VA_ARGS__)
#else
  #define DBG_PRINT(x)      do { } while (0)
  #define DBG_PRINTLN(x)    do { } while (0)
  #define DBG_PRINTF(...)   do { } while (0)
#endif

#include <NimBLEDevice.h>
#include <Update.h>
#include <esp_random.h>
#include <esp_system.h>      // esp_reset_reason(): detecta reinício por queda de tensão (brownout)
#include <driver/gpio.h>     // gpio_reset_pin(): desconecta um pino de qualquer sinal de periférico
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/stream_buffer.h>
#include <new>               // std::nothrow: criar a fita sem derrubar o programa se faltar memória
#include <Preferences.h>
#include <Adafruit_NeoPixel.h>
#include <math.h>

// ====================== CONFIGURAÇÕES ======================
// ----- Perfil da placa -----
//  0 = LILYGO T8-C3 (padrão)
//  1 = ESP32-C3 Super Mini e clones: usa o GPIO4 (longe da antena cerâmica).
#ifndef BOARD_PROFILE_SUPERMINI
#define BOARD_PROFILE_SUPERMINI 0
#endif

#if BOARD_PROFILE_SUPERMINI
  #define LED_PIN          4
#else
  #define LED_PIN          1      // GPIO ligado ao DIN da fita
#endif

// GPIO do LED comum da placa, ou -1 se não houver/for desconhecido. A página marca esse pino na lista, porque ligar o fio
// de dados nele faz o LED da placa acender junto com os dados. LILYGO T8-C3 V1.0: LED verde no GPIO3 (nível alto acende).
// ESP32-C3 Super Mini: LED azul no GPIO8 (nível baixo acende). Confira a sua placa e ajuste se for diferente.
#ifndef ONBOARD_LED_PIN
  #if BOARD_PROFILE_SUPERMINI
    #define ONBOARD_LED_PIN 8
  #else
    #define ONBOARD_LED_PIN 3
  #endif
#endif

// Frequência da CPU em MHz: 160 (padrão), 120 ou 80. Menos MHz = menos consumo e calor, mas cada
// quadro de animação demora mais (com DEBUG_TELEMETRY 1, veja "Recursos da placa" na página para medir).
#ifndef CPU_MHZ
#define CPU_MHZ 160
#endif

// ----- Bluetooth -----
#ifndef BLE_NAME
#define BLE_NAME "LED-Controller"        // nome de fábrica (a página permite trocar; 1 a 20 bytes)
#endif
// Potência inicial do rádio em dBm: -12, -6, 0, 3, 9, 15 ou 18. Também ajustável pela página.
#ifndef BLE_TX_DBM
#define BLE_TX_DBM 9
#endif
#if (BLE_TX_DBM != -12) && (BLE_TX_DBM != -6) && (BLE_TX_DBM != 0) && (BLE_TX_DBM != 3) && (BLE_TX_DBM != 9) && (BLE_TX_DBM != 15) && (BLE_TX_DBM != 18)
  #error "BLE_TX_DBM deve ser -12, -6, 0, 3, 9, 15 ou 18."
#endif
// Intervalo de conexão pedido ao aparelho, em unidades de 1,25 ms (12 = 15 ms, 24 = 30 ms).
// Menor = comandos mais rápidos; maior = economiza energia. O aparelho pode não aceitar.
#ifndef BLE_CONN_MIN_INTERVAL
#define BLE_CONN_MIN_INTERVAL 12
#endif
#ifndef BLE_CONN_MAX_INTERVAL
#define BLE_CONN_MAX_INTERVAL 24
#endif
// Quantos aparelhos podem ficar conectados ao mesmo tempo (o NimBLE permite 3 por padrão).
#ifndef BLE_MAX_CLIENTS
#define BLE_MAX_CLIENTS 3
#endif
// Quem conecta e não faz login é desconectado depois deste tempo (libera a vaga).
#ifndef BLE_AUTH_TIMEOUT_MS
#define BLE_AUTH_TIMEOUT_MS 120000UL
#endif
#if (BLE_MAX_CLIENTS < 1) || (BLE_MAX_CLIENTS > 3)
  #error "BLE_MAX_CLIENTS: use de 1 a 3."
#endif

struct BleClient;   // declarado aqui em cima porque a Arduino IDE cria protótipos antes das definições

// ----- Botão físico que liga/desliga a fita -----
// BUTTON_ENABLED: 1 = botão ativo; 0 = sem botão (nada disso entra no programa).
// BUTTON_PIN: número do GPIO onde o botão está ligado. TROQUE SÓ ESTA LINHA para usar outro pino.
//   9  = botão BOOT que já vem na placa (padrão: não precisa de nenhum componente extra).
//   Botão externo: ligue um lado do botão ao GPIO escolhido e o outro lado ao GND (sem resistor: usa-se
//   o resistor interno). Pinos recomendados: 3, 4, 5, 6, 7, 10 (e 0 ou 1 se não forem a fita ou a antena).
//   Evite: 2 e 8 (pinos de inicialização), 11 a 17 (memória flash do chip) e 18/19 (porta USB).
//   Os pinos 20 e 21 funcionam, desde que "USB CDC On Boot" esteja ativado na Arduino IDE.
// BUTTON_ACTIVE_LOW: 1 = o botão liga o pino ao GND ao ser apertado (o normal); 0 = liga ao 3,3 V.
// BUTTON_DEBOUNCE_MS: tempo em que o sinal precisa ficar estável para valer (filtra o "tremido" do botão).
#ifndef BUTTON_ENABLED
#define BUTTON_ENABLED 1
#endif
#ifndef BUTTON_PIN
#define BUTTON_PIN 9
#endif
#ifndef BUTTON_ACTIVE_LOW
#define BUTTON_ACTIVE_LOW 1
#endif
#ifndef BUTTON_DEBOUNCE_MS
#define BUTTON_DEBOUNCE_MS 40
#endif

#if BUTTON_ENABLED
  #if (BUTTON_PIN < 0) || (BUTTON_PIN > 21)
    #error "BUTTON_PIN invalido: o ESP32-C3 tem GPIO de 0 a 21."
  #endif
  #if (BUTTON_PIN >= 11) && (BUTTON_PIN <= 17)
    #error "BUTTON_PIN de 11 a 17 e a memoria flash do chip: escolha outro pino."
  #endif
  #if (BUTTON_PIN == 18) || (BUTTON_PIN == 19)
    #error "BUTTON_PIN 18 e 19 e a porta USB do chip: escolha outro pino."
  #endif
  #if BUTTON_PIN == LED_PIN
    #error "BUTTON_PIN nao pode ser o mesmo pino da fita de LEDs (LED_PIN): escolha outro."
  #endif
  #if (BUTTON_PIN == 2) || (BUTTON_PIN == 8)
    #warning "BUTTON_PIN 2 e 8 sao pinos de inicializacao: se o botao estiver apertado ao ligar, a placa pode nao iniciar."
  #endif
#endif
// Quantidade de LEDs: é escolhida NA PÁGINA (cartão "Fita de LEDs") e fica salva. Aqui ficam só os limites do programa.
#ifndef MAX_LEDS
#define MAX_LEDS         512   // MÁXIMO aceito (define o tamanho das variáveis). Cada LED usa ~130 bytes de RAM: ~30 do programa + ~100 da biblioteca NeoPixel no ESP32
#endif
#ifndef DEFAULT_LEDS
#define DEFAULT_LEDS     32    // valor da 1ª vez, antes de você escolher na página
#endif
#if (MAX_LEDS < 1) || (MAX_LEDS > 2000) || (DEFAULT_LEDS < 1) || (DEFAULT_LEDS > MAX_LEDS)
  #error "MAX_LEDS deve ficar entre 1 e 2000 e DEFAULT_LEDS entre 1 e MAX_LEDS."
#endif
// Memória: no ESP32 cada LED consome ~99 bytes: 3 do buffer de pixels + ~96 do bloco de transmissão que a biblioteca NeoPixel
// aloca no 1º envio (24 bits x 4 bytes por símbolo do periférico RMT). Se esse bloco não couber na memória, a biblioteca NÃO envia
// dados e a fita para sem nenhum aviso. Por isso, antes de criar a fita o programa confere a memória livre de verdade e só aceita
// uma quantidade que caiba, mantendo LED_HEAP_RESERVE bytes livres para o Bluetooth e o resto do programa.
#ifndef LED_HEAP_RESERVE
#define LED_HEAP_RESERVE 32768
#endif
#define LED_PX_BYTES_PER_LED   3
#define LED_RMT_BYTES_PER_LED  96
#define LED_BYTES_PER_LED      (LED_PX_BYTES_PER_LED + LED_RMT_BYTES_PER_LED)
#define LED_OVERHEAD_BYTES     256
#define LED_TYPE         (NEO_GRB + NEO_KHZ800)  // Se as cores saírem trocadas, tente NEO_RGB

// Brilho real (0-255) que corresponde a 100% no slider.
// 255 = brilho máximo (o autor mediu ~1,15 A na alimentação com 32 LEDs em branco total). Reduza para limitar a corrente.
#define BRIGHTNESS_LIMIT 255

// Faixa da velocidade dos efeitos (passos por segundo), com escala exponencial
// no slider (parece linear ao olho). Slider 1 = RATE_MIN, slider 100 = RATE_MAX.
#define RATE_MIN         6.0f
#define RATE_MAX         150.0f

// Arco-íris (efeito 1): DUAS opções independentes, cada uma 0 ou 1. Dá para combinar as quatro formas.
//
// RAINBOW_REVERSE: sentido do MOVIMENTO das cores
//   0 = andam em direção ao INÍCIO da fita (o lado da placa, onde entra o fio de dados)
//   1 = andam em direção ao FIM da fita
// RAINBOW_REVERSE_COLORS: ORDEM das cores ao longo da fita, olhando do início para o fim
//   0 = vermelho, amarelo, verde, ciano, azul, magenta
//   1 = vermelho, magenta, azul, ciano, verde, amarelo
// Uma opção não altera a outra: a ordem das cores não muda o sentido do movimento, e vice-versa.
// Se o seu Arco-íris estiver fluindo para o lado oposto ao que você quer, troque RAINBOW_REVERSE (0 <-> 1).
#ifndef RAINBOW_REVERSE
#define RAINBOW_REVERSE         1
#endif
#ifndef RAINBOW_REVERSE_COLORS
#define RAINBOW_REVERSE_COLORS  1
#endif
#if (RAINBOW_REVERSE != 0) && (RAINBOW_REVERSE != 1)
  #error "RAINBOW_REVERSE deve ser 0 ou 1."
#endif
#if (RAINBOW_REVERSE_COLORS != 0) && (RAINBOW_REVERSE_COLORS != 1)
  #error "RAINBOW_REVERSE_COLORS deve ser 0 ou 1."
#endif

// Taxa de atualização dos efeitos animados (ms por quadro).
// Em fitas longas o intervalo aumenta sozinho: o envio leva ~30 µs por LED (veja gFrameUs).
#define FRAME_MS         10

// Com a fita parada (cor fixa ou apagada) nada muda, então nada precisaria ser enviado. Mesmo assim o quadro é reenviado neste
// intervalo (ms): assim a fita se recupera sozinha se a fonte dela for ligada depois da placa ou se um ruído trocar alguma cor.
#define IDLE_REFRESH_MS  1000

// Curva de gama do slider de brilho. O olho não percebe luz de forma linear: sem isso, metade
// do curso do slider parece "tudo igual". Com 2.2 cada passo do slider parece o mesmo aumento.
// (Use 1.0 para um slider linear.)
#define BRIGHTNESS_GAMMA 2.2f

// Nível mínimo (0-255) do canal mais forte quando o slider está em 1%. Garante que a fita acende
// de verdade logo no começo do slider. Se 1% ainda parecer apagado, suba para 3 ou 4.
#define BRIGHTNESS_MIN_LEVEL 2.0f

// Abaixo deste brilho (≈12% do máximo real) as cores fixas usam "dithering": a placa alterna entre
// níveis vizinhos a cada quadro para a cor continuar exata mesmo com poucos níveis disponíveis.
#define DITHER_BELOW 8224

// ----- Login e atualização pelo Bluetooth -----
#define DEFAULT_USER       "admin"      // login de FÁBRICA (a página permite trocar)
#define DEFAULT_PASS       "mudar123"
#define RESET_AUTH_ON_BOOT 0            // 1 = volta ao login de fábrica no próximo boot
#ifndef OTA_ENABLED
#define OTA_ENABLED 1                   // 0 = sem atualização pelo Bluetooth (só pelo cabo USB)
#endif
const char* OTA_PASS = "ledota1234";    // senha da atualização pelo Bluetooth: TROQUE
// ===========================================================

// LED_PIN é só o pino PADRÃO da 1ª vez: depois você escolhe o pino na página (cartão "Fita de LEDs") e ele fica salvo.
#if (LED_PIN < 0) || (LED_PIN > 21) || (LED_PIN == 11) || (LED_PIN >= 12 && LED_PIN <= 19)
  #error "LED_PIN invalido: no ESP32-C3 os GPIO 11 a 19 sao da memoria flash/USB. Use 0-8, 10, 20 ou 21."
#endif
#if (LED_PIN == 2) || (LED_PIN == 8) || (LED_PIN == 9)
  #warning "LED_PIN e um pino de inicializacao (GPIO 2, 8 ou 9): a fita ligada nele pode atrapalhar o boot. Prefira 3 a 7 ou 10."
#endif
// A fita é criada com "new" e o construtor normal (como a Adafruit recomenda), depois de ler a quantidade e o pino salvos.
// Para trocar a quantidade de LEDs ela é destruída e recriada: o programa NÃO usa updateLength().
Adafruit_NeoPixel* strip = nullptr;
int numLeds = DEFAULT_LEDS;                    // quantidade ATUAL de LEDs (escolhida na página)
int ledPin  = LED_PIN;                         // pino de dados ATUAL da fita (escolhido na página; vale após reiniciar)
bool     pinRestart   = false;                 // true = o pino foi trocado: a placa reinicia em instantes
uint32_t pinRestartAt = 0;

// Pinos que a página pode oferecer. Fora da lista: 9 (botão BOOT), 11-17 (memória flash), 18-19 (USB) e o pino do botão físico.
static bool ledPinAllowed(int p) {
  if (p == LED_PIN) return true;                 // o padrão escolhido no código sempre vale
  if (p < 0 || p > 21) return false;
  if (p == 9 || p == 11 || (p >= 12 && p <= 19)) return false;
#if BUTTON_ENABLED
  if (p == BUTTON_PIN) return false;
#endif
#if DEBUG_TELEMETRY && !(defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT)
  if (p == 20 || p == 21) return false;          // diagnóstico ligado e sem USB CDC: o Serial usa a UART0 nestes pinos
#endif
  return true;                                   // 0-8, 10, 20, 21
}

// IMPORTANTE: o ESP32 liga o sinal de saída do transmissor da fita ao pino por uma "matriz de pinos", e essa ligação
// SOBREVIVE ao reinício por software. Como o sinal é sempre o mesmo, cada pino já usado continuaria enviando os dados
// da fita (a fita passaria a funcionar em TODOS os pinos usados antes). Por isso, a cada boot (e antes de reiniciar)
// todos os outros pinos da lista são desconectados com gpio_reset_pin(). Nunca toca nos pinos 9, 11-19 nem no do botão.
// ATENÇÃO: gpio_reset_pin() deixa o pull-up interno LIGADO. Em pino com LED da placa (GPIO3 da LILYGO T8-C3: LED verde que
// acende em nível alto) esse pull-up passa uma corrente pequena pelo LED e o deixa aceso fraco o tempo todo. Por isso, logo
// depois, o pull-up é desligado (pino flutuante: não alimenta nada que esteja ligado nele).
static void ledPinsRelease() {
  for (int p = 0; p <= 21; p++) {
    if (p == ledPin || p == 9 || !ledPinAllowed(p)) continue;
#if DEBUG_TELEMETRY && !(defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT)
    if (p == 20 || p == 21) continue;            // sem USB CDC, o Serial do diagnóstico usa a UART0 nestes pinos
#endif
    gpio_reset_pin((gpio_num_t)p);
    gpio_set_pull_mode((gpio_num_t)p, GPIO_FLOATING);
  }
}
Preferences prefs;

struct State {
  bool    on    = true;
  uint8_t r     = 255;
  uint8_t g     = 0;
  uint8_t b     = 120;
  uint8_t br    = 60;    // brilho em % (0-100)
  uint8_t mode  = 0;     // 0 sólida,1 arco-íris,2 respirar,3 perseguir,4 cintilar,5 varredura,
                         // (a numeração completa está em "Numeração dos efeitos", logo abaixo)
  uint8_t sp    = 50;    // velocidade 1-100
} st;

// Numeração dos efeitos (precisa bater com a lista da página):
//   0 Cor sólida, 1 Arco-íris, 2 Respirar, 3 Perseguir, 4 Cintilar, 5 Varredura,
//   6 Fogo, 7 Meteoro, 8 Scanner, 9 Fogos de artifício, 10 Nascer do sol, 11 Giroflex da polícia
//   --- a partir do 12 os efeitos reagem ao áudio (precisam da página capturando som) ---
//   12 VU (barra), 13 Espectro, 14 Pulso (graves), 15 VU do centro, 16 VU por frequência,
//   17 Ondas na batida, 18 Cor pelo som
#define FIRST_AUDIO_MODE   12
#define MODE_BEAT_RIPPLES  17
const uint8_t NUM_MODES = 19;
// Versão desta numeração, gravada junto com o efeito: 1 = sem o Giroflex (o 11 era o VU em barra); 2 = a atual. Aumente se
// renumerar os efeitos e trate a versão antiga em loadState(). O led_web_control usa a mesma chave ("fxv") e os mesmos valores.
#define FX_NUMBERING       2

// ----- Áudio (modos 12 a 18): dados enviados pela página via Bluetooth -----
#define NUM_BANDS 16
uint8_t       audioT = 0;                 // nível geral recebido (0-255)
uint8_t       bandsT[NUM_BANDS];          // bandas de frequência recebidas (0-255)
volatile uint32_t lastAudioMs = 0;        // escrito pela tarefa do Bluetooth
float         lvl = 0, peak = 0;          // nível suavizado e marcador de pico
float         bandSm[NUM_BANDS];          // bandas suavizadas
uint32_t      peakHold = 0;

// 12800 é divisível por 100 (Respirar) e por 128 (Arco-íris). Nos efeitos que andam pela fita a fase é multiplicada
// por numLeds/32, e 12800·N/32 = 400·N é múltiplo de N e de 2N: a fase pode "dar a volta" sem saltos visíveis
// em qualquer quantidade de LEDs.
const float PHASE_WRAP = 12800.0f;

float         phase       = 0;
float         twAcc       = 0;
float         twAccS      = 0;   // acumulador de passos "espaciais" (escalados pelo comprimento da fita)
unsigned long lastFrameUs = 0;
unsigned long lastChange  = 0;
bool          forceRender = true;
bool          dirty       = false;
bool          wasOff      = false;
uint8_t       tw[MAX_LEDS];   // intensidades do efeito "cintilar"
#if DEBUG_TELEMETRY
float         frameCostUs = 0;       // custo médio de desenhar+enviar um quadro (µs), para diagnóstico
#endif

// Declarações antecipadas (usadas antes de serem definidas)
static void advSetup();
void saveState();
String stateJson();
void applyCommand(const String& s);
static void broadcastState(const BleClient* except);

// ===== AUTH_MODULE_BEGIN =====
namespace lc {
// ---------- SHA-256 / HMAC-SHA256 próprios (sem depender da versão do mbedtls) ----------
static const uint32_t SHA_K[64] = {
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

struct Sha256 {
  uint32_t h[8];
  uint64_t total;
  uint8_t  buf[64];
  uint8_t  n;
};

#define SHA_ROR(x, c) (((x) >> (c)) | ((x) << (32 - (c))))

static void sha256Block(Sha256& s, const uint8_t* p) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++)
    w[i] = ((uint32_t)p[i*4] << 24) | ((uint32_t)p[i*4+1] << 16) | ((uint32_t)p[i*4+2] << 8) | p[i*4+3];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = SHA_ROR(w[i-15], 7) ^ SHA_ROR(w[i-15], 18) ^ (w[i-15] >> 3);
    uint32_t s1 = SHA_ROR(w[i-2], 17) ^ SHA_ROR(w[i-2], 19) ^ (w[i-2] >> 10);
    w[i] = w[i-16] + s0 + w[i-7] + s1;
  }
  uint32_t a = s.h[0], b = s.h[1], c = s.h[2], d = s.h[3];
  uint32_t e = s.h[4], f = s.h[5], g = s.h[6], hh = s.h[7];
  for (int i = 0; i < 64; i++) {
    uint32_t S1 = SHA_ROR(e, 6) ^ SHA_ROR(e, 11) ^ SHA_ROR(e, 25);
    uint32_t ch = (e & f) ^ (~e & g);
    uint32_t t1 = hh + S1 + ch + SHA_K[i] + w[i];
    uint32_t S0 = SHA_ROR(a, 2) ^ SHA_ROR(a, 13) ^ SHA_ROR(a, 22);
    uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t t2 = S0 + mj;
    hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  s.h[0] += a; s.h[1] += b; s.h[2] += c; s.h[3] += d;
  s.h[4] += e; s.h[5] += f; s.h[6] += g; s.h[7] += hh;
}

static void sha256Init(Sha256& s) {
  static const uint32_t init[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                                   0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
  for (int i = 0; i < 8; i++) s.h[i] = init[i];
  s.total = 0;
  s.n = 0;
}

static void sha256Update(Sha256& s, const uint8_t* data, size_t len) {
  s.total += len;
  while (len > 0) {
    size_t take = 64 - s.n;
    if (take > len) take = len;
    memcpy(s.buf + s.n, data, take);
    s.n += take; data += take; len -= take;
    if (s.n == 64) { sha256Block(s, s.buf); s.n = 0; }
  }
}

static void sha256Final(Sha256& s, uint8_t out[32]) {
  uint64_t bits = s.total * 8;
  uint8_t pad = 0x80;
  sha256Update(s, &pad, 1);
  uint8_t zero = 0;
  while (s.n != 56) sha256Update(s, &zero, 1);
  uint8_t lenb[8];
  for (int i = 0; i < 8; i++) lenb[i] = (uint8_t)(bits >> (56 - 8 * i));
  sha256Update(s, lenb, 8);
  for (int i = 0; i < 8; i++) {
    out[i*4]   = (uint8_t)(s.h[i] >> 24);
    out[i*4+1] = (uint8_t)(s.h[i] >> 16);
    out[i*4+2] = (uint8_t)(s.h[i] >> 8);
    out[i*4+3] = (uint8_t)(s.h[i]);
  }
}

static void sha256(const uint8_t* data, size_t len, uint8_t out[32]) {
  Sha256 s; sha256Init(s); sha256Update(s, data, len); sha256Final(s, out);
}

// HMAC-SHA256 (chave de até 64 bytes)
static void hmacSha256(const uint8_t* key, size_t klen, const uint8_t* msg, size_t mlen, uint8_t out[32]) {
  uint8_t k[64] = {0};
  if (klen > 64) sha256(key, klen, k); else memcpy(k, key, klen);
  uint8_t ipad[64], opad[64];
  for (int i = 0; i < 64; i++) { ipad[i] = k[i] ^ 0x36; opad[i] = k[i] ^ 0x5c; }
  uint8_t inner[32];
  Sha256 s;
  sha256Init(s); sha256Update(s, ipad, 64); sha256Update(s, msg, mlen); sha256Final(s, inner);
  sha256Init(s); sha256Update(s, opad, 64); sha256Update(s, inner, 32); sha256Final(s, out);
}

static void toHex(const uint8_t* in, size_t n, char* out) {
  static const char* H = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) { out[i*2] = H[in[i] >> 4]; out[i*2+1] = H[in[i] & 15]; }
  out[n*2] = 0;
}

static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static bool fromHex(const char* in, uint8_t* out, size_t n) {
  if (strlen(in) != n * 2) return false;
  for (size_t i = 0; i < n; i++) {
    int a = hexVal(in[i*2]), b = hexVal(in[i*2+1]);
    if (a < 0 || b < 0) return false;
    out[i] = (uint8_t)((a << 4) | b);
  }
  return true;
}

// Chave derivada: h = SHA256(salt ":" usuário ":" senha); depois (N-1) vezes h = SHA256(h || salt)
#define KDF_ROUNDS 2000
static void deriveKey(const char* saltHex, const char* user, const char* pass, uint8_t out[32]) {
  String msg = String(saltHex) + ":" + user + ":" + pass;
  uint8_t h[32];
  sha256((const uint8_t*)msg.c_str(), msg.length(), h);
  size_t sl = strlen(saltHex);
  uint8_t tmp[32 + 64];
  for (int i = 1; i < KDF_ROUNDS; i++) {
    memcpy(tmp, h, 32);
    memcpy(tmp + 32, saltHex, sl);
    sha256(tmp, 32 + sl, h);
  }
  memcpy(out, h, 32);
}

// Comparação em tempo constante
static bool constEq(const char* a, const char* b) {
  size_t la = strlen(a), lb = strlen(b);
  uint8_t diff = (la != lb) ? 1 : 0;
  for (size_t i = 0; i < lb; i++) diff |= (uint8_t)((i < la ? a[i] : 0) ^ b[i]);
  return diff == 0;
}
}  // namespace lc
using namespace lc;

// ---------------------------- Autenticação (login por desafio-resposta) ----------------------------
// Fluxo: a página pede um "nonce" (número aleatório de uso único) e a placa devolve também o "salt".
// A página calcula K = derivarChave(salt, usuário, senha) e responde HMAC-SHA256(K, "auth|" + nonce).
// A SENHA NUNCA TRAFEGA e a resposta não pode ser reaproveitada (o nonce vale uma vez só, 30 s).
// No Bluetooth não há token de sessão: a autorização vale só para AQUELA conexão e acaba quando ela cai.
#define NONCE_TTL_MS   30000UL

Preferences authPrefs;
String      authUser;
char        authSalt[33];      // 16 bytes em hex
char        authKeyHex[65];    // chave derivada (32 bytes em hex) — a senha em si não é guardada

struct BleClient {
  bool          used;
  volatile bool authed;        // lido também pela tarefa do Bluetooth (áudio e OTA)
  uint16_t      handle;        // identificador da conexão no NimBLE
  uint32_t      since;         // quando conectou (ou deixou de estar logado)
  char          nonce[33];     // desafio pendente ("" = nenhum)
  uint32_t      nonceAt;
};
static BleClient clients[BLE_MAX_CLIENTS];

uint8_t  authFails  = 0;
uint32_t lockUntil  = 0;
bool     lockActive = false;

static void randHexStr(char* out, size_t nBytes) {
  uint8_t b[32];
  esp_fill_random(b, nBytes);
  toHex(b, nBytes, out);
}

void authSave() {
  authPrefs.begin("ledauth", false);
  authPrefs.putString("user", authUser);
  authPrefs.putString("salt", authSalt);
  authPrefs.putString("key", authKeyHex);
  authPrefs.end();
}

void authFactoryReset() {
  authUser = DEFAULT_USER;
  randHexStr(authSalt, 16);
  uint8_t k[32];
  deriveKey(authSalt, authUser.c_str(), DEFAULT_PASS, k);
  toHex(k, 32, authKeyHex);
  authSave();
}

void authLoad() {
  authPrefs.begin("ledauth", false);
#if RESET_AUTH_ON_BOOT
  authPrefs.clear();
#endif
  authUser = authPrefs.getString("user", "");
  String salt = authPrefs.getString("salt", "");
  String key  = authPrefs.getString("key", "");
  authPrefs.end();
  uint8_t tmp[32];
  if (authUser.length() == 0 || salt.length() != 32 || key.length() != 64 || !fromHex(key.c_str(), tmp, 32)) {
    authFactoryReset();
    DBG_PRINT("Login padrao criado -> usuario: ");
    DBG_PRINT(DEFAULT_USER);
    DBG_PRINT("  senha: ");
    DBG_PRINTLN(DEFAULT_PASS);
  } else {
    strcpy(authSalt, salt.c_str());
    strcpy(authKeyHex, key.c_str());
  }
}

// ----- Proteção contra tentativas em massa: 5 erros seguidos bloqueiam por 15 s, 30 s, 60 s... (máx. 5 min)
static bool isLocked(uint32_t& waitSecs) {
  if (!lockActive) return false;
  int32_t left = (int32_t)(lockUntil - millis());
  if (left <= 0) { lockActive = false; return false; }
  waitSecs = (uint32_t)((left + 999) / 1000);
  return true;
}

static void registerFail() {
  if (authFails < 250) authFails++;
  if (authFails >= 5) {
    int sh = authFails - 5;
    if (sh > 5) sh = 5;
    uint32_t secs = 15UL << sh;
    if (secs > 300) secs = 300;
    lockUntil  = millis() + secs * 1000UL;
    lockActive = true;
  }
}

// ----- Desafio de uso único, um por conexão
static void nonceCreate(BleClient& c) {
  randHexStr(c.nonce, 16);
  c.nonceAt = millis();
}
// Consome o desafio pendente (vale uma vez só). Devolve false se não há ou se expirou.
static bool nonceTake(BleClient& c, char* out) {
  bool ok = c.nonce[0] && millis() - c.nonceAt <= NONCE_TTL_MS;
  strcpy(out, c.nonce);
  c.nonce[0] = 0;
  return ok;
}
// Confere HMAC-SHA256(chave, msg) contra a resposta em hexadecimal
static bool checkMac(const uint8_t key[32], const String& msg, const String& respHex) {
  uint8_t mac[32];
  hmacSha256(key, 32, (const uint8_t*)msg.c_str(), msg.length(), mac);
  char hex[65];
  toHex(mac, 32, hex);
  return constEq(hex, respHex.c_str());
}

static bool validUserName(const char* u) {
  size_t l = strlen(u);
  if (l < 1 || l > 24) return false;
  for (size_t i = 0; i < l; i++) {
    char c = u[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '.' || c == '@' || c == '-';
    if (!ok) return false;
  }
  return true;
}

// ----- Troca de usuário/senha -----
// A página prova que sabe a senha ATUAL e manda a chave nova CIFRADA (quem escuta o ar não a descobre):
//   c = chaveNova XOR HMAC(K, "key-enc|" + nonce)
//   r = HMAC(K, "passwd|" + nonce + "|" + usuárioNovo + "|" + saltNovo + "|" + c)
static const char* authChangePassword(BleClient& cl, const String& nu, const String& ns, const String& c, const String& r, uint32_t& wait) {
  if (isLocked(wait)) return "locked";
  char n[33];
  if (!nonceTake(cl, n)) return "nonce";
  uint8_t key[32];
  if (!fromHex(authKeyHex, key, 32)) return "params";
  if (!checkMac(key, String("passwd|") + n + "|" + nu + "|" + ns + "|" + c, r)) {
    registerFail();
    isLocked(wait);
    return "creds";
  }
  uint8_t salt[16], enc[32], ks[32], nk[32];
  if (!validUserName(nu.c_str()) || !fromHex(ns.c_str(), salt, 16) || !fromHex(c.c_str(), enc, 32)) return "params";
  String m = String("key-enc|") + n;
  hmacSha256(key, 32, (const uint8_t*)m.c_str(), m.length(), ks);
  for (int i = 0; i < 32; i++) nk[i] = enc[i] ^ ks[i];
  authFails = 0;
  authUser = nu;
  strncpy(authSalt, ns.c_str(), 32); authSalt[32] = 0;
  toHex(nk, 32, authKeyHex);
  authSave();
  return nullptr;                       // nullptr = deu certo
}
// ===== AUTH_MODULE_END =====

// ===== POWER_MODULE_BEGIN =====
// ---------------------------- Potência do Bluetooth (ajustável pela página) ----------------------------
// Potência ALTA = mais alcance, mais consumo e calor. Potência BAIXA = menos calor, alcance menor.
// Uma troca é só um TESTE de 25 s: se você não confirmar (por exemplo, porque a conexão caiu), a placa volta
// sozinha ao valor anterior. Se a placa reiniciar por queda de tensão, ela desce um degrau sozinha.
#define TP_TRIAL_MS 25000UL
#define TP_NSTEPS 7
static const int TP_STEPS[TP_NSTEPS] = {-12, -6, 0, 3, 9, 15, 18};    // dBm
static Preferences blePrefs;
static int      tpDbm = BLE_TX_DBM;     // potência em uso
static int      tpPrev = BLE_TX_DBM;    // valor anterior, para voltar se o teste não for confirmado
static bool     tpTrial = false;
static uint32_t tpTrialEnd = 0;
static bool     tpAuto = false;         // true = a placa reduziu sozinha por causa de quedas de tensão

static bool tpValid(int q) {
  for (int i = 0; i < TP_NSTEPS; i++) if (TP_STEPS[i] == q) return true;
  return false;
}
static void tpApply() { NimBLEDevice::setPower((int8_t)tpDbm); }
static void tpSave() {
  blePrefs.begin("ledble", false);
  blePrefs.putInt("dbm", tpDbm);
  blePrefs.putBool("auto", tpAuto);
  blePrefs.end();
}
// Chamar no setup(), antes de ligar o Bluetooth. brownout = o último reinício foi por queda de tensão.
static void tpLoad(bool brownout) {
  blePrefs.begin("ledble", false);
  tpDbm = blePrefs.getInt("dbm", BLE_TX_DBM);
  tpAuto = blePrefs.getBool("auto", false);
  blePrefs.end();
  if (!tpValid(tpDbm)) tpDbm = BLE_TX_DBM;                        // valor gravado inválido: ignora
  if (brownout) {                                                 // caiu a tensão no boot anterior: desce um degrau
    int idx = 0;
    for (int i = 0; i < TP_NSTEPS; i++) if (TP_STEPS[i] < tpDbm) idx = i;
    tpDbm = TP_STEPS[idx];
    tpAuto = true;
    tpSave();
  }
}
static bool tpTrialStart(int q) {
  if (!tpValid(q)) return false;
  if (!tpTrial) tpPrev = tpDbm;                                   // um novo teste durante outro mantém o valor ORIGINAL
  tpDbm = q;
  tpApply();
  tpTrial = true;
  tpTrialEnd = millis() + TP_TRIAL_MS;
  return true;
}
static bool tpConfirm() {
  if (!tpTrial) return false;
  tpTrial = false;
  tpAuto = false;
  tpSave();
  return true;
}
static void tpTick() {
  if (tpTrial && (int32_t)(millis() - tpTrialEnd) >= 0) {         // não confirmou a tempo: volta ao valor anterior
    tpTrial = false;
    tpDbm = tpPrev;
    tpApply();
  }
}
static int tpSecondsLeft() {
  if (!tpTrial) return 0;
  int32_t ms = (int32_t)(tpTrialEnd - millis());
  return ms <= 0 ? 0 : (int)((ms + 999) / 1000);
}
// ===== POWER_MODULE_END =====

// ===== BUTTON_MODULE_BEGIN =====
// ---------------------------- Botão físico (liga/desliga) ----------------------------
// O sinal só é aceito depois de ficar estável por BUTTON_DEBOUNCE_MS (filtra o "tremido" mecânico do botão).
// Cada aperto gera UM evento, na hora em que o botão é apertado. Segurar o botão não repete.
#if BUTTON_ENABLED
static bool     btnRaw = false, btnStable = false;
static uint32_t btnChangedAt = 0;

static bool buttonReadPressed() {
  int v = digitalRead(BUTTON_PIN);
  return BUTTON_ACTIVE_LOW ? (v == LOW) : (v == HIGH);
}

static void buttonInit() {
  pinMode(BUTTON_PIN, BUTTON_ACTIVE_LOW ? INPUT_PULLUP : INPUT_PULLDOWN);
  btnRaw = btnStable = buttonReadPressed();   // se já estiver apertado ao ligar, só conta depois de soltar e apertar de novo
  btnChangedAt = millis();
}

// Devolve true uma única vez por aperto. Chamar a cada volta do loop().
static bool buttonPressedEvent() {
  bool r = buttonReadPressed();
  uint32_t now = millis();
  if (r != btnRaw) { btnRaw = r; btnChangedAt = now; }                 // mudou: recomeça a contar a estabilidade
  if (btnRaw != btnStable && now - btnChangedAt >= BUTTON_DEBOUNCE_MS) {
    btnStable = btnRaw;
    if (btnStable) return true;                                         // soltar não gera evento
  }
  return false;
}
#endif
// ===== BUTTON_MODULE_END =====

// ---------------------------- Velocidade e áudio dos efeitos ----------------------------

// Passos por segundo, com escala exponencial: cada ponto do slider muda a
// velocidade pela mesma proporção, o que o olho percebe como linear.
float stepRate() {
  static int   lastSp = -1;
  static float rate   = RATE_MIN;
  if (st.sp != lastSp) {                         // só recalcula quando o slider muda (powf é lento sem FPU)
    lastSp = st.sp;
    rate = RATE_MIN * powf(RATE_MAX / RATE_MIN, (st.sp - 1) / 99.0f);
  }
  return rate;
}

// Suaviza os dados de áudio: subida instantânea, queda gradual (como um VU real)
void updateAudio(float dt) {
  uint32_t last = lastAudioMs;              // lido ANTES de millis(): um pacote que chegue entre os dois não pode deixar a conta negativa
  uint32_t now  = millis();
  bool fresh = (now - last) < 600;          // sem dados há 0,6 s -> apaga suavemente
  float fall = 450.0f * dt;

  float t = fresh ? audioT : 0;
  if (t > lvl) lvl = t;
  else { lvl -= fall; if (lvl < t) lvl = t; }

  for (int b = 0; b < NUM_BANDS; b++) {
    float tb = fresh ? bandsT[b] : 0;
    if (tb > bandSm[b]) bandSm[b] = tb;
    else { bandSm[b] -= fall; if (bandSm[b] < tb) bandSm[b] = tb; }
  }

  if (lvl >= peak) { peak = lvl; peakHold = now + 350; }
  else if ((int32_t)(now - peakHold) > 0) { peak -= 120.0f * dt; if (peak < lvl) peak = lvl; }
}

// ===== FX_MODULE_BEGIN =====
// ---------------------------- Efeitos ----------------------------
// Fogo, Meteoro, Scanner, Fogos de artifício, Nascer do sol, Giroflex da polícia; VU do centro, VU por frequência, Ondas na batida, Cor pelo som.
// A quantidade de LEDs (numLeds) é escolhida na página e pode mudar com a fita ligada. Tudo o que se MOVE ao longo da fita
// é escalado por gLenScale = numLeds / 32 (32 = tamanho de referência): uma varredura leva o mesmo tempo numa fita curta
// ou longa, e o tamanho de caudas, faíscas e ondas acompanha o comprimento.
#ifndef FIRE_COOLING
#define FIRE_COOLING   90      // quanto o fogo esfria (maior = chama mais baixa)
#endif
#ifndef FIRE_SPARKING
#define FIRE_SPARKING  200     // chance de nascer uma faísca nova (0-255)
#endif
#define MAX_SPARKS     64
#define MAX_PULSES     8

static uint32_t gScale16  = 65536;                          // brilho atual em ponto fixo: 65536 = 100% (já com gama)
float           gDt       = 0.01f;                          // duração do quadro atual, em segundos
float           gLenScale = DEFAULT_LEDS / 32.0f;           // numLeds / 32
uint32_t        gFrameUs  = (uint32_t)FRAME_MS * 1000UL;    // intervalo entre quadros (cresce em fitas muito longas)

// Brilho do slider (0-100) -> escala em ponto fixo. Curva: piso visível em 1% + gama acima disso.
static uint32_t cachedScale16 = 0;
static int      cachedBr      = -1;
static uint32_t briScale16() {
  if (st.br != cachedBr) {                       // só recalcula quando o slider muda (powf é lento sem FPU)
    cachedBr = st.br;
    if (st.br == 0) {
      cachedScale16 = 0;                         // 0% = apagado de verdade
    } else {
      float x    = st.br / 100.0f;
      float lim  = BRIGHTNESS_LIMIT / 255.0f;    // teto de brilho configurado
      float minS = BRIGHTNESS_MIN_LEVEL / 255.0f;
      if (minS > lim) minS = lim;
      float v = minS + (lim - minS) * powf(x, BRIGHTNESS_GAMMA);
      cachedScale16 = (uint32_t)(v * 65536.0f + 0.5f);
    }
  }
  return cachedScale16;
}

// Dithering temporal: o resto da conta (parte fracionária) de cada canal é somado no quadro seguinte.
// Em média o LED recebe exatamente valor*brilho, mesmo quando isso é, por exemplo, 0,47 de um nível.
static uint16_t dErr[MAX_LEDS][3];
static void ditherInit() {
  for (int i = 0; i < MAX_LEDS; i++) for (int c = 0; c < 3; c++) dErr[i][c] = 0x8000;   // começa arredondando ao mais próximo
}
static inline uint8_t ditherCh(int i, int c, uint8_t v) {
  uint32_t t = (uint32_t)v * gScale16 + dErr[i][c];
  dErr[i][c] = (uint16_t)(t & 0xFFFF);
  uint32_t o = t >> 16;
  return o > 255 ? 255 : (uint8_t)o;
}
static void putPx(int i, uint8_t r, uint8_t g, uint8_t b) {
  strip->setPixelColor(i, ditherCh(i, 0, r), ditherCh(i, 1, g), ditherCh(i, 2, b));
}

// "Tempo da animação": o slider de velocidade acelera/desacelera as simulações físicas
// (o limite evita saltos depois de um quadro atrasado, sem frear as fitas longas, que têm quadros mais espaçados)
static float simDt() {
  float d = gDt * (stepRate() / 30.0f);
  return d > 0.12f ? 0.12f : d;
}
static inline uint8_t clamp8(float v) { return v <= 0.0f ? 0 : (v >= 255.0f ? 255 : (uint8_t)v); }
static inline float   frand()         { return random(10000) / 10000.0f; }

// Sorteio rápido (xorshift32), só para o Fogo e o Meteoro, que sorteiam um número por LED a cada passo (dezenas de milhares por
// quadro numa fita longa). O random() do Arduino-ESP32 espera o gerador do hardware e faz uma divisão a cada chamada.
// NÃO use em nada do login: lá os números precisam ser imprevisíveis (esp_fill_random).
static uint32_t rndState = 2463534242UL;       // nunca pode ser zero; recebe um valor aleatório no setup()
static inline uint32_t rnd32() {
  rndState ^= rndState << 13;
  rndState ^= rndState >> 17;
  rndState ^= rndState << 5;
  return rndState;
}
static inline int rndN(int n) { return (int)(((uint64_t)rnd32() * (uint32_t)n) >> 32); }   // 0 a n-1

// Acumulador de cores (soma luz de várias partículas e distribui entre 2 LEDs vizinhos)
static float acc[MAX_LEDS][3];
static void accClear() { memset(acc, 0, (size_t)numLeds * sizeof(acc[0])); }
static void accAdd(float pos, float r, float g, float b, float a) {
  if (!(pos > -1.0f && pos < numLeds)) return;           // também descarta NaN
  int   i0 = (int)floorf(pos);
  float f  = pos - i0;
  if (i0 >= 0)            { float w = (1.0f - f) * a; acc[i0][0] += r * w; acc[i0][1] += g * w; acc[i0][2] += b * w; }
  if (i0 + 1 < numLeds)   { float w = f * a;          acc[i0+1][0] += r * w; acc[i0+1][1] += g * w; acc[i0+1][2] += b * w; }
}
static void accFlush() {
  for (int i = 0; i < numLeds; i++) putPx(i, clamp8(acc[i][0]), clamp8(acc[i][1]), clamp8(acc[i][2]));
}

// ---- Estado dos efeitos (zerado ao trocar de efeito ou de quantidade de LEDs, ver resetEffects) ----
static uint8_t heat[MAX_LEDS];                 // fogo
static uint8_t met[MAX_LEDS];                  // meteoro
static int     metPos = 0;
static float   sc[MAX_LEDS];                   // scanner (rastro)
static float   scPrev = 0;
struct Spark { float pos, vel, life; uint8_t r, g, b; bool on; };
static Spark   sparks[MAX_SPARKS];             // fogos de artifício
static bool    rkOn = false;
static float   rkPos = 0, rkVel = 0, rkWait = 0.3f, flashPos = 0, flashAmt = 0;
static float   sunT = 0;                       // nascer do sol (0..1)
static float   gfHue = 0;                      // VU por frequência
static float   polPos = 0;                     // giroflex: posição dentro do ciclo
struct Pulse { float r, amp; uint16_t hue; bool on; };
static Pulse   pulses[MAX_PULSES];             // ondas na batida
static uint16_t pulseHue = 0;
static uint8_t beatStr = 0;                    // preenchidos quando chega o áudio pelo Bluetooth
static bool    beatNew = false;

static void resetEffects() {
  phase = 0; twAcc = 0; twAccS = 0;            // sem isto o efeito novo começaria no meio (o Scanner acendia um trecho inteiro)
  ditherInit();                                // e a cor fixa não herda o arredondamento que o efeito anterior deixou em cada LED
  memset(heat, 0, sizeof(heat));  memset(met, 0, sizeof(met));   metPos = 0;
  memset(sc, 0, sizeof(sc));      scPrev = 0;
  memset(tw, 0, sizeof(tw));
  memset(sparks, 0, sizeof(sparks));
  rkOn = false; rkWait = 0.3f; flashAmt = 0;
  sunT = 0; gfHue = 0; polPos = 0;
  memset(pulses, 0, sizeof(pulses));
  beatNew = false;
}

// ---- Quantidade de LEDs ----
// O envio de cada LED leva ~30 µs: uma fita longa precisa de quadros mais espaçados (senão a CPU não respira).
static void ledsRecalc() {
  gLenScale = numLeds / 32.0f;
  uint32_t minUs  = (uint32_t)numLeds * 40UL + 3000UL;
  uint32_t baseUs = (uint32_t)FRAME_MS * 1000UL;
  gFrameUs = minUs > baseUs ? minUs : baseUs;
}
// ---- Memória disponível para a fita ----
static int ledsReducedFrom = 0;                  // > 0: no boot a quantidade salva não coube na memória e foi reduzida (valor pedido)
// Quantos LEDs cabem na memória AGORA. São duas alocações separadas: os pixels (3 bytes por LED) e o bloco de transmissão da
// biblioteca (96 bytes por LED, contínuo). Restrições: (1) o total, depois de deixar a folga LED_HEAP_RESERVE livre; (2) o bloco
// de transmissão cabe no maior bloco contínuo livre OU cabe num bloco que a biblioteca já tem reservado e vai reaproveitar.
// extraFree: memória que será liberada/reaproveitada (a da fita atual, ao ser destruída). reusableBlock: tamanho do bloco de
// transmissão que a biblioteca já mantém reservado.
static int ledsFitMem(size_t extraFree, size_t reusableBlock) {
  size_t freeH    = (size_t)ESP.getFreeHeap() + extraFree;
  size_t largest  = ESP.getMaxAllocHeap();
  if (freeH <= (size_t)LED_HEAP_RESERVE + LED_OVERHEAD_BYTES) return 0;
  int byTotal = (int)((freeH - LED_HEAP_RESERVE - LED_OVERHEAD_BYTES) / LED_BYTES_PER_LED);
  int byBlock = largest > LED_OVERHEAD_BYTES ? (int)((largest - LED_OVERHEAD_BYTES) / LED_BYTES_PER_LED) : 0;
  int byReuse = (int)(reusableBlock / LED_RMT_BYTES_PER_LED);
  if (byReuse > byBlock) byBlock = byReuse;
  return byTotal < byBlock ? byTotal : byBlock;
}
// Maior quantidade que dá para pedir agora (é o "máximo" que a página oferece). Nunca fica abaixo da quantidade em uso.
static int ledsFeasibleMax() {
  int n = ledsFitMem((size_t)numLeds * LED_BYTES_PER_LED, (size_t)numLeds * LED_RMT_BYTES_PER_LED);   // o que a fita atual libera ao ser destruída
  if (n > MAX_LEDS) n = MAX_LEDS;
  if (n < numLeds)  n = numLeds;
  return n;
}
// Cria a fita (supõe que não existe uma) com até "wanted" LEDs, conferindo a memória livre de verdade ANTES. Devolve a quantidade
// criada, que é menor que "wanted" se faltar memória. O 1º envio (que aloca o bloco da biblioteca) é feito logo em seguida.
// "reusable" = bytes que a biblioteca ainda mantém reservados e vai reaproveitar (versões antigas não os devolvem ao destruir a fita).
static int ledsBuild(int wanted, size_t reusable = 0) {
  int n = wanted;
  int fit = ledsFitMem(reusable, reusable);
  if (n > fit) n = fit;
  if (n < 1) n = 1;
  strip = new (std::nothrow) Adafruit_NeoPixel(n, ledPin, LED_TYPE);
  if (!strip) { delay(500); ESP.restart(); }     // nem o objeto coube (não deveria acontecer, há folga): reinicia
  strip->begin();
  strip->clear();
  strip->show();
  numLeds = n;
  ledsRecalc();
  resetEffects();
  forceRender = true;
  return n;
}
// Pedido de nova quantidade de LEDs com a fita ligada. Devolve true se a fita ficou com n LEDs. Se não houver memória, recusa e
// mantém a fita como estava. Primeiro manda um quadro APAGADO com o comprimento antigo (os LEDs que ficarem de fora do novo
// comprimento não receberiam mais dados e manteriam a última cor); depois destrói e recria a fita.
static bool ledsRequest(int n) {
  if (n < 1 || n > MAX_LEDS) return false;
  if (n == numLeds) return true;
  if (n > ledsFeasibleMax()) return false;       // recusa sem tocar na fita
  int old = numLeds;
  strip->clear();
  strip->show();
  uint32_t freeBefore = ESP.getFreeHeap();
  delete strip;                                  // libera os pixels e (nas versões novas da biblioteca) o bloco de transmissão
  strip = nullptr;
  // Versões antigas da biblioteca NÃO devolvem o bloco ao destruir a fita (ele fica reservado e é reaproveitado no próximo envio).
  // Se a memória livre não subiu o equivalente ao bloco, ele ainda está reservado: conta como reaproveitável (assim diminuir nunca é recusado).
  uint32_t freeAfter = ESP.getFreeHeap();
  size_t freed    = freeAfter > freeBefore ? (size_t)(freeAfter - freeBefore) : 0;
  size_t blockOld = (size_t)old * LED_RMT_BYTES_PER_LED;
  size_t reusable = (freed >= blockOld * 3 / 4) ? 0 : blockOld;
  int got = ledsBuild(n, reusable);              // confere a memória de novo, agora com a fita antiga já liberada
  if (got != n) {                                // a memória real não deu: volta ao tamanho antigo
    delete strip;
    strip = nullptr;
    ledsBuild(old, reusable);
  }
  ledsReducedFrom = 0;
  dirty = true;
  lastChange = millis();
  return got == n;
}

// ---- Fogo (estilo "Fire2012": esfria, sobe o calor, nascem faíscas na base) ----
static void heatColor(uint8_t t, uint8_t& r, uint8_t& g, uint8_t& b) {
  uint8_t t192  = (uint16_t)t * 191 / 255;
  uint8_t ramp  = (uint8_t)((t192 & 0x3F) << 2);
  if (t192 & 0x80)      { r = 255;  g = 255;  b = ramp; }
  else if (t192 & 0x40) { r = 255;  g = ramp; b = 0;    }
  else                  { r = ramp; g = 0;    b = 0;    }
}
static void fxFire(int steps) {                  // steps = passos "espaciais": o calor sobe 1 LED por passo
  steps *= 2;                                    // o fogo precisa de ~60 passos/s para parecer natural
  int cap = 8 + (int)(2.0f * gLenScale);
  if (steps > cap) steps = cap;
  int coolMax = (FIRE_COOLING * 10) / numLeds + 2;   // esfriamento por LED cai com o comprimento: a chama mantém a proporção
  int zone = (int)(7.0f * gLenScale + 0.5f);         // região onde nascem as faíscas, proporcional à fita
  if (zone < 3) zone = 3;
  if (zone > numLeds) zone = numLeds;
  for (int n = 0; n < steps; n++) {
    for (int i = 0; i < numLeds; i++) {
      int cool = rndN(coolMax);
      heat[i] = (heat[i] > cool) ? heat[i] - cool : 0;
    }
    for (int k = numLeds - 1; k >= 2; k--) heat[k] = (heat[k-1] + heat[k-2] + heat[k-2]) / 3;
    if (rndN(256) < FIRE_SPARKING) {
      int y = rndN(zone);
      int v = heat[y] + 160 + rndN(96);
      heat[y] = v > 255 ? 255 : v;
    }
  }
  for (int i = 0; i < numLeds; i++) {
    uint8_t r, g, b;
    heatColor(heat[i], r, g, b);
    putPx(i, r, g, b);
  }
}

// ---- Meteoro: ponto com cauda que se apaga de forma irregular ----
static void fxMeteor(int steps) {                // steps = passos "espaciais": o meteoro anda 1 LED por passo
  int keep = 256 - (int)((256 - 190) / gLenScale + 0.5f);   // cauda proporcional ao comprimento da fita
  if (keep < 120) keep = 120;
  if (keep > 254) keep = 254;
  int gap = 10 + (int)(10.0f * (gLenScale > 1.0f ? gLenScale : 1.0f));   // passos até a cauda sair da fita
  for (int n = 0; n < steps; n++) {
    for (int i = 0; i < numLeds; i++)
      if (rndN(10) > 3) met[i] = (uint8_t)((met[i] * keep) >> 8);
    if (metPos < numLeds) met[metPos] = 255;
    metPos++;
    if (metPos >= numLeds + gap) metPos = 0;
  }
  for (int i = 0; i < numLeds; i++) {
    float u = met[i] / 255.0f;
    u = u * u;                                   // gama
    putPx(i, (uint8_t)(st.r * u), (uint8_t)(st.g * u), (uint8_t)(st.b * u));
  }
}

// ---- Scanner (vai e vem com rastro) ----
static void fxScanner() {
  const int period = numLeds * 2;                // 2N passos: divide PHASE_WRAP sem dar salto (ver gLenScale)
  float p   = fmodf(phase * gLenScale, (float)period);
  float pos = (p < numLeds) ? p : (float)(period - 1) - p;
  float moved = fabsf(pos - scPrev);
  float decay = powf(0.72f, moved / gLenScale) * expf(-gDt * 1.0f);   // rastro proporcional ao comprimento
  for (int i = 0; i < numLeds; i++) sc[i] *= decay;
  float lo = fminf(scPrev, pos), hi = fmaxf(scPrev, pos);
  int   a  = (int)floorf(lo) - 1, bnd = (int)ceilf(hi) + 1;
  if (a < 0) a = 0;
  if (bnd > numLeds - 1) bnd = numLeds - 1;
  for (int j = a; j <= bnd; j++) {
    float dist = (j < lo) ? lo - j : ((j > hi) ? j - hi : 0.0f);
    float v = 1.0f - dist;
    if (v > sc[j]) sc[j] = v;
  }
  scPrev = pos;
  for (int i = 0; i < numLeds; i++) {
    float u = sc[i] * sc[i];
    putPx(i, (uint8_t)(st.r * u), (uint8_t)(st.g * u), (uint8_t)(st.b * u));
  }
}

// ---- Fogos de artifício 1D: foguete sobe, explode em faíscas coloridas ----
static void fireworkExplode(float pos) {
  uint32_t c = strip->ColorHSV((uint16_t)random(65536), 255, 255);
  uint8_t r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
  int n = (int)((14 + (int)random(7)) * fmaxf(1.0f, sqrtf(gLenScale)));   // mais faíscas em fita mais longa
  if (n > MAX_SPARKS) n = MAX_SPARKS;
  for (int k = 0; k < n; k++) {
    int slot = -1;
    for (int j = 0; j < MAX_SPARKS; j++) if (!sparks[j].on) { slot = j; break; }
    if (slot < 0) break;
    float v = (3.0f + frand() * 17.0f) * gLenScale;                       // velocidade em LEDs/s acompanha o comprimento
    sparks[slot].pos  = pos;
    sparks[slot].vel  = random(2) ? v : -v;
    sparks[slot].life = 0.7f + frand() * 0.3f;
    sparks[slot].r = r; sparks[slot].g = g; sparks[slot].b = b;
    sparks[slot].on = true;
  }
  flashPos = pos;
  flashAmt = 1.0f;
}
static void fxFireworks() {
  const float G = 45.0f * gLenScale;             // gravidade (LEDs/s²): o foguete leva o mesmo tempo para subir em qualquer fita
  const float w = fmaxf(1.0f, gLenScale);        // espaçamento do rastro do foguete e do clarão
  float dt = simDt();
  if (!rkOn) {
    rkWait -= dt;
    if (rkWait <= 0) {
      float apex = numLeds * (0.35f + 0.55f * frand());
      if (apex < 2.0f) apex = 2.0f;
      rkVel = sqrtf(2.0f * G * apex);
      rkPos = 0; rkOn = true;
    }
  } else {
    rkVel -= G * dt;
    rkPos += rkVel * dt;
    if (rkVel <= 0 || rkPos >= numLeds - 1) {
      fireworkExplode(rkPos);
      rkOn = false;
      rkWait = 0.4f + frand() * 1.0f;
    }
  }
  for (int j = 0; j < MAX_SPARKS; j++) {
    Spark& s = sparks[j];
    if (!s.on) continue;
    s.vel *= expf(-1.2f * dt);
    s.vel -= 6.0f * gLenScale * dt;
    s.pos += s.vel * dt;
    s.life -= dt * 0.9f;
    if (s.life <= 0 || s.pos < -1.0f || s.pos > numLeds) s.on = false;
  }
  flashAmt -= dt * 6.0f;
  if (flashAmt < 0) flashAmt = 0;

  accClear();
  if (rkOn) {
    accAdd(rkPos,            255, 190, 90, 1.00f);
    accAdd(rkPos - 1.0f * w, 255, 110, 30, 0.55f);
    accAdd(rkPos - 2.0f * w, 200,  60, 10, 0.30f);
    accAdd(rkPos - 3.0f * w, 120,  30,  0, 0.15f);
  }
  for (int j = 0; j < MAX_SPARKS; j++) {
    if (!sparks[j].on) continue;
    float l = sparks[j].life * sparks[j].life;
    accAdd(sparks[j].pos, sparks[j].r, sparks[j].g, sparks[j].b, l);
  }
  if (flashAmt > 0) {
    accAdd(flashPos,         255, 255, 255, flashAmt);
    accAdd(flashPos - 1.0f * w, 255, 255, 255, flashAmt * 0.5f);
    accAdd(flashPos + 1.0f * w, 255, 255, 255, flashAmt * 0.5f);
  }
  accFlush();
}

// ---- Nascer do sol: o slider de velocidade define a duração (60 min ... 1 min) ----
static float sunDurationSec() {
  return 3600.0f * powf(1.0f / 60.0f, (st.sp - 1) / 99.0f);
}
static void fxSunrise() {
  static const float   SG[5] = {0.00f, 0.20f, 0.45f, 0.75f, 1.00f};
  static const uint8_t SR[5] = {0,  50, 255, 255, 255};
  static const uint8_t SGr[5] = {0,   0,  40, 140, 210};
  static const uint8_t SB[5] = {0,   0,   0,  20, 120};
  sunT += gDt / sunDurationSec();
  if (sunT > 1.0f) sunT = 1.0f;
  for (int i = 0; i < numLeds; i++) {
    float x = (numLeds > 1) ? (float)i / (numLeds - 1) : 0.0f;
    float g = sunT * 1.6f - x * 0.6f;
    if (g < 0) g = 0;
    if (g > 1) g = 1;
    int k = 0;
    while (k < 3 && g > SG[k + 1]) k++;
    float t = (g - SG[k]) / (SG[k + 1] - SG[k]);
    putPx(i, (uint8_t)(SR[k]  + (SR[k+1]  - SR[k])  * t),
             (uint8_t)(SGr[k] + (SGr[k+1] - SGr[k]) * t),
             (uint8_t)(SB[k]  + (SB[k+1]  - SB[k])  * t));
  }
}

// ---- Efeitos com música ----
static void vuRgb(float pos, uint8_t& r, uint8_t& g, uint8_t& b) {   // verde (0) -> amarelo -> vermelho (1)
  uint32_t c = strip->ColorHSV((uint16_t)((1.0f - pos) * 21845.0f), 255, 255);
  r = (c >> 16) & 255; g = (c >> 8) & 255; b = c & 255;
}

// Barra que cresce do centro para as pontas, com marcador de pico
static void drawCenterBar(float reachFrac, float peakFrac, bool fixed, uint8_t fr, uint8_t fg, uint8_t fb) {
  const float halfLeds = numLeds / 2.0f;
  const float center   = (numLeds - 1) / 2.0f;
  const float den      = fmaxf(halfLeds - 1.0f, 1.0f);
  float reach = reachFrac * halfLeds;
  int   pk    = (int)(peakFrac * halfLeds);
  if (pk >= (int)halfLeds) pk = (int)halfLeds - 1;
  for (int i = 0; i < numLeds; i++) {
    float dd = fabsf(i - center) - 0.5f;
    if (dd < 0) dd = 0;
    uint8_t r, g, b;
    if (fixed) { r = fr; g = fg; b = fb; } else vuRgb(dd / den, r, g, b);
    float k = reach - dd;
    k = (k >= 1.0f) ? 1.0f : (k <= 0.0f ? 0.0f : k * k);
    putPx(i, (uint8_t)(r * k), (uint8_t)(g * k), (uint8_t)(b * k));
    if (peakFrac > 0.03f && pk > (int)reach && (int)(dd + 0.5f) == pk) {
      if (fixed) putPx(i, 255, 255, 255); else putPx(i, r, g, b);
    }
  }
}
static void fxVuCenter() { drawCenterBar(lvl / 255.0f, peak / 255.0f, false, 0, 0, 0); }

// VU do centro cuja cor segue a frequência dominante (graves = vermelho ... agudos = roxo)
static void fxGravfreq() {
  int bi = 0; float bm = 0;
  for (int b = 0; b < NUM_BANDS; b++) if (bandSm[b] > bm) { bm = bandSm[b]; bi = b; }
  if (lvl > 25.0f) {
    float target = bi * 3400.0f;
    gfHue += (target - gfHue) * (1.0f - expf(-gDt * 12.0f));
  }
  uint32_t c = strip->ColorHSV((uint16_t)gfHue, 255, 255);
  drawCenterBar(lvl / 255.0f, peak / 255.0f, true, (c >> 16) & 255, (c >> 8) & 255, c & 255);
}

// A cada batida nasce uma onda no centro que corre até as pontas, mudando de cor
static void fxBeatRipples() {
  const float half = (numLeds - 1) / 2.0f;
  const float w    = fmaxf(1.0f, gLenScale);     // largura da onda cresce com a fita
  float dt = simDt();
  if (beatNew) {
    beatNew = false;
    int slot = -1;
    for (int j = 0; j < MAX_PULSES; j++) if (!pulses[j].on) { slot = j; break; }
    if (slot < 0) slot = 0;
    pulses[slot].r   = 0;
    pulses[slot].amp = 0.55f + 0.45f * (beatStr / 255.0f);
    pulses[slot].hue = pulseHue;
    pulses[slot].on  = true;
    pulseHue += 9000;
  }
  accClear();
  for (int j = 0; j < MAX_PULSES; j++) {
    Pulse& p = pulses[j];
    if (!p.on) continue;
    p.r += 18.0f * gLenScale * dt;               // a onda leva o mesmo tempo para chegar às pontas em qualquer fita
    float fade = 1.0f - p.r / (half + 4.0f * w);
    if (fade <= 0.02f) { p.on = false; continue; }
    float a = p.amp * fade;
    uint32_t c = strip->ColorHSV(p.hue, 255, 255);
    float R = (c >> 16) & 255, G = (c >> 8) & 255, B = c & 255;
    // Perfil contínuo: frente nítida (1 LED) e cauda que cai suavemente. A largura acompanha o comprimento da fita,
    // então a onda continua uma faixa contínua mesmo quando anda vários LEDs por quadro (fita longa).
    // Calcula só a metade direita e espelha para a esquerda.
    const float span = 3.0f * 1.5f * w;
    int iA = (int)ceilf(half + p.r - span), iB = (int)floorf(half + p.r + 1.0f);
    int c0 = (int)ceilf(half);
    if (iA < c0) iA = c0;
    if (iB > numLeds - 1) iB = numLeds - 1;
    for (int i = iA; i <= iB; i++) {
      float delta = p.r - (i - half);            // > 0: atrás da frente da onda
      float k;
      if (delta < -1.0f) continue;
      else if (delta < 0.0f) k = 1.0f + delta;
      else { float u = 1.0f - delta / span; if (u <= 0.0f) continue; k = u * u; }
      float f = a * k;
      acc[i][0] += R * f; acc[i][1] += G * f; acc[i][2] += B * f;
      int mi = numLeds - 1 - i;
      if (mi != i) { acc[mi][0] += R * f; acc[mi][1] += G * f; acc[mi][2] += B * f; }
    }
  }
  float glow = (lvl / 255.0f) * (lvl / 255.0f) * 0.25f;     // brilho suave no centro, para nunca ficar "morto"
  uint32_t gc = strip->ColorHSV((uint16_t)(pulseHue - 9000), 255, 255);
  accAdd(half, (gc >> 16) & 255, (gc >> 8) & 255, gc & 255, glow * 2.0f);
  accFlush();
}

// Cor da fita inteira = mistura de graves (vermelho), médios (verde) e agudos (azul)
static void fxSoundColor() {
  float r = 0, g = 0, b = 0;
  for (int k = 0;  k <= 3;  k++) r += bandSm[k];
  for (int k = 5;  k <= 9;  k++) g += bandSm[k];
  for (int k = 11; k <= 15; k++) b += bandSm[k];
  r /= 4.0f * 255.0f;  g /= 5.0f * 255.0f;  b /= 5.0f * 255.0f;
  float m = fmaxf(r, fmaxf(g, b));
  uint8_t R = 0, G = 0, B = 0;
  if (m > 0.03f) {
    float rn = r / m, gn = g / m, bn = b / m;
    rn *= rn; gn *= gn; bn *= bn;                // realça a faixa dominante
    float v = m * m;                             // gama
    R = (uint8_t)(255.0f * rn * v); G = (uint8_t)(255.0f * gn * v); B = (uint8_t)(255.0f * bn * v);
  }
  for (int i = 0; i < numLeds; i++) putPx(i, R, G, B);
}

// ---- Giroflex da polícia (régua): a 1ª metade da fita pisca em vermelho e a 2ª em azul, alternadas ----
// Cada lado dá POLICE_FLASHES piscadas, depois é a vez do outro. Ignora a cor escolhida (é sempre vermelho e azul) e
// obedece ao brilho e à velocidade. Funciona com qualquer quantidade de LEDs:
//   - 1 LED: ele alterna entre vermelho e azul;
//   - 2 ou mais: o começo da fita é o lado vermelho e o fim é o azul; com quantidade ímpar, o LED do meio acompanha a
//     cor que estiver piscando, para a fita ficar simétrica.
// Tem contador próprio (polPos), que nunca avança mais de meia piscada por quadro: numa fita muito longa, com quadros
// espaçados, o ritmo fica mais lento em vez de perder piscadas.
#ifndef POLICE_CYCLE
#define POLICE_CYCLE    50.0f    // passos por ciclo completo (vermelho + azul): menor = mais rápido
#endif
#ifndef POLICE_FLASHES
#define POLICE_FLASHES  3        // piscadas de cada lado, por ciclo
#endif
static_assert(POLICE_CYCLE >= 10, "POLICE_CYCLE deve ser 10 ou mais.");
static_assert(POLICE_FLASHES >= 1 && POLICE_FLASHES <= 8, "POLICE_FLASHES deve ficar entre 1 e 8.");
static void fxPolice() {
  const float half  = POLICE_CYCLE / 2.0f;
  const float flash = half / POLICE_FLASHES;                    // uma piscada + a pausa depois dela
  float adv = stepRate() * gDt;
  if (adv > flash * 0.49f) adv = flash * 0.49f;
  polPos = fmodf(polPos + adv, POLICE_CYCLE);
  bool red = polPos < half;                                     // de quem é a vez
  bool on  = fmodf(red ? polPos : polPos - half, flash) < flash * 0.5f;
  int  side = numLeds / 2;                                      // LEDs de cada lado (0 com 1 LED)
  int  from = red ? 0 : side;                                   // o LED do meio (quantidade ímpar) entra nos dois lados
  int  to   = red ? numLeds - side : numLeds;
  for (int i = 0; i < numLeds; i++) {
    bool lit = on && i >= from && i < to;
    putPx(i, (lit && red) ? 255 : 0, 0, (lit && !red) ? 255 : 0);
  }
}
// ===== FX_MODULE_END =====

void renderEffect(int whole, int wholeS) {     // whole = passos de tempo; wholeS = passos "espaciais" (escalados pelo comprimento)
  gScale16 = briScale16();
  auto put = [&](int i, uint8_t r, uint8_t g, uint8_t b) { putPx(i, r, g, b); };

  switch (st.mode) {
    case 0: {  // Cor sólida
      for (int i = 0; i < numLeds; i++) put(i, st.r, st.g, st.b);
      break;
    }
    case 1: {  // Arco-íris (as cores se distribuem por todo o comprimento; RAINBOW_REVERSE escolhe o movimento e RAINBOW_REVERSE_COLORS a ordem das cores)
      uint16_t base = (uint16_t)((uint32_t)(phase * 512.0f));
#if RAINBOW_REVERSE
      base = (uint16_t)(-(int32_t)base);               // tempo com o sinal trocado: as cores andam para o FIM da fita
#endif
      for (int i = 0; i < numLeds; i++) {
        uint16_t hue = base + (uint16_t)((uint32_t)i * 65536UL / (uint32_t)numLeds);
#if RAINBOW_REVERSE_COLORS
        hue = (uint16_t)(-(int32_t)hue);               // ordem das cores invertida; o sentido do movimento continua o de RAINBOW_REVERSE
#endif
        uint32_t c = strip->ColorHSV(hue, 255, 255);
        put(i, (c >> 16) & 255, (c >> 8) & 255, c & 255);
      }
      break;
    }
    case 2: {  // Respirar
      float t = fmodf(phase, 100.0f);
      float v = (t < 50.0f ? t : 100.0f - t) * 2.0f;   // 0..100..0
      float k = v / 100.0f;
      k = k * k;                                        // gama: respiração mais natural
      for (int i = 0; i < numLeds; i++)
        put(i, (uint8_t)(st.r * k), (uint8_t)(st.g * k), (uint8_t)(st.b * k));
      break;
    }
    case 3: {  // Perseguir (cometa com movimento suave; cauda e velocidade proporcionais ao comprimento)
      float tail = numLeds / 4.0f;
      if (tail < 3.0f) tail = 3.0f;
      if (tail > 40.0f) tail = 40.0f;
      float head = fmodf(phase * gLenScale, (float)numLeds);
      for (int i = 0; i < numLeds; i++) {
        float d = head - i;
        if (d < 0) d += numLeds;
        if (d < tail) {
          float k = 1.0f - d / tail;
          k = k * k;                                  // cauda com queda natural
          put(i, (uint8_t)(st.r * k), (uint8_t)(st.g * k), (uint8_t)(st.b * k));
        } else {
          put(i, 0, 0, 0);
        }
      }
      break;
    }
    case 4: {  // Cintilar (a quantidade de pontos acesos acompanha o comprimento)
      for (int n = 0; n < whole; n++) {
        for (int i = 0; i < numLeds; i++) tw[i] = (tw[i] * 215) >> 8;
        int spawns = numLeds / 71;                                    // 0,45 faíscas por passo a cada 32 LEDs
        if ((int)random(100) < (numLeds % 71) * 100 / 71) spawns++;
        for (int k = 0; k < spawns; k++) tw[random(numLeds)] = 255;
      }
      for (int i = 0; i < numLeds; i++) {
        float u = tw[i] / 255.0f;
        u = u * u;                                      // gama: o brilho some de forma suave
        put(i, (uint8_t)(st.r * u), (uint8_t)(st.g * u), (uint8_t)(st.b * u));
      }
      break;
    }
    case 5: {  // Varredura (preenche e apaga; leva o mesmo tempo em qualquer comprimento)
      int pos = (int)(phase * gLenScale) % (numLeds * 2);
      for (int i = 0; i < numLeds; i++) {
        bool lit;
        if (pos < numLeds) lit = (i <= pos);
        else               lit = (i > pos - numLeds);
        if (lit) put(i, st.r, st.g, st.b);
        else     put(i, 0, 0, 0);
      }
      break;
    }
    case 6:  fxFire(wholeS);     break;   // Fogo
    case 7:  fxMeteor(wholeS);   break;   // Meteoro
    case 8:  fxScanner();        break;   // Scanner
    case 9:  fxFireworks();      break;   // Fogos de artifício
    case 10: fxSunrise();        break;   // Nascer do sol
    case 11: fxPolice();         break;   // Giroflex da polícia
    case 12: {  // VU (barra) verde -> amarelo -> vermelho, com marcador de pico
      const float vuDen = numLeds > 1 ? (float)(numLeds - 1) : 1.0f;
      auto vuColor = [&](int i) -> uint32_t {
        float pos = (float)i / vuDen;
        return strip->ColorHSV((uint16_t)((1.0f - pos) * 21845.0f), 255, 255);
      };
      float n = lvl / 255.0f * numLeds;
      int full = (int)n;
      float frac = n - full;
      for (int i = 0; i < numLeds; i++) {
        uint32_t c = vuColor(i);
        float k = (i < full) ? 1.0f : (i == full ? frac * frac : 0.0f);
        put(i, (uint8_t)(((c >> 16) & 255) * k), (uint8_t)(((c >> 8) & 255) * k), (uint8_t)((c & 255) * k));
      }
      int pk = (int)(peak / 255.0f * numLeds);
      if (pk >= numLeds) pk = numLeds - 1;
      if (peak > 8 && pk > full) {
        uint32_t c = vuColor(pk);
        put(pk, (c >> 16) & 255, (c >> 8) & 255, c & 255);
      }
      break;
    }
    case 13: {  // Espectro espelhado (graves no centro, agudos nas pontas)
      const float half = (numLeds - 1) / 2.0f;
      for (int i = 0; i < numLeds; i++) {
        float d = (half > 0.0f) ? fabsf(i - half) / half : 0.0f;
        int b = (int)(d * NUM_BANDS);
        if (b >= NUM_BANDS) b = NUM_BANDS - 1;
        float v = bandSm[b] / 255.0f;
        uint32_t c = strip->ColorHSV((uint16_t)(b * 3400), 255, (uint8_t)(v * 255.0f));
        put(i, (c >> 16) & 255, (c >> 8) & 255, c & 255);
      }
      break;
    }
    case 14: {  // Pulso: brilho acompanha os graves, na cor escolhida
      float bass = (bandSm[0] + bandSm[1] + bandSm[2]) / (3.0f * 255.0f);
      float v = powf(bass, 1.6f);
      for (int i = 0; i < numLeds; i++)
        put(i, (uint8_t)(st.r * v), (uint8_t)(st.g * v), (uint8_t)(st.b * v));
      break;
    }
    case 15: fxVuCenter();       break;   // VU do centro
    case 16: fxGravfreq();       break;   // VU por frequência
    case 17: fxBeatRipples();    break;   // Ondas na batida
    case 18: fxSoundColor();     break;   // Cor pelo som
  }
  strip->show();
}

// ---------------------------- Persistência ----------------------------
void loadState() {
  prefs.begin("ledctl", false);   // false: cria o espaço na 1ª execução (sem erro NOT_FOUND)
  st.on   = prefs.getBool("on", st.on);
  st.r    = prefs.getUChar("r", st.r);
  st.g    = prefs.getUChar("g", st.g);
  st.b    = prefs.getUChar("b", st.b);
  st.br   = prefs.getUChar("br", st.br);
  st.mode = prefs.getUChar("mode", st.mode);
  st.sp   = prefs.getUChar("sp", st.sp);
  int n   = (int)prefs.getUShort("n", DEFAULT_LEDS);          // quantidade de LEDs escolhida na página
  int pin = (int)prefs.getUChar("pin", (uint8_t)LED_PIN);     // pino de dados escolhido na página
  int fxv = (int)prefs.getUChar("fxv", 1);                    // numeração usada quando o efeito foi salvo (sem a chave: a antiga)
  prefs.end();
  if (n < 1 || n > MAX_LEDS) n = DEFAULT_LEDS;
  ledPin = ledPinAllowed(pin) ? pin : LED_PIN;                // valor salvo inválido: volta ao padrão do código
  numLeds = n;                                                // a fita é criada no setup() com esta quantidade
  ledsRecalc();
  if (fxv < 2 && st.mode >= 11) st.mode = 0;      // na numeração antiga o 11 era o VU: não pode virar Giroflex sem ninguém pedir
  if (st.mode >= FIRST_AUDIO_MODE) st.mode = 0;   // modos de áudio dependem da página aberta
  if (st.sp < 1) st.sp = 1;
  if (st.sp > 100) st.sp = 100;
}

void saveState() {
  prefs.begin("ledctl", false);
  prefs.putBool("on", st.on);
  prefs.putUChar("r", st.r);
  prefs.putUChar("g", st.g);
  prefs.putUChar("b", st.b);
  prefs.putUChar("br", st.br);
  prefs.putUChar("mode", st.mode);
  prefs.putUChar("fxv", FX_NUMBERING);
  prefs.putUChar("sp", st.sp);
  prefs.putUShort("n", (uint16_t)numLeds);
  prefs.putUChar("pin", (uint8_t)ledPin);
  prefs.end();
}

// ---------------------------- Comunicação ----------------------------
String stateJson() {
  String j = "{\"t\":\"state\",";
  j += "\"on\":"   + String(st.on ? 1 : 0) + ",";
  j += "\"r\":"    + String(st.r) + ",";
  j += "\"g\":"    + String(st.g) + ",";
  j += "\"b\":"    + String(st.b) + ",";
  j += "\"br\":"   + String(st.br) + ",";
  j += "\"mode\":" + String(st.mode) + ",\"modes\":" + String((int)NUM_MODES) + ",";   // modes: a página avisa se a lista dela for outra
  j += "\"n\":" + String(numLeds) + ",\"nmax\":" + String(ledsFeasibleMax()) + ",";
  if (ledsReducedFrom > 0) j += "\"nred\":" + String(ledsReducedFrom) + ",";
  j += "\"pin\":" + String(ledPin) + ",\"pins\":[";
  { bool firstPin = true; for (int p = 0; p <= 21; p++) if (ledPinAllowed(p)) { if (!firstPin) j += ","; j += String(p); firstPin = false; } }
  j += "],\"pled\":" + String((int)ONBOARD_LED_PIN) + ",";
  j += "\"sp\":"   + String(st.sp) + "}";
  return j;
}

void applyKV(const String& k, int v) {
  if      (k == "on")   st.on   = (v != 0);
  else if (k == "r")    st.r    = constrain(v, 0, 255);
  else if (k == "g")    st.g    = constrain(v, 0, 255);
  else if (k == "b")    st.b    = constrain(v, 0, 255);
  else if (k == "br")   st.br   = constrain(v, 0, 100);
  else if (k == "sp")   st.sp   = constrain(v, 1, 100);
  else if (k == "n")    { if (v >= 1 && v <= MAX_LEDS) ledsRequest(v); }      // quantidade de LEDs (inválido ou sem memória: ignorado; o comando "leds" é o que responde se foi aceito)
  else if (k == "pin")  {                                                   // pino de dados da fita: grava e REINICIA (a biblioteca liga o pino ao hardware no boot)
    if (ledPinAllowed(v) && v != ledPin) {
      ledPin = v;
      saveState();
      pinRestart   = true;
      pinRestartAt = millis() + 1000;                                       // 1 s: dá tempo de a resposta chegar à página
    }
  }
  else if (k == "mode") { if (v >= 0 && v < NUM_MODES) st.mode = v; }
}

// true se o texto é um inteiro de até 5 dígitos, com "-" opcional na frente (vazio, letras, decimais e números enormes são recusados)
static bool intText(const String& t) {
  int n = (int)t.length(), i = 0;
  if (n > 0 && t[0] == '-') i = 1;
  if (n - i < 1 || n - i > 5) return false;
  for (; i < n; i++) if (t[i] < '0' || t[i] > '9') return false;
  return true;
}

// Aplica o texto do comando "set", no formato "chave=valor&chave=valor" (só o que mudou)
void applyCommand(const String& s) {
  uint8_t prevMode = st.mode;
  bool    prevOn   = st.on;
  int start = 0;
  while (start < (int)s.length()) {
    int amp = s.indexOf('&', start);
    if (amp < 0) amp = s.length();
    String kv = s.substring(start, amp);
    int eq = kv.indexOf('=');
    if (eq > 0) {
      String key = kv.substring(0, eq), val = kv.substring(eq + 1);
      if (intText(val)) applyKV(key, val.toInt());   // texto que não é número ("abc", vazio) NÃO pode virar 0 (0 é um pino válido!)
    }
    start = amp + 1;
  }
  if (st.mode != prevMode || (!prevOn && st.on)) resetEffects();   // efeito novo começa do zero
  forceRender = true;
  dirty = true;
  lastChange = millis();
}

// ===== BLE_MODULE_BEGIN =====
// ---------------------------- Bluetooth LE (GATT) ----------------------------
// Um serviço com quatro características (a OTA só existe com OTA_ENABLED 1). Os UUIDs precisam ser iguais aos da página:
//   CMD    página -> placa   texto "verbo chave=valor&chave=valor"  (escrita com resposta)
//   EVT    placa  -> página  JSON terminado em '\n', dividido em pedaços do tamanho do MTU (notificação)
//   AUDIO  página -> placa   18 bytes: nível, 16 bandas, força da batida (escrita sem resposta)
//   OTA    página -> placa   4 bytes de posição (little-endian) + dados do firmware (escrita sem resposta)
#define UUID_SERVICE "6f1d0000-8a4b-4c6e-9f3a-2b7c5d1e90a4"
#define UUID_CMD     "6f1d0001-8a4b-4c6e-9f3a-2b7c5d1e90a4"
#define UUID_EVT     "6f1d0002-8a4b-4c6e-9f3a-2b7c5d1e90a4"
#define UUID_AUDIO   "6f1d0003-8a4b-4c6e-9f3a-2b7c5d1e90a4"
#define UUID_OTA     "6f1d0004-8a4b-4c6e-9f3a-2b7c5d1e90a4"
#define CMD_MAX_LEN  512
#define PROTOCOL_VERSION 1

static NimBLEServer*         bleServer = nullptr;
static NimBLECharacteristic* chEvt = nullptr;
static String                bleName = BLE_NAME;

// Os avisos do NimBLE chegam em OUTRA tarefa. Para nada mexer na fita ao mesmo tempo que o loop(),
// conexões e comandos vão para uma fila e são tratados só no loop().
enum { LEDQ_CONNECT = 0, LEDQ_DISCONNECT = 1, LEDQ_COMMAND = 2 };
struct BleEvent { uint8_t type; uint16_t handle; char* data; };
static QueueHandle_t bleQueue = nullptr;

static BleClient* clientByHandle(uint16_t h) {
  for (int i = 0; i < BLE_MAX_CLIENTS; i++) if (clients[i].used && clients[i].handle == h) return &clients[i];
  return nullptr;
}

// Envia uma mensagem JSON a um aparelho, em pedaços que cabem no MTU da conexão
static void bleSend(uint16_t handle, const String& json) {
  if (!chEvt) return;
  String msg = "\n" + json + "\n";                // o '\n' do começo isola restos de uma mensagem perdida
  int mtu = bleServer->getPeerMTU(handle);
  size_t chunk = mtu > 23 ? (size_t)(mtu - 3) : 20;
  if (chunk > 512) chunk = 512;                   // tamanho máximo de um valor no Bluetooth LE
  const uint8_t* p = (const uint8_t*)msg.c_str();
  size_t left = msg.length();
  while (left > 0) {
    size_t n = left < chunk ? left : chunk;
    int tries = 0;
    while (!chEvt->notify(p, n, handle)) {        // fila do rádio cheia: espera um pouco
      ble_gap_conn_desc d;
      if (++tries > 40 || ble_gap_conn_find(handle, &d) != 0) return;   // demorou demais ou o aparelho já saiu: desiste
      delay(5);
    }
    p += n;
    left -= n;
  }
}
static void sendClient(BleClient& c, const String& json) { bleSend(c.handle, json); }

static String argGet(const String& args, const char* key) {
  int start = 0;
  size_t kl = strlen(key);
  while (start < (int)args.length()) {
    int amp = args.indexOf('&', start);
    if (amp < 0) amp = args.length();
    if (amp - start > (int)kl && args.startsWith(key, start) && args[start + kl] == '=') return args.substring(start + kl + 1, amp);
    start = amp + 1;
  }
  return String();
}

static String textToHex(const String& s) {
  static const char* H = "0123456789abcdef";
  String o;
  o.reserve(s.length() * 2);
  for (size_t i = 0; i < s.length(); i++) { uint8_t b = (uint8_t)s[i]; o += H[b >> 4]; o += H[b & 15]; }
  return o;
}

// ----- Anúncio (o que aparece na lista do navegador) -----
static bool advActive() {
#if CONFIG_BT_NIMBLE_EXT_ADV
  return ble_gap_ext_adv_active(0);
#else
  return ble_gap_adv_active();
#endif
}
static void advStart() {
#if CONFIG_BT_NIMBLE_EXT_ADV
  NimBLEDevice::getAdvertising()->start(0);
#else
  NimBLEDevice::getAdvertising()->start();
#endif
}
// Monta o anúncio: o UUID do serviço vai no pacote principal e o nome na resposta de varredura (cada um tem 31 bytes).
// O Arduino-ESP32 4.x vem com "extended advertising" ligado, que usa outra interface; aqui o anúncio continua
// no formato clássico (legacy), que todo celular enxerga.
static void advSetup() {
#if CONFIG_BT_NIMBLE_EXT_ADV
  NimBLEExtAdvertisement adv, scan;
  adv.setLegacyAdvertising(true);
  adv.setConnectable(true);
  adv.setScannable(true);
  adv.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  adv.addServiceUUID(UUID_SERVICE);
  scan.setLegacyAdvertising(true);
  scan.setName(bleName.c_str());
  NimBLEExtAdvertising* a = NimBLEDevice::getAdvertising();
  a->stop();
  a->setInstanceData(0, adv);
  a->setScanResponseData(0, scan);
#else
  NimBLEAdvertisementData adv, scan;
  adv.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  adv.addServiceUUID(NimBLEUUID(UUID_SERVICE));
  scan.setName(bleName.c_str());
  NimBLEAdvertising* a = NimBLEDevice::getAdvertising();
  a->stop();
  a->enableScanResponse(true);
  a->setAdvertisementData(adv);
  a->setScanResponseData(scan);
#endif
  advStart();
}

static bool validDeviceName(const String& s) {
  if (s.length() < 1 || s.length() > 20) return false;
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = (uint8_t)s[i];
    if (c < 32 || c == 127) return false;
  }
  return true;
}
static void nameLoad() {
  blePrefs.begin("ledble", false);
  String n = blePrefs.getString("name", BLE_NAME);
  blePrefs.end();
  bleName = validDeviceName(n) ? n : String(BLE_NAME);
}
// Nome em hexadecimal (UTF-8), para acentos e símbolos chegarem exatos
static bool nameSet(const String& hex) {
  if (hex.length() < 2 || hex.length() > 40 || (hex.length() & 1)) return false;
  uint8_t raw[20];
  if (!fromHex(hex.c_str(), raw, hex.length() / 2)) return false;
  String n;
  for (size_t i = 0; i < hex.length() / 2; i++) { if (!raw[i]) return false; n += (char)raw[i]; }
  if (!validDeviceName(n)) return false;
  bleName = n;
  blePrefs.begin("ledble", false);
  blePrefs.putString("name", bleName);
  blePrefs.end();
  NimBLEDevice::setDeviceName(bleName.c_str());
  advSetup();
  return true;
}

static String statusJson(BleClient& c) {
  int8_t rssi = 0;
  if (ble_gap_conn_rssi(c.handle, &rssi) != 0) rssi = 0;
  String j = "{\"t\":\"status\",";
  j += "\"h\":\"" + textToHex(bleName) + "\",";
  j += "\"rssi\":" + String((int)rssi) + ",";
  j += "\"mtu\":" + String((int)bleServer->getPeerMTU(c.handle)) + ",";
  j += "\"n\":" + String((int)bleServer->getConnectedCount()) + ",";
  j += "\"dbm\":" + String(tpDbm) + ",";
  j += "\"txtrial\":" + String(tpSecondsLeft()) + ",";
  j += "\"txauto\":" + String(tpAuto ? 1 : 0) + ",";
  j += "\"ota\":" + String((int)OTA_ENABLED) + ",";
  j += "\"fw\":\"" FW_VERSION "\",";
  j += "\"debug\":" + String((int)DEBUG_TELEMETRY) + "}";
  return j;
}

// ---------------------------- Atualização do firmware pelo Bluetooth (OTA) ----------------------------
// 1) A página pede: "ota size=&sha=&r=", com r = HMAC(SHA256(OTA_PASS), "ota|nonce|size|sha"). A senha não trafega.
// 2) A página envia o arquivo em pacotes (posição + dados), sem passar de OTA_WINDOW bytes além do confirmado.
//    Pacote perdido: a placa pede para voltar à posição que falta ("resend").
// 3) No fim a placa confere o SHA-256 do arquivo inteiro e só então troca o programa e reinicia.
// Se algo falhar, o programa atual continua como estava.
volatile bool otaActive = false;             // true enquanto recebe uma atualização
#if OTA_ENABLED
#define OTA_WINDOW      8192
#define OTA_ACK_EVERY   4096
#define OTA_TIMEOUT_MS  20000UL
#define OTA_HDR_LEN     36                   // bytes iniciais conferidos antes de aceitar o arquivo
#ifdef CONFIG_IDF_FIRMWARE_CHIP_ID
  #define OTA_CHIP_ID   CONFIG_IDF_FIRMWARE_CHIP_ID
#else
  #define OTA_CHIP_ID   5                    // ESP32-C3
#endif

static StreamBufferHandle_t otaStream = nullptr;
static volatile uint16_t otaHandle = 0;
static volatile uint32_t otaSize = 0, otaReceived = 0, otaLastData = 0;
static volatile bool     otaGap = false;
static uint32_t otaWritten = 0, otaAcked = 0, otaLastResend = 0;
static int      otaLastLit = -1;
static char     otaSha[65];
static Sha256   otaHash;
static uint8_t  otaHdr[OTA_HDR_LEN];

static void otaBar(uint8_t r, uint8_t g, uint8_t b, int lit) {
  for (int i = 0; i < numLeds; i++) strip->setPixelColor(i, i < lit ? strip->Color(r, g, b) : 0);
  strip->show();
}

static void otaEnd(const char* err) {          // err == nullptr: cancelado sem aviso à página
  otaActive = false;
  Update.abort();
  BleClient* c = clientByHandle(otaHandle);
  if (c && err) sendClient(*c, String("{\"t\":\"ota\",\"st\":\"err\",\"err\":\"") + err + "\"}");
  otaBar(60, 0, 0, numLeds);
  delay(1500);
  forceRender = true;
  wasOff = false;
}

static void otaBegin(BleClient& c, const String& args) {
  uint32_t wait = 0;
  auto fail = [&](const char* e) { sendClient(c, String("{\"t\":\"ota\",\"st\":\"err\",\"err\":\"") + e + "\",\"wait\":" + String(wait) + "}"); };
  if (otaActive) { fail("busy"); return; }
  if (isLocked(wait)) { fail("locked"); return; }
  char n[33];
  if (!nonceTake(c, n)) { fail("nonce"); return; }
  String size = argGet(args, "size"), sha = argGet(args, "sha"), r = argGet(args, "r");
  uint8_t key[32];
  sha256((const uint8_t*)OTA_PASS, strlen(OTA_PASS), key);
  if (!checkMac(key, String("ota|") + n + "|" + size + "|" + sha, r)) { registerFail(); isLocked(wait); fail("creds"); return; }
  uint8_t tmp[32];
  long sz = size.toInt();
  if (sz < 1024 || sha.length() != 64 || !fromHex(sha.c_str(), tmp, 32)) { fail("params"); return; }
  if (!otaStream) otaStream = xStreamBufferCreate(OTA_WINDOW + 512, 1);
  if (!otaStream) { fail("mem"); return; }
  xStreamBufferReset(otaStream);
  if (!Update.begin((size_t)sz)) { fail("space"); return; }
  otaHandle = c.handle;
  otaSize = (uint32_t)sz;
  otaReceived = 0;
  otaWritten = otaAcked = 0;
  otaGap = false;
  otaLastLit = -1;
  otaLastData = millis();
  strncpy(otaSha, sha.c_str(), 64); otaSha[64] = 0;
  sha256Init(otaHash);
  otaActive = true;
  otaBar(0, 0, 0, 0);
  int mtu = bleServer->getPeerMTU(c.handle);
  int chunk = (mtu > 23 ? mtu - 3 : 20) - 4;           // 4 bytes são a posição
  if (chunk > 500) chunk = 500;
  sendClient(c, "{\"t\":\"ota\",\"st\":\"ready\",\"chunk\":" + String(chunk) + ",\"win\":" + String(OTA_WINDOW) + "}");
  DBG_PRINTLN("OTA: atualizando...");
}

// Chamada na tarefa do Bluetooth: só guarda os bytes; quem grava na flash é o loop()
static void otaPacket(uint16_t handle, const uint8_t* d, size_t len) {
  if (!otaActive || handle != otaHandle || len < 5) return;
  uint32_t off = (uint32_t)d[0] | ((uint32_t)d[1] << 8) | ((uint32_t)d[2] << 16) | ((uint32_t)d[3] << 24);
  size_t n = len - 4;
  if (off < otaReceived) return;                       // repetido: ignora
  if (off > otaReceived || off + n > otaSize || xStreamBufferSpacesAvailable(otaStream) < n) { otaGap = true; return; }
  xStreamBufferSend(otaStream, d + 4, n, 0);
  otaReceived = off + n;
  otaLastData = millis();
}

static void otaResend() {
  BleClient* c = clientByHandle(otaHandle);
  if (c) sendClient(*c, "{\"t\":\"ota\",\"st\":\"resend\",\"n\":" + String((uint32_t)otaReceived) + "}");
  otaLastResend = millis();
}

// Arquivo certo? Imagem de aplicativo (0xE9) para este chip e com o descritor de aplicativo do ESP-IDF.
// Recusa bootloader, tabela de partições, arquivo "merged" e binários de outros chips.
static bool otaHeaderOk() {
  uint16_t chip = (uint16_t)otaHdr[12] | ((uint16_t)otaHdr[13] << 8);
  return otaHdr[0] == 0xE9 && chip == OTA_CHIP_ID &&
         otaHdr[32] == 0x32 && otaHdr[33] == 0x54 && otaHdr[34] == 0xCD && otaHdr[35] == 0xAB;
}

static void otaTick() {
  if (!otaActive) return;
  static uint8_t buf[1024];
  size_t n = xStreamBufferReceive(otaStream, buf, sizeof buf, 0);
  if (n > 0) {
    for (size_t i = 0; i < n && otaWritten + i < OTA_HDR_LEN; i++) otaHdr[otaWritten + i] = buf[i];
    if (otaWritten < OTA_HDR_LEN && otaWritten + n >= OTA_HDR_LEN && !otaHeaderOk()) { otaEnd("file"); return; }
    if (Update.write(buf, n) != n) { otaEnd("write"); return; }
    sha256Update(otaHash, buf, n);
    otaWritten += n;
    int lit = (int)((uint64_t)otaWritten * numLeds / otaSize);
    if (lit != otaLastLit) { otaLastLit = lit; otaBar(0, 0, 60, lit); }     // barra azul de progresso
    BleClient* c = clientByHandle(otaHandle);
    if (c && (otaWritten - otaAcked >= OTA_ACK_EVERY || otaWritten >= otaSize)) {
      otaAcked = otaWritten;
      sendClient(*c, "{\"t\":\"ota\",\"st\":\"ack\",\"n\":" + String(otaWritten) + "}");
    }
  }
  if (otaWritten >= otaSize) {
    uint8_t h[32];
    char hex[65];
    sha256Final(otaHash, h);
    toHex(h, 32, hex);
    if (!constEq(hex, otaSha)) { otaEnd("sha"); return; }
    if (!Update.end(true)) { otaEnd("end"); return; }
    BleClient* c = clientByHandle(otaHandle);
    if (c) sendClient(*c, "{\"t\":\"ota\",\"st\":\"done\"}");
    otaBar(0, 60, 0, numLeds);
    saveState();
    DBG_PRINTLN("OTA: concluido, reiniciando.");
    delay(1000);
    ESP.restart();
  }
  if (otaGap && millis() - otaLastResend > 200) { otaGap = false; otaResend(); }
  uint32_t last = otaLastData;                         // lido ANTES de millis(): se um pacote chegasse entre os dois, a conta
  if (millis() - last > OTA_TIMEOUT_MS) otaEnd("timeout");   // ficaria negativa e a atualização seria cancelada sem motivo
}
#endif
// ===== OTA_MODULE_END =====

// ---------------------------- Comandos ----------------------------
static void broadcastState(const BleClient* except) {
  String j = stateJson();
  for (int i = 0; i < BLE_MAX_CLIENTS; i++)
    if (clients[i].used && clients[i].authed && &clients[i] != except) sendClient(clients[i], j);
}

#if BUTTON_ENABLED
// Aperto do botão físico: liga/desliga a fita, grava o estado e avisa as páginas abertas
static void buttonToggle() {
  bool wasOn = st.on;
  st.on = !st.on;
  if (!wasOn && st.on) resetEffects();        // ao ligar, o efeito recomeça do início (ex.: nascer do sol)
  forceRender = true;
  dirty = true;                               // o liga/desliga também fica salvo na memória
  lastChange = millis();
  broadcastState(nullptr);                    // todos os aparelhos conectados atualizam o botão
  DBG_PRINTLN(st.on ? "Botao: fita LIGADA" : "Botao: fita DESLIGADA");
}
#endif

#if DEBUG_TELEMETRY
// Recursos da placa (memória, programa, CPU) para o cartão "Recursos da placa" da página
static String infoJson() {
  float tc = temperatureRead();                                              // sensor interno do chip (aproximado)
  if (isnan(tc)) tc = 0;
  String j = "{\"t\":\"info\",";
  j += "\"heap\":"        + String((unsigned long)ESP.getFreeHeap())        + ",";
  j += "\"heapMin\":"     + String((unsigned long)ESP.getMinFreeHeap())     + ",";
  j += "\"heapSize\":"    + String((unsigned long)ESP.getHeapSize())        + ",";
  j += "\"heapMax\":"     + String((unsigned long)ESP.getMaxAllocHeap())    + ",";
  j += "\"flash\":"       + String((unsigned long)ESP.getFlashChipSize())   + ",";
  j += "\"sketch\":"      + String((unsigned long)ESP.getSketchSize())      + ",";
  j += "\"sketchSpace\":" + String((unsigned long)ESP.getFreeSketchSpace()) + ",";
  j += "\"cpu\":"         + String((unsigned long)ESP.getCpuFreqMHz())      + ",";
  j += "\"frameUs\":"     + String((unsigned long)frameCostUs)              + ",";
  j += "\"frameMs\":"     + String((unsigned long)FRAME_MS)                 + ",";
  j += "\"up\":"          + String((unsigned long)(millis() / 1000UL))      + ",";
  j += "\"rr\":"          + String((int)esp_reset_reason())                 + ",";
  j += "\"temp\":"        + String(tc, 1)                                   + "}";
  return j;
}
#endif

static void handleCommand(BleClient& c, const String& line) {
  int sp = line.indexOf(' ');
  String verb = sp < 0 ? line : line.substring(0, sp);
  String args = sp < 0 ? String() : line.substring(sp + 1);
  uint32_t wait = 0;

  // ----- Antes do login: só o desafio e a resposta -----
  if (verb == "nonce") {
    if (isLocked(wait)) { sendClient(c, "{\"t\":\"locked\",\"wait\":" + String(wait) + "}"); return; }
    nonceCreate(c);
    sendClient(c, String("{\"t\":\"nonce\",\"v\":") + PROTOCOL_VERSION + ",\"salt\":\"" + authSalt + "\",\"nonce\":\"" + c.nonce + "\"}");
    return;
  }
  if (verb == "auth") {
    if (isLocked(wait)) { sendClient(c, "{\"t\":\"auth\",\"ok\":0,\"wait\":" + String(wait) + "}"); return; }
    char n[33];
    if (!nonceTake(c, n)) { sendClient(c, "{\"t\":\"auth\",\"ok\":0,\"err\":\"nonce\"}"); return; }   // expirado: não conta como erro de senha
    uint8_t key[32];
    bool userOk  = constEq(argGet(args, "u").c_str(), authUser.c_str());
    bool proofOk = fromHex(authKeyHex, key, 32) && checkMac(key, String("auth|") + n, argGet(args, "r"));
    if (userOk && proofOk) {
      authFails = 0;
      lockActive = false;
      c.authed = true;
      sendClient(c, "{\"t\":\"auth\",\"ok\":1}");
      sendClient(c, stateJson());
      sendClient(c, statusJson(c));
    } else {
      registerFail();
      isLocked(wait);                                    // informa o tempo de espera, se acabou de bloquear
      sendClient(c, "{\"t\":\"auth\",\"ok\":0,\"wait\":" + String(wait) + "}");
    }
    return;
  }
  if (!c.authed) { sendClient(c, "{\"t\":\"err\",\"err\":\"auth\"}"); return; }

  // ----- Depois do login -----
  if (otaActive && (verb == "set" || verb == "leds" || verb == "name" || verb == "passwd")) {   // outro aparelho, no meio de uma atualização
    if (verb == "set") sendClient(c, stateJson());        // a página volta a mostrar o que a placa tem de verdade
    else sendClient(c, "{\"t\":\"" + verb + "\",\"ok\":0,\"err\":\"busy\"}");
    return;
  }
  if (verb == "set") {
    applyCommand(args);
    broadcastState(&c);                                  // mantém outros aparelhos conectados sincronizados
  } else if (verb == "state") {
    sendClient(c, stateJson());
  } else if (verb == "status") {
    sendClient(c, statusJson(c));
  } else if (verb == "leds") {
    // Responde se a quantidade foi aceita (pode ser recusada por falta de memória)
    String a = argGet(args, "n");
    int n = intText(a) ? (int)a.toInt() : 0;
    bool valid = (n >= 1 && n <= MAX_LEDS);
    bool ok = valid && ledsRequest(n);
    sendClient(c, String("{\"t\":\"leds\",\"ok\":") + (ok ? "1" : "0") + ",\"n\":" + String(numLeds) + ",\"nmax\":" + String(ledsFeasibleMax()) +
               (ok ? "" : (valid ? ",\"err\":\"mem\"" : ",\"err\":\"params\"")) + "}");
    if (ok) broadcastState(&c);
  } else if (verb == "passwd") {
    const char* err = authChangePassword(c, argGet(args, "nu"), argGet(args, "ns"), argGet(args, "c"), argGet(args, "r"), wait);
    if (err) { sendClient(c, String("{\"t\":\"passwd\",\"ok\":0,\"err\":\"") + err + "\",\"wait\":" + String(wait) + "}"); return; }
    sendClient(c, "{\"t\":\"passwd\",\"ok\":1}");
    for (int i = 0; i < BLE_MAX_CLIENTS; i++) {          // os outros aparelhos precisam entrar de novo
      BleClient& o = clients[i];
      if (!o.used || &o == &c || !o.authed) continue;
      o.authed = false;
      o.since = millis();
      sendClient(o, "{\"t\":\"err\",\"err\":\"auth\"}");
    }
  } else if (verb == "name") {
    bool ok = nameSet(argGet(args, "h"));
    sendClient(c, String("{\"t\":\"name\",\"ok\":") + (ok ? "1" : "0") + "}");
    if (ok) sendClient(c, statusJson(c));
  } else if (verb == "power") {
    String q = argGet(args, "q");
    if (!intText(q) || !tpTrialStart((int)q.toInt())) { sendClient(c, "{\"t\":\"power\",\"ok\":0}"); return; }
    sendClient(c, "{\"t\":\"power\",\"ok\":1,\"q\":" + String(tpDbm) + ",\"sec\":" + String((int)(TP_TRIAL_MS / 1000UL)) + "}");
  } else if (verb == "keep") {
    sendClient(c, String("{\"t\":\"keep\",\"ok\":") + (tpConfirm() ? "1" : "0") + "}");
  } else if (verb == "logout") {
    c.authed = false;
    c.since = millis();
    sendClient(c, "{\"t\":\"logout\",\"ok\":1}");
#if OTA_ENABLED
  } else if (verb == "ota") {
    otaBegin(c, args);
  } else if (verb == "ota_sync") {
    if (otaActive && c.handle == otaHandle) otaResend();
  } else if (verb == "ota_abort") {
    if (otaActive && c.handle == otaHandle) otaEnd(nullptr);
#endif
#if DEBUG_TELEMETRY
  } else if (verb == "info") {
    sendClient(c, infoJson());
#endif
  }
}

// ---------------------------- Avisos do NimBLE (rodam na tarefa do Bluetooth) ----------------------------
static void queueEvent(uint8_t type, uint16_t handle, char* data) {
  BleEvent e = {type, handle, data};
  if (xQueueSend(bleQueue, &e, pdMS_TO_TICKS(50)) != pdTRUE && data) free(data);
}

// O número da conexão é reaproveitado: ao conectar ou cair, o login anterior é anulado na hora, sem esperar a fila
static void authClear(uint16_t handle) {
  BleClient* c = clientByHandle(handle);
  if (c) c->authed = false;
}

class ServerCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* s, NimBLEConnInfo& info) override {
    authClear(info.getConnHandle());
    s->updateConnParams(info.getConnHandle(), BLE_CONN_MIN_INTERVAL, BLE_CONN_MAX_INTERVAL, 0, 400);   // 400 = 4 s sem sinal derruba
    queueEvent(LEDQ_CONNECT, info.getConnHandle(), nullptr);
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo& info, int) override {
    authClear(info.getConnHandle());
    queueEvent(LEDQ_DISCONNECT, info.getConnHandle(), nullptr);
  }
};

class CmdCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* ch, NimBLEConnInfo& info) override {
    NimBLEAttValue v = ch->getValue();
    if (v.length() == 0 || v.length() > CMD_MAX_LEN) return;
    char* copy = (char*)malloc(v.length() + 1);
    if (!copy) return;
    memcpy(copy, v.data(), v.length());
    copy[v.length()] = 0;
    queueEvent(LEDQ_COMMAND, info.getConnHandle(), copy);
  }
};

class AudioCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* ch, NimBLEConnInfo& info) override {
    BleClient* c = clientByHandle(info.getConnHandle());
    if (!c || !c->authed) return;                        // só de quem já fez login
    NimBLEAttValue v = ch->getValue();
    // 1 byte de nível geral + 16 bytes de bandas + (opcional) força da batida
    if (v.length() < 1 + NUM_BANDS) return;
    const uint8_t* p = v.data();
    audioT = p[0];
    memcpy(bandsT, p + 1, NUM_BANDS);
    lastAudioMs = millis();
    if (v.length() >= 2 + NUM_BANDS && p[1 + NUM_BANDS] && st.mode == MODE_BEAT_RIPPLES) {
      beatStr = p[1 + NUM_BANDS];
      beatNew = true;
    }
  }
};

#if OTA_ENABLED
class OtaCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* ch, NimBLEConnInfo& info) override {
    NimBLEAttValue v = ch->getValue();
    otaPacket(info.getConnHandle(), v.data(), v.length());
  }
};
static OtaCb otaCb;
#endif

static ServerCb serverCb;
static CmdCb    cmdCb;
static AudioCb  audioCb;

static void bleSetup() {
  bleQueue = xQueueCreate(24, sizeof(BleEvent));
  NimBLEDevice::init(bleName.c_str());
  NimBLEDevice::setMTU(517);
  tpApply();
  bleServer = NimBLEDevice::createServer();
  bleServer->setCallbacks(&serverCb, false);
  NimBLEService* svc = bleServer->createService(UUID_SERVICE);
  svc->createCharacteristic(UUID_CMD, NIMBLE_PROPERTY::WRITE, CMD_MAX_LEN)->setCallbacks(&cmdCb);
  chEvt = svc->createCharacteristic(UUID_EVT, NIMBLE_PROPERTY::NOTIFY);
  svc->createCharacteristic(UUID_AUDIO, NIMBLE_PROPERTY::WRITE_NR, 20)->setCallbacks(&audioCb);
#if OTA_ENABLED
  svc->createCharacteristic(UUID_OTA, NIMBLE_PROPERTY::WRITE_NR, 512)->setCallbacks(&otaCb);
#endif
  bleServer->start();
  advSetup();
}

static void dropClient(BleClient& c) {
#if OTA_ENABLED
  if (otaActive && c.handle == otaHandle) otaEnd(nullptr);    // caiu no meio da atualização: descarta
#endif
  c.used = false;
  c.authed = false;
}

// Chamar a cada volta do loop()
static void bleTick() {
  BleEvent e;
  int budget = 8;                                              // não deixa uma rajada parar a animação
  while (budget-- > 0 && xQueueReceive(bleQueue, &e, 0) == pdTRUE) {
    BleClient* c = clientByHandle(e.handle);
    if (e.type == LEDQ_CONNECT || (e.type == LEDQ_COMMAND && !c)) {   // comando de quem não está na lista: o aviso de conexão se perdeu
      if (!c) for (int i = 0; i < BLE_MAX_CLIENTS; i++) if (!clients[i].used) { c = &clients[i]; break; }
      if (!c) { bleServer->disconnect(e.handle); free(e.data); continue; }   // sem vaga
      c->authed = false;
      c->nonce[0] = 0;
      c->handle = e.handle;
      c->since = millis();
      c->used = true;
    }
    if (e.type == LEDQ_DISCONNECT && c) dropClient(*c);
    if (e.type == LEDQ_COMMAND) {
      handleCommand(*c, String(e.data));
      free(e.data);
    }
  }

  static uint32_t lastCheck = 0;
  uint32_t now = millis();
  if (now - lastCheck < 1000) return;
  lastCheck = now;
  int used = 0;
  for (int i = 0; i < BLE_MAX_CLIENTS; i++) {
    BleClient& c = clients[i];
    if (!c.used) continue;
    ble_gap_conn_desc d;
    if (ble_gap_conn_find(c.handle, &d) != 0) { dropClient(c); continue; }          // conexão que já não existe
    if (!c.authed && now - c.since > BLE_AUTH_TIMEOUT_MS) bleServer->disconnect(c.handle);
    used++;
  }
  // O anúncio para quando alguém conecta: volta a anunciar enquanto houver vaga
  if (used < BLE_MAX_CLIENTS && !advActive()) advStart();
}
// ===== BLE_MODULE_END =====

// ---------------------------- Setup / Loop ----------------------------
void setup() {
  rndState = esp_random() | 1;    // sorteio dos efeitos (nunca zero)
#if CPU_MHZ != 160
  setCpuFrequencyMhz(CPU_MHZ);
#endif
#if DEBUG_TELEMETRY
  Serial.begin(115200);
  delay(300);
#endif

  loadState();                    // lê tudo o que foi salvo (inclusive pino e quantidade de LEDs) ANTES de ligar a fita
  ledPinsRelease();               // desconecta os pinos usados antes (a ligação sobrevive ao reinício por software)
  {                               // cria a fita com a quantidade e o pino salvos (a memória livre é conferida antes)
    int wanted = numLeds;
    ledsBuild(wanted);
    if (numLeds < wanted) ledsReducedFrom = wanted;   // não coube: a página avisa
  }
#if BUTTON_ENABLED
  buttonInit();
#endif

  authLoad();                     // carrega (ou cria) usuário e senha
  nameLoad();
  tpLoad(esp_reset_reason() == ESP_RST_BROWNOUT);   // se o último reinício foi queda de tensão, já começa com menos potência
  bleSetup();
  DBG_PRINT("Bluetooth anunciando como: ");
  DBG_PRINTLN(bleName);
}

void loop() {
  bleTick();
#if OTA_ENABLED
  otaTick();
  if (otaActive) { delay(1); return; }    // durante a atualização, a fita só mostra o progresso
#endif
  tpTick();
  if (pinRestart && (int32_t)(millis() - pinRestartAt) >= 0) {   // pino trocado: apaga a fita (no pino antigo), grava e reinicia
    pinRestart = false;                                         // dispara uma única vez
    strip->clear();
    strip->show();
    ledPinsRelease();                                           // solta o pino antigo (ledPin já é o novo)
    saveState();
    for (int i = 0; i < BLE_MAX_CLIENTS; i++) if (clients[i].used) bleServer->disconnect(clients[i].handle);   // a página percebe na hora
    delay(200);
    ESP.restart();
  }
#if BUTTON_ENABLED
  if (buttonPressedEvent()) buttonToggle();
#endif

  unsigned long nowUs = micros();
  static unsigned long lastShowUs = 0;                        // último envio à fita (veja IDLE_REFRESH_MS)

  if (!st.on) {
    if (!wasOff) {
      strip->clear();
      strip->show();
      wasOff = true;
      lastShowUs = nowUs;
    }
    lastFrameUs = nowUs;
  } else {
    wasOff = false;
    bool animated  = (st.mode != 0);
    bool dithering = (!animated && briScale16() < DITHER_BELOW);   // cor fixa em brilho baixo: alterna níveis a cada quadro
    if (forceRender || ((animated || dithering) && (nowUs - lastFrameUs) >= (unsigned long)gFrameUs)) {
      float dt = (nowUs - lastFrameUs) / 1000000.0f;
      if (dt > 0.1f) dt = 0.1f;
      lastFrameUs = nowUs;
      gDt = dt;
      if (st.mode >= FIRST_AUDIO_MODE) updateAudio(dt);

      int whole = 0, wholeS = 0;
      if (animated) {
        float adv = stepRate() * dt;
        phase += adv;
        if (phase >= PHASE_WRAP) phase -= PHASE_WRAP;
        twAcc += adv;
        whole = (int)twAcc;
        twAcc -= whole;
        int capT = 4 + (int)(gFrameUs / 10000UL);                 // quadros mais espaçados (fita longa) precisam de mais passos por quadro
        if (whole > capT) whole = capT;
        twAccS += adv * gLenScale;                                 // passos "espaciais": acompanham o comprimento da fita
        wholeS = (int)twAccS;
        twAccS -= wholeS;
        int capS = capT + (int)(2.0f * gLenScale);
        int need = (int)(capT * gLenScale) + 1;                    // o bastante para a velocidade máxima, também em fita longa
        int most = 60000 / numLeds;                                // limite de trabalho por quadro (cada passo percorre a fita toda)
        if (need > most) need = most;
        if (capS < need) capS = need;
        if (wholeS > capS) wholeS = capS;
      }
      forceRender = false;
#if DEBUG_TELEMETRY
      uint32_t t0 = micros();
#endif
      renderEffect(whole, wholeS);
      lastShowUs = nowUs;
#if DEBUG_TELEMETRY
      frameCostUs += ((float)(micros() - t0) - frameCostUs) * 0.1f;   // média móvel do custo do quadro
#endif
    }
  }

  // Fita parada: reenvia o mesmo quadro de tempos em tempos
  if (nowUs - lastShowUs >= IDLE_REFRESH_MS * 1000UL) {
    strip->show();
    lastShowUs = nowUs;
  }

  // Salva na memória flash 0,6 s após a última alteração (sem desgastar: só grava quando você solta o slider)
  if (dirty && millis() - lastChange > 600) {
    saveState();
    dirty = false;
  }

  delay(1);   // cede tempo à pilha Bluetooth (o ESP32-C3 tem um núcleo só)
}
