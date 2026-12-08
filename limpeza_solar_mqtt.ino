// =====================================================================
//  Limpeza de placa solar - ESP32-S3 - firmware versão 2.2
//  Controle local (rede própria LimpezaSolar) e remoto (MQTT/EMQX, TLS).
//
//  Tópicos MQTT (ID = DISPOSITIVO_ID):
//    limpezasolar/<ID>/status  estado em JSON (retido)
//    limpezasolar/<ID>/online  "1" conectado / "0" caiu (retido, LWT)
//    limpezasolar/<ID>/cmd     comandos (ex.: "a=limpar", "tm=10")
//    limpezasolar/<ID>/log     registros novos (não retido)
//    limpezasolar/<ID>/hist    histórico pedido pelo site
//
//  Relé 1 (GPIO 6): bomba do detergente   Relé 2 (GPIO 7): bomba da água
//  Sensor de chuva: GPIO 5 (alimentação) e GPIO 4 (leitura), 10k p/ GND
//  Biblioteca externa: PubSubClient (Nick O'Leary)
// =====================================================================

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <esp_system.h>
#include <esp_sntp.h>
#include <PubSubClient.h>
#include <time.h>
#include <sys/time.h>
#include "segredos.h"

// ---------- Rede própria ----------
const char* AP_NOME  = "LimpezaSolar";
const char* AP_SENHA = "12345678";   // mínimo 8 caracteres

const char* VERSAO_FW = "2.2";          // aparece no registro "ligou"

// ---------- Pinos ----------
const int PIN_CHUVA_ADC = 4;
const int PIN_CHUVA_VCC = 5;
const int PIN_BOMBA1    = 6;   // detergente
const int PIN_BOMBA2    = 7;   // água

const int RELE_LIGA    = HIGH; // relé acionado em nível alto
const int RELE_DESLIGA = LOW;

// ---------- Ajustes ----------
const int LIMIAR_CHUVA = 800;                    // acima disso = molhado
const unsigned long T_PAUSA      = 15000;        // ms entre detergente e água
const unsigned long TEMPO_MAX    = 60000;        // segurança: bomba desliga após 60 s
const int SEG_MOLHADO_P_LIMPAR   = 10;           // chuva confirmada após 10 s molhado
const int SEG_SECO_P_REARMAR     = 60;           // sensor precisa ficar 60 s seco
const int SOL_INI_H = 10, SOL_FIM_H = 17;        // faixa de sol forte (choque térmico)

// ---------- Ajustes da internet ----------
const unsigned long WIFI_RETENTAR   = 30000;   // nova tentativa de Wi-Fi a cada 30 s
const unsigned long MQTT_ESPERA_MIN = 5000;    // 1ª nova tentativa no broker após 5 s,
const unsigned long MQTT_ESPERA_MAX = 60000;   // dobrando a cada falha, até 60 s
const unsigned long PUB_PERIODO     = 15000;   // publica o estado ao menos a cada 15 s
const int           PUB_DIF_CHUVA   = 40;      // ou quando a leitura muda mais que isso

// Certificado raiz do EMQX (DigiCert Global Root G2, válido até 15/01/2038)
static const char CA_RAIZ[] = R"PEM(
-----BEGIN CERTIFICATE-----
MIIDjjCCAnagAwIBAgIQAzrx5qcRqaC7KGSxHQn65TANBgkqhkiG9w0BAQsFADBh
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBH
MjAeFw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVT
MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j
b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEcyMIIBIjANBgkqhkiG
9w0BAQEFAAOCAQ8AMIIBCgKCAQEAuzfNNNx7a8myaJCtSnX/RrohCgiN9RlUyfuI
2/Ou8jqJkTx65qsGGmvPrC3oXgkkRLpimn7Wo6h+4FR1IAWsULecYxpsMNzaHxmx
1x7e/dfgy5SDN67sH0NO3Xss0r0upS/kqbitOtSZpLYl6ZtrAGCSYP9PIUkY92eQ
q2EGnI/yuum06ZIya7XzV+hdG82MHauVBJVJ8zUtluNJbd134/tJS7SsVQepj5Wz
tCO7TG1F8PapspUwtP1MVYwnSlcUfIKdzXOS0xZKBgyMUNGPHgm+F6HmIcr9g+UQ
vIOlCsRnKPZzFBQ9RnbDhxSJITRNrw9FDKZJobq7nMWxM4MphQIDAQABo0IwQDAP
BgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAdBgNVHQ4EFgQUTiJUIBiV
5uNu5g/6+rkS7QYXjzkwDQYJKoZIhvcNAQELBQADggEBAGBnKJRvDkhj6zHd6mcY
1Yl9PMWLSn/pvtsrF9+wX3N3KjITOYFnQoQj8kVnNeyIv/iPsGEMNKSuIEyExtv4
NeF22d+mQrvHRAiGfzZ0JFrabA0UWTW98kndth/Jsw1HKj2ZL7tcu7XUIOGZX1NG
Fdtom/DzMNU+MeKNhJ7jitralj41E6Vf8PlwUHBHQRFXGU7Aj64GxJUTFy8bJZ91
8rGOmaFvE7FBcf6IKshPECBV1/MUReXgRPTqh5Uykw7+U0b6LJ3/iyK5S9kJRaTe
pLiaWN0bfVKfjllDiIGknibVb63dDcY3fe0Dkhvld1927jyNxF1WW6LZZm6zNTfl
MrY=
-----END CERTIFICATE-----
)PEM";

WebServer server(80);
Preferences prefs;
WiFiClientSecure tls;
PubSubClient mqtt(tls);

// ---------- Configurações (salvas na memória) ----------
unsigned long tempoManual = 5000;  // tempo de cada bomba por modo (5 ou 10 s)
unsigned long tempoHora   = 5000;
unsigned long tempoChuva  = 5000;
unsigned long tempoBomba  = 5000;  // tempo do ciclo em andamento
bool autoHora  = false;
int  horaProg  = 6, minProg = 0;
// Repetição do horário: 0 = todo dia; 1 a 12 = a cada N meses.
// proxData: próxima data (AAAAMMDD); diaRef: dia do mês escolhido.
int  repeteMeses = 0;
long proxData = 0;
int  diaRef = 1;
bool autoChuva = false;
bool chuvaSol  = false;   // chuva entre 10h e 17h (padrão: não)

// Modo teste do sensor de chuva: não é salvo e desliga sozinho após 2 h.
bool modoTeste = false;
unsigned long testeDesde = 0;
const unsigned long TESTE_DURACAO = 2UL * 60 * 60 * 1000;
const int SEG_SECO_TESTE = 3;     // rearme no modo teste (normal: 60 s)

// ---------- Estado ----------
bool bomba1 = false, bomba2 = false;
unsigned long inicioB1 = 0, inicioB2 = 0;

enum Etapa { PARADO, DETERGENTE, PAUSA, AGUA };
Etapa etapa = PARADO;
unsigned long inicioEtapa = 0;

bool relogioOk = false;      // relógio acertado (NTP ou celular)
volatile bool ntpSincronizado = false;   // hora veio do NTP (o celular não a altera)
int  fusoMin   = 180;        // diferença do UTC em minutos (Brasília = 180)
int  diaUltimoProgramado = -1;

int  leituraChuva = 0;
int  contMolhado = 0, contSeco = 0;
bool chuvaArmada = true;
// Data (AAAAMMDD) da última limpeza por chuva: limite de uma por dia.
long diaChuva = 0;
unsigned long msChuva = 0;
bool chuvaEspera = false;   // chuva aguardando (17 h ou relógio)
int  motivoEspera = 0;      // 0 = nenhum, 1 = sem relógio, 2 = sol forte (10h–17h)
bool esperouSol = false, esperouRelogio = false;   // anotados no registro da limpeza
String ultimaTxt = "";       // ex.: "18:20 · chuva"

unsigned long ultimoTick = 0;

// ---------- Estado da internet ----------
bool usarInternet = false;          // false se não houver Wi-Fi configurado
// Wi-Fi da internet: o escolhido no site local ou, se nenhum, o de segredos.h.
String wifiNome, wifiSenha;
bool wifiDoSite = false;
unsigned long buscaWifiAte = 0;      // durante a busca de redes, não reconecta
bool ntpIniciado  = false;
unsigned long wifiDesde = 0;        // millis() de quando o Wi-Fi conectou (0 = sem Wi-Fi)
unsigned long ultimaTentWifi = 0;
unsigned long ultimaTentMqtt = 0, esperaMqtt = MQTT_ESPERA_MIN;
bool mqttEstava = false;
bool publicarAgora = false;         // publicar o estado já (após um comando)
unsigned long ultimoAck = 0;        // id do último comando (confirmação ao site)
String T_STATUS, T_ONLINE, T_CMD;

// =====================================================================
//  Relógio
// =====================================================================
bool horaLocal(struct tm &t) {
  if (!relogioOk) return false;
  time_t agora = time(nullptr) - (time_t)fusoMin * 60;
  gmtime_r(&agora, &t);
  return true;
}

String hhmm(int h, int m) {
  char b[6];
  snprintf(b, sizeof(b), "%02d:%02d", h, m);
  return String(b);
}

// ---------- Datas da repetição (AAAAMMDD, horário local) ----------
long dataNum(const struct tm& t) { return (t.tm_year + 1900) * 10000L + (t.tm_mon + 1) * 100L + t.tm_mday; }

int diasNoMes(int a, int m) {
  static const uint8_t d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  bool bissexto = (a % 4 == 0 && a % 100 != 0) || a % 400 == 0;
  return (m == 2 && bissexto) ? 29 : d[m - 1];
}

bool dataValida(long d) {
  int a = d / 10000, m = d / 100 % 100, dia = d % 100;
  return a >= 2024 && a <= 2099 && m >= 1 && m <= 12 && dia >= 1 && dia <= diasNoMes(a, m);
}

long somaMeses(long d, int n) {          // mesma data N meses depois (dia limitado ao fim do mês)
  int a = d / 10000, m = d / 100 % 100 - 1 + n;
  a += m / 12;  m = m % 12 + 1;
  int fimMes = diasNoMes(a, m);
  return a * 10000L + m * 100L + (diaRef < fimMes ? diaRef : fimMes);
}

String dataTxt(long d) {                 // 20261205 -> "2026-12-05"
  if (!d) return "";
  char b[12];
  snprintf(b, sizeof(b), "%04ld-%02ld-%02ld", d / 10000, d / 100 % 100, d % 100);
  return String(b);
}

String relogioTxt() {
  struct tm t;
  return horaLocal(t) ? hhmm(t.tm_hour, t.tm_min) : String("");
}

// =====================================================================
//  Registros (log): uma linha CSV por evento, gravada no LittleFS, com
//  data/hora (ms), modo, origem, bombas, etapa e leitura do sensor.
// =====================================================================
const char* ARQ_REG     = "/registros.csv";
const char* ARQ_REG_ANT = "/registros_antigo.csv";
const size_t REG_MAX    = 500UL * 1024;  // acima disso, vira o arquivo antigo (~1 MB no total)
const unsigned long REG_AMOSTRA_ATIVO  = 1000;  // amostra do sensor: 1 s em funcionamento
const unsigned long REG_AMOSTRA_PARADO = 60UL * 1000;  // e 1 min parado
const unsigned long REG_ESPERA_RELOGIO = 120000;  // espera pelo relógio para datar o início
const char* REG_CABECALHO =
  "data_hora;uptime_ms;evento;modo;origem;bomba1_detergente;bomba2_agua;etapa;leitura_chuva;sensor;detalhe;rssi_dbm";

bool   fsOk = false;
size_t regBytes = 0;                // tamanho dos registros (mostrado no site)
const char* origemAtual = "auto";   // quem pediu: auto, site_local, internet
const char* modoForcado = nullptr;  // modo de um evento específico
String modoCiclo = "";              // modo do ciclo em andamento: manual, horario, chuva
String filaReg;                     // linhas a publicar por MQTT
String pendentes;                   // linhas anteriores ao acerto do relógio
int    pedidoHist = 0;              // histórico pedido pelo site (N linhas)
String T_LOG, T_HIST;
unsigned long cicloIni = 0, marcoDet = 0, marcoPausa = 0;   // para medir cada etapa da limpeza

const char* nomeEtapaCurto();       // definida adiante

// Data/hora local com milissegundos ("2026-11-25 13:41:05.123").
String dataHoraMs(time_t utcSeg, int ms) {
  time_t local = utcSeg - (time_t)fusoMin * 60;
  struct tm t;
  gmtime_r(&local, &t);
  char b[80];
  snprintf(b, sizeof(b), "%04d-%02d-%02d %02d:%02d:%02d.%03d",
           t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, ms);
  return String(b);
}

String dataHoraAgora() {
  if (!relogioOk) return "";
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return dataHoraMs(tv.tv_sec, tv.tv_usec / 1000);
}

// Modo de acionamento atual: o do ciclo, "manual_bomba" ou "-".
String modoTxt() {
  if (modoForcado) return modoForcado;
  if (etapa != PARADO) return modoCiclo;
  if (bomba1 || bomba2) return "manual_bomba";
  return "-";
}

size_t tamanhoArquivo(const char* arq) {
  if (!fsOk || !LittleFS.exists(arq)) return 0;
  File f = LittleFS.open(arq, FILE_READ);
  size_t t = f ? f.size() : 0;
  if (f) f.close();
  return t;
}

void gravarLinha(const String& linha) {
  if (fsOk) {
    File f = LittleFS.open(ARQ_REG, FILE_APPEND);
    if (f) {
      if (f.size() == 0) f.println(REG_CABECALHO);
      f.println(linha);
      size_t tam = f.size();
      f.close();
      if (tam > REG_MAX) { LittleFS.remove(ARQ_REG_ANT); LittleFS.rename(ARQ_REG, ARQ_REG_ANT); }
      regBytes = tamanhoArquivo(ARQ_REG) + tamanhoArquivo(ARQ_REG_ANT);
    }
  }
  if (usarInternet && filaReg.length() < 6000) filaReg += linha + "\n";
}

// Grava as linhas anteriores ao acerto do relógio, com a data calculada para trás.
void descarregarPendentes() {
  if (!pendentes.length()) return;
  String lote = pendentes;
  pendentes = "";
  struct timeval tv;
  if (relogioOk) gettimeofday(&tv, nullptr);
  unsigned long agoraMs = millis();
  int i = 0;
  while (i < (int)lote.length()) {
    int fim = lote.indexOf('\n', i);
    if (fim < 0) break;
    String resto = lote.substring(i, fim);
    i = fim + 1;
    String dh = "";
    if (relogioOk) {
      unsigned long msEv = strtoul(resto.c_str(), nullptr, 10);
      long long t = (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000 - (long long)(agoraMs - msEv);
      dh = dataHoraMs((time_t)(t / 1000), (int)(t % 1000));
    }
    gravarLinha(dh + ";" + resto);
  }
}

void registrar(const char* evento, String detalhe = "") {
  detalhe.replace(";", ",");
  detalhe.replace("\n", " ");
  bool wifiOk = usarInternet && WiFi.status() == WL_CONNECTED;
  unsigned long ms = millis();
  String resto = String(ms) + ";" + evento + ";" + modoTxt() + ";" + origemAtual + ";" +
                 (bomba1 ? "1" : "0") + ";" + (bomba2 ? "1" : "0") + ";" + nomeEtapaCurto() + ";" +
                 String(leituraChuva) + ";" + (leituraChuva > LIMIAR_CHUVA ? "molhado" : "seco") + ";" +
                 detalhe + ";" + (wifiOk ? String(WiFi.RSSI()) : String(""));
  // Sem relógio: guarda na RAM até a data poder ser calculada
  if (!relogioOk && ms < REG_ESPERA_RELOGIO && pendentes.length() < 10000) {
    pendentes += resto + "\n";
    Serial.println("[REG] (sem hora ainda);" + resto);
    return;
  }
  descarregarPendentes();                 // mantém a ordem: os antigos primeiro
  String linha = dataHoraAgora() + ";" + resto;
  Serial.println("[REG] " + linha);
  gravarLinha(linha);
}

void apagarRegistros() {
  if (fsOk) { LittleFS.remove(ARQ_REG); LittleFS.remove(ARQ_REG_ANT); }
  regBytes = 0;
  registrar("registros_apagados");
}

// Lê o fim de um arquivo (no máximo maxBytes), começando numa linha inteira.
String lerFim(const char* arq, size_t maxBytes) {
  String s;
  if (!fsOk || maxBytes == 0 || !LittleFS.exists(arq)) return s;
  File f = LittleFS.open(arq, FILE_READ);
  if (!f) return s;
  size_t tam = f.size();
  size_t ini = tam > maxBytes ? tam - maxBytes : 0;
  f.seek(ini);
  s.reserve(tam - ini + 1);
  char b[256];
  while (f.available()) {
    int r = f.read((uint8_t*)b, sizeof(b));
    if (r <= 0) break;
    s.concat(b, r);
  }
  f.close();
  if (ini > 0) { int nl = s.indexOf('\n'); s = (nl >= 0) ? s.substring(nl + 1) : String(""); }
  return s;
}

// As últimas n linhas dos registros (sem cabeçalho), uma por linha.
String ultimasLinhas(int n) {
  size_t janela = (size_t)n * 200;
  if (janela > 65536) janela = 65536;
  String txt = lerFim(ARQ_REG, janela);
  if (txt.length() < janela) txt = lerFim(ARQ_REG_ANT, janela - txt.length()) + txt;
  txt.replace("\r", "");
  txt.replace(String(REG_CABECALHO) + "\n", "");
  int corte = 0, cont = 0;
  for (int i = (int)txt.length() - 2; i >= 0; i--) {
    if (txt[i] == '\n' && ++cont >= n) { corte = i + 1; break; }
  }
  return txt.substring(corte);
}

// Envia as últimas n linhas pelo tópico hist, em blocos de ~900 bytes.
void enviarHistorico(int n) {
  if (!mqtt.connected()) return;
  String txt = ultimasLinhas(n), bloco;
  int qtd = 0, i = 0;
  while (i < (int)txt.length()) {
    int fim = txt.indexOf('\n', i);
    if (fim < 0) fim = txt.length();
    String l = txt.substring(i, fim);
    i = fim + 1;
    if (!l.length()) continue;
    if (bloco.length() + l.length() + 1 > 900) { mqtt.publish(T_HIST.c_str(), bloco.c_str()); bloco = ""; }
    bloco += l + "\n";
    qtd++;
  }
  if (bloco.length()) mqtt.publish(T_HIST.c_str(), bloco.c_str());
  mqtt.publish(T_HIST.c_str(), (String("#fim;") + qtd).c_str());
}

const char* motivoReset() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:   return "energia ligada";
    case ESP_RST_EXT:       return "pino de reset";
    case ESP_RST_SW:        return "reinicio por software";
    case ESP_RST_PANIC:     return "erro (panic)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:       return "watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_BROWNOUT:  return "queda de tensao (brownout)";
    case ESP_RST_SDIO:      return "SDIO";
    default:                return "desconhecido";
  }
}

// Faixa de sol forte (10h–17h). Sem relógio acertado, responde falso.
bool horarioDeSol() {
  struct tm t;
  return horaLocal(t) && t.tm_hour >= SOL_INI_H && t.tm_hour < SOL_FIM_H;
}

// Primeiro acerto do relógio (NTP ou celular)
void marcarRelogioOk(const char* fonte) {
  if (relogioOk) return;
  relogioOk = true;
  struct tm lt;                          // evita disparo atrasado no mesmo dia
  if (horaLocal(lt) && (lt.tm_hour > horaProg || (lt.tm_hour == horaProg && lt.tm_min > minProg)))
    diaUltimoProgramado = lt.tm_yday;
  if (msChuva && millis() - msChuva < 24UL * 60 * 60 * 1000 && diaChuva == 0) {   // choveu antes de ter hora
    diaChuva = dataNum(lt); prefs.putLong("dchuva", diaChuva);
  }
  Serial.printf("Relógio acertado: %s\n", relogioTxt().c_str());
  descarregarPendentes();               // data/hora para os registros do início
  registrar("relogio_ok", String("fonte=") + fonte);
}

// =====================================================================
//  Bombas e ciclo
// =====================================================================
unsigned long valida(unsigned long t) { return (t == 10000) ? 10000 : 5000; }  // só 5 s ou 10 s

unsigned long totalCiclo() { return tempoBomba + T_PAUSA + tempoBomba; }

const char* nomeEtapaCurto() {   // sem acento, para o CSV
  switch (etapa) {
    case DETERGENTE: return "detergente";
    case PAUSA:      return "pausa";
    case AGUA:       return "agua";
    default:         return "parado";
  }
}

void setBomba(int n, bool ligar) {
  // Intertravamento: desliga a outra bomba antes de ligar esta.
  int outra = (n == 1) ? 2 : 1;
  if (ligar && ((outra == 1) ? bomba1 : bomba2)) {
    registrar("intertravamento", String("bomba ") + outra + " desligada para ligar a bomba " + n);
    setBomba(outra, false);
  }
  int pino = (n == 1) ? PIN_BOMBA1 : PIN_BOMBA2;
  bool antes = (n == 1) ? bomba1 : bomba2;
  unsigned long ligadaMs = millis() - ((n == 1) ? inicioB1 : inicioB2);
  digitalWrite(pino, ligar ? RELE_LIGA : RELE_DESLIGA);
  if (n == 1) { bomba1 = ligar; if (ligar) inicioB1 = millis(); }
  else        { bomba2 = ligar; if (ligar) inicioB2 = millis(); }
  Serial.printf("Bomba %d %s\n", n, ligar ? "LIGADA" : "DESLIGADA");
  if (antes != ligar)   // registra o evento e o tempo ligada
    registrar(ligar ? "bomba_liga" : "bomba_desliga",
              String("bomba=") + n + (n == 1 ? " (detergente)" : " (agua)") +
              (ligar ? String("") : String(" ligada_ms=") + ligadaMs));
}

int lerChuva() {
  digitalWrite(PIN_CHUVA_VCC, HIGH);
  delay(5);
  long soma = 0;
  for (int i = 0; i < 8; i++) soma += analogRead(PIN_CHUVA_ADC);
  digitalWrite(PIN_CHUVA_VCC, LOW);
  return soma / 8;
}

void iniciarLimpeza(const char* motivo, unsigned long tempo, String extra = "") {
  if (etapa != PARADO) return;
  tempoBomba = tempo;
  modoCiclo = motivo;                       // sem acento, para o CSV
  modoCiclo.replace("á", "a");
  etapa = DETERGENTE;
  cicloIni = millis(); marcoDet = marcoPausa = 0;
  setBomba(2, false);
  setBomba(1, true);                         // liga antes de registrar
  inicioEtapa = millis();
  registrar("limpeza_inicio", String("motivo=") + modoCiclo + " tempo_bomba_s=" + String(tempo / 1000) +
                              " previsto_s=" + String((2 * tempo + T_PAUSA) / 1000) + extra);
  String h = relogioTxt();
  ultimaTxt = (h.length() ? h + " · " : String("")) + motivo;
  Serial.printf("Limpeza iniciada (%s)\n", motivo);
}

// Registra a interrupção do ciclo (botão Parar ou bomba manual).
void registrarInterrupcao(const char* porque) {
  if (etapa == PARADO) return;
  registrar("limpeza_interrompida", String("etapa=") + nomeEtapaCurto() + " apos_ms=" + String(millis() - cicloIni) + " " + porque);
}

void pararTudo() {
  if (etapa != PARADO) registrarInterrupcao("por=parar_tudo");
  else if (bomba1 || bomba2) modoForcado = "manual_bomba";
  setBomba(1, false);
  setBomba(2, false);
  modoForcado = nullptr;
  etapa = PARADO;
}

void atualizarCiclo() {
  unsigned long t = millis() - inicioEtapa;
  switch (etapa) {
    case DETERGENTE:
      if (t >= tempoBomba) { setBomba(1, false); etapa = PAUSA; inicioEtapa = marcoDet = millis(); }
      break;
    case PAUSA:
      if (t >= T_PAUSA) { etapa = AGUA; setBomba(2, true); inicioEtapa = marcoPausa = millis(); }
      break;
    case AGUA:
      if (t >= tempoBomba) {
        setBomba(2, false); etapa = PARADO;
        // Tempo medido de cada etapa e erro em relação ao previsto
        unsigned long agora = millis(), total = agora - cicloIni, previsto = 2 * tempoBomba + T_PAUSA;
        modoForcado = modoCiclo.c_str();
        registrar("limpeza_fim", String("detergente_ms=") + String(marcoDet - cicloIni) +
                                 " pausa_ms=" + String(marcoPausa - marcoDet) +
                                 " agua_ms=" + String(agora - marcoPausa) +
                                 " total_ms=" + String(total) + " previsto_ms=" + String(previsto) +
                                 " erro_ms=" + String((long)total - (long)previsto));
        modoForcado = nullptr;
      }
      break;
    default: break;
  }
}

void segurancaTempo() {
  for (int n = 1; n <= 2; n++) {
    bool ligada = (n == 1) ? bomba1 : bomba2;
    unsigned long desde = (n == 1) ? inicioB1 : inicioB2;
    if (ligada && millis() - desde > TEMPO_MAX) {
      modoForcado = "seguranca";
      registrar("seguranca", String("bomba ") + n + " passou de 60 s ligada");
      setBomba(n, false);
      modoForcado = nullptr;
    }
  }
}

const char* nomeEtapa() {
  switch (etapa) {
    case DETERGENTE: return "Detergente";
    case PAUSA:      return "Pausa";
    case AGUA:       return "Enxágue";
    default:         return "Parado";
  }
}

unsigned long tempoDecorrido() {
  unsigned long t = millis() - inicioEtapa;
  switch (etapa) {
    case DETERGENTE: return t;
    case PAUSA:      return tempoBomba + t;
    case AGUA:       return tempoBomba + T_PAUSA + t;
    default:         return 0;
  }
}

// Já houve limpeza por chuva hoje? (o modo teste não conta)
bool chuvaJaLimpouHoje() {
  struct tm t;
  if (horaLocal(t)) return diaChuva == dataNum(t);
  return msChuva && millis() - msChuva < 24UL * 60 * 60 * 1000;
}

// =====================================================================
//  Automático (roda 1 vez por segundo)
// =====================================================================
void verificarAutomatico() {
  // --- Relógio (NTP) ---
  if (!relogioOk && time(nullptr) > 1700000000) marcarRelogioOk("internet_ntp");

  // --- Sensor de chuva ---
  leituraChuva = lerChuva();
  bool molhado = leituraChuva > LIMIAR_CHUVA;
  if (molhado) { contMolhado++; contSeco = 0; }
  else         { contSeco++; contMolhado = 0; }
  if (contSeco >= (modoTeste ? SEG_SECO_TESTE : SEG_SECO_P_REARMAR)) chuvaArmada = true;

  // Modo teste desliga sozinho depois de 2 h
  if (modoTeste && millis() - testeDesde >= TESTE_DURACAO) {
    modoTeste = false;
    registrar("config", "modo_teste_chuva=0 (desligou sozinho apos 2 h)");
  }

  // Mudança de estado do sensor: 3 s seguidos (filtra ruído)
  static bool regMolhado = false;
  static unsigned long ultLeitura = 0;
  if (contMolhado == 3 && !regMolhado) { regMolhado = true;  registrar("chuva_molhou"); }
  if (contSeco == 3 && regMolhado)     { regMolhado = false; registrar("chuva_secou"); }
  // Amostra do sensor: 1 s em funcionamento, 1 min parado
  bool ativo = etapa != PARADO || bomba1 || bomba2;
  unsigned long periodo = ativo ? REG_AMOSTRA_ATIVO : REG_AMOSTRA_PARADO;
  if (!ultLeitura || millis() - ultLeitura + 50 >= periodo) {
    ultLeitura = millis() | 1;
    registrar("leitura");
  }
  if (!relogioOk && millis() >= REG_ESPERA_RELOGIO) descarregarPendentes();   // sem relógio: grava sem data

  // Modo teste: ignora o limite diário e o bloqueio de 10h–17h
  bool choveuPraLimpar = (autoChuva || modoTeste) && chuvaArmada && etapa == PARADO &&
                         contMolhado >= SEG_MOLHADO_P_LIMPAR;
  if (choveuPraLimpar && !modoTeste && chuvaJaLimpouHoje()) {
    registrar("chuva_ignorada", "ja limpou por chuva hoje (max 1x por dia)");
    chuvaArmada = false;       // rearma quando secar
    chuvaEspera = false; motivoEspera = 0; esperouSol = esperouRelogio = false;
    choveuPraLimpar = false;
  }
  bool querLimpar = choveuPraLimpar;
  // Sem relógio não há como saber se é sol forte ou se já houve limpeza hoje:
  // a chuva aguarda o acerto do relógio.
  bool semRelogio  = !modoTeste && !relogioOk;
  bool solBloqueia = !modoTeste && !chuvaSol && horarioDeSol();   // entre 10h e 17h só se a opção estiver ligada
  int motivo = !querLimpar ? 0 : semRelogio ? 1 : solBloqueia ? 2 : 0;
  if (motivo) {
    // Aguarda; se ainda estiver molhado quando for permitido, limpa.
    if (motivo != motivoEspera) {
      Serial.println(motivo == 1 ? "Chuva detectada, mas o relógio ainda não acertou. Esperando..."
                                 : "Chuva detectada, mas limpeza bloqueada (10h–17h). Esperando...");
      registrar("chuva_bloqueada", motivo == 1 ? "relogio nao acertado: espera saber a hora"
                                               : "sol forte 10h-17h: espera passar das 17h");
    }
    if (motivo == 1) esperouRelogio = true; else esperouSol = true;
    motivoEspera = motivo;
    chuvaEspera = true;
  } else {
    bool esperouS = esperouSol, esperouR = esperouRelogio;
    chuvaEspera = false; motivoEspera = 0;
    if (!contMolhado) esperouSol = esperouRelogio = false;   // secou durante a espera
    if (querLimpar) {
      esperouSol = esperouRelogio = false;
      // Dados para conferência do acionamento
      String extra = String(" molhado_s=") + contMolhado + " limiar=" + LIMIAR_CHUVA;
      if (modoTeste) extra += " teste=1";
      else if (horarioDeSol()) extra += " sol_10h17h=permitido";
      if (!modoTeste && relogioOk) extra += " hora_certa=1";
      if (esperouS) extra += " esperou_17h=1";
      if (esperouR) extra += " esperou_relogio=1";
      iniciarLimpeza("chuva", tempoChuva, extra);
      chuvaArmada = false;     // rearma quando secar
      if (!modoTeste) {        // limite de uma por dia
        msChuva = millis() | 1;
        struct tm t;
        diaChuva = horaLocal(t) ? dataNum(t) : 0;
        prefs.putLong("dchuva", diaChuva);
      }
    }
  }

}

// --- Horário programado ---
// Ao mudar repetição, data ou horário, avança uma data já passada para a próxima.
void ajustarProxData() {
  struct tm t;
  if (repeteMeses <= 0 || !horaLocal(t)) return;
  long hoje = dataNum(t);
  bool passou = t.tm_hour > horaProg || (t.tm_hour == horaProg && t.tm_min > minProg);
  if (!proxData) { proxData = hoje; diaRef = t.tm_mday; }
  while (proxData < hoje || (proxData == hoje && passou)) proxData = somaMeses(proxData, repeteMeses);
  prefs.putLong("pd", proxData);
  prefs.putInt("dr", diaRef);
}

// Verificado a cada volta do loop, para começar poucos ms depois de HH:MM:00.
void verificarHorario() {
  if (!autoHora || !relogioOk) return;
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  time_t local = tv.tv_sec - (time_t)fusoMin * 60;
  struct tm t;
  gmtime_r(&local, &t);
  if (t.tm_hour == horaProg && t.tm_min == minProg && t.tm_yday != diaUltimoProgramado) {
    long atraso = (long)t.tm_sec * 1000 + tv.tv_usec / 1000;   // atraso em relação a HH:MM:00
    long hoje = dataNum(t);
    if (repeteMeses > 0 && hoje < proxData) return;           // ainda não chegou o dia
    diaUltimoProgramado = t.tm_yday;
    String extra = String(" programado=") + hhmm(horaProg, minProg);
    long dataPrevista = proxData;
    if (repeteMeses > 0) {
      // ESP32 desligado no dia previsto: limpa no 1º dia ligado, no mesmo horário.
      if (dataPrevista && hoje > dataPrevista) extra += " atrasada_desde=" + dataTxt(dataPrevista);
      if (!dataPrevista) diaRef = t.tm_mday;
      long prox = dataPrevista ? dataPrevista : hoje;
      do prox = somaMeses(prox, repeteMeses); while (prox <= hoje);
      proxData = prox;
      extra += String(" repetir_meses=") + repeteMeses + " proxima=" + dataTxt(proxData);
    }
    if (etapa != PARADO || bomba1 || bomba2) {
      // Limpeza (ou bomba manual) já em andamento no horário: ela vale como a programada.
      registrar("horario_ignorado", String(etapa != PARADO ? "limpeza em andamento" : "bomba ligada manualmente") +
                                    " no horario programado;" + extra);
    } else {
      iniciarLimpeza("horário", tempoHora, String(" atraso_ms=") + atraso + extra);   // liga antes de registrar
    }
    if (repeteMeses > 0) { prefs.putLong("pd", proxData); prefs.putInt("dr", diaRef); }
  }
}

// =====================================================================
//  Comandos (iguais por HTTP e por MQTT), no formato "chave=valor&chave=valor":
//    a=limpar | a=parar | a=b1on | a=b1off | a=b2on | a=b2off
//    tm=5|10  th=5|10  tc=5|10     (tempo de cada bomba: manual/horário/chuva)
//    ah=0|1   ac=0|1               (horário programado / chuva)
//    cs=0|1                        (chuva pode limpar entre 10h e 17h)
//    tx=0|1   a=simchuva           (modo teste do sensor de chuva / simular chuva)
//    h=6&m=30                      (horário da limpeza programada)
//    rp=0..12 pd=AAAAMMDD          (repetição do horário / próxima data)
//    t=<epoch>&ms=<ms>&tz=<min>   (relógio pelo celular, sem NTP)
//    id=<n>                        (número do comando, devolvido em "ack")
//    a=hist&n=300 | a=apagarlog    (registros: manda as últimas N linhas / apaga)
// =====================================================================
bool pegaArg(const String& q, const char* chave, String& valor) {
  String k = String(chave) + "=";
  int i = 0, n = q.length();
  while (i < n) {
    int fim = q.indexOf('&', i);
    if (fim < 0) fim = n;
    if (q.substring(i, i + k.length()) == k) { valor = q.substring(i + k.length(), fim); return true; }
    i = fim + 1;
  }
  return false;
}

void aplicar(const String& q, const char* origem) {
  origemAtual = origem;   // origem nos registros deste comando
  String v, v2, cfgLog;
  if (pegaArg(q, "id", v)) ultimoAck = strtoul(v.c_str(), nullptr, 10);

  if (pegaArg(q, "a", v)) {
    if (v == "b1on" || v == "b1off" || v == "b2on" || v == "b2off") {   // bomba manual
      int n = (v[1] == '1') ? 1 : 2;
      bool liga = (v == "b1on" || v == "b2on");
      registrarInterrupcao("por=bomba_manual");
      etapa = PARADO;
      modoForcado = "manual_bomba";
      setBomba(n, liga);              // registrado em setBomba()
      modoForcado = nullptr;
    }
    else if (v == "limpar") {
      if (etapa != PARADO) registrar("comando_ignorado", "limpar: ja existe limpeza em andamento");
      else iniciarLimpeza("manual", tempoManual);
    }
    else if (v == "parar")     pararTudo();
    else if (v == "hist")      pedidoHist = pegaArg(q, "n", v2) ? constrain(v2.toInt(), 1, 500) : 300;
    else if (v == "apagarlog") apagarRegistros();
    else if (v == "simchuva") {   // simula chuva (modo teste)
      if (!modoTeste)           registrar("comando_ignorado", "simchuva: modo teste desligado");
      else if (etapa != PARADO) registrar("comando_ignorado", "simchuva: ja existe limpeza em andamento");
      else iniciarLimpeza("chuva", tempoChuva, " teste=1 simulado=1");
    }
  }

  if (pegaArg(q, "tm", v) && etapa == PARADO) { tempoManual = valida(v.toInt() * 1000UL); prefs.putULong("tm", tempoManual); cfgLog += " tm=" + v; }
  if (pegaArg(q, "th", v)) { tempoHora  = valida(v.toInt() * 1000UL); prefs.putULong("th", tempoHora); cfgLog += " th=" + v; }
  if (pegaArg(q, "tc", v)) { tempoChuva = valida(v.toInt() * 1000UL); prefs.putULong("tc", tempoChuva); cfgLog += " tc=" + v; }
  bool reajusta = false;   // recalcula a próxima data no fim
  if (pegaArg(q, "ah", v)) { autoHora  = (v == "1"); prefs.putBool("ah", autoHora); cfgLog += " horario_auto=" + v; reajusta = autoHora; }
  if (pegaArg(q, "rp", v)) {
    repeteMeses = constrain(v.toInt(), 0, 12);
    prefs.putInt("rp", repeteMeses);
    cfgLog += repeteMeses ? String(" repetir=a_cada_") + repeteMeses + "_meses" : String(" repetir=todo_dia");
    reajusta = true;
  }
  if (pegaArg(q, "pd", v)) {   // data da próxima limpeza, AAAAMMDD
    long d = v.toInt();
    if (dataValida(d)) {
      proxData = d; diaRef = d % 100;
      prefs.putLong("pd", proxData); prefs.putInt("dr", diaRef);
      cfgLog += " proxima_data=" + dataTxt(d);
      diaUltimoProgramado = -1;   // a nova data pode ser hoje mesmo
      reajusta = true;
    }
  }
  if (pegaArg(q, "ac", v)) { autoChuva = (v == "1"); prefs.putBool("ac", autoChuva); cfgLog += " chuva_auto=" + v; }
  if (pegaArg(q, "cs", v)) { chuvaSol  = (v == "1"); prefs.putBool("cs", chuvaSol); cfgLog += " chuva_10h17h=" + v; }
  if (pegaArg(q, "tx", v)) {   // modo teste (não é salvo)
    modoTeste = (v == "1");
    testeDesde = millis();
    if (modoTeste) chuvaArmada = true;
    cfgLog += " modo_teste_chuva=" + v;
  }

  if (pegaArg(q, "h", v) && pegaArg(q, "m", v2)) {
    int h = v.toInt(), m = v2.toInt();
    if (h >= 0 && h < 24 && m >= 0 && m < 60) {
      horaProg = h; minProg = m;
      prefs.putInt("h", h); prefs.putInt("m", m);
      diaUltimoProgramado = -1;   // novo horário pode valer ainda hoje
      cfgLog += " horario=" + hhmm(h, m);
      reajusta = true;
    }
  }

  if (pegaArg(q, "t", v)) {
    time_t t = (time_t)strtoul(v.c_str(), nullptr, 10);
    if (t > 1700000000) {                      // data válida (depois de 2023)
      // Com hora do NTP, o celular não altera o relógio;
      // sem NTP, usa a hora do celular com milissegundos.
      if (!ntpSincronizado) {
        long ms = pegaArg(q, "ms", v2) ? constrain(v2.toInt(), 0, 999) : 0;
        struct timeval tv = { t, (suseconds_t)(ms * 1000) };
        settimeofday(&tv, nullptr);
      }
      if (pegaArg(q, "tz", v2)) {
        int tz = v2.toInt();
        if (tz >= -840 && tz <= 720 && tz != fusoMin) { fusoMin = tz; prefs.putInt("tz", tz); }
      }
      marcarRelogioOk("celular");
    }
  }

  if (reajusta && repeteMeses > 0) {
    long antes = proxData;
    ajustarProxData();
    if (proxData != antes) cfgLog += " proxima_ajustada=" + dataTxt(proxData);
  }

  if (cfgLog.length()) registrar("config", cfgLog.substring(1));
  origemAtual = "auto";
  publicarAgora = true;   // responde logo com o estado novo
}

// =====================================================================
//  Estado em JSON (o mesmo para o site local e para a internet)
// =====================================================================
String jsonTexto(const String& s) {   // coloca entre aspas, escapando " e \ .
  String r = "\"";
  for (unsigned i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') r += '\\';
    if ((uint8_t)c >= 0x20) r += c;
  }
  return r + "\"";
}

String statusJson() {
  unsigned long dec = tempoDecorrido();
  unsigned long total = totalCiclo();
  if (dec > total) dec = total;
  int prog  = (etapa == PARADO) ? 0 : (int)(dec * 100 / total);
  int resta = (etapa == PARADO) ? 0 : (int)((total - dec + 999) / 1000);
  bool wifiOk = usarInternet && WiFi.status() == WL_CONNECTED;

  String j;
  j.reserve(700);
  j = "{";
  j += "\"b1\":" + String(bomba1 ? "true" : "false");
  j += ",\"b2\":" + String(bomba2 ? "true" : "false");
  j += ",\"etapa\":\"" + String(nomeEtapa()) + "\"";
  j += ",\"chovendo\":" + String(leituraChuva > LIMIAR_CHUVA ? "true" : "false");
  j += ",\"prog\":" + String(prog);
  j += ",\"resta\":" + String(resta);
  j += ",\"tm\":" + String(tempoManual / 1000);
  j += ",\"th\":" + String(tempoHora / 1000);
  j += ",\"tc\":" + String(tempoChuva / 1000);
  j += ",\"autoHora\":" + String(autoHora ? "true" : "false");
  j += ",\"hora\":\"" + hhmm(horaProg, minProg) + "\"";
  j += ",\"rep\":" + String(repeteMeses);
  j += ",\"prox\":\"" + (repeteMeses > 0 ? dataTxt(proxData) : String("")) + "\"";
  j += ",\"autoChuva\":" + String(autoChuva ? "true" : "false");
  j += ",\"chuvaSol\":" + String(chuvaSol ? "true" : "false");
  j += ",\"chuvaEspera\":" + String(chuvaEspera ? "true" : "false");
  j += ",\"esperaRelogio\":" + String(motivoEspera == 1 ? "true" : "false");
  j += ",\"chuvaHoje\":" + String(chuvaJaLimpouHoje() ? "true" : "false");
  j += ",\"teste\":" + String(modoTeste ? "true" : "false");
  j += ",\"testeMin\":" + String(modoTeste ? (unsigned long)((TESTE_DURACAO - (millis() - testeDesde) + 59999) / 60000) : 0UL);
  j += ",\"relogio\":\"" + relogioTxt() + "\"";
  j += ",\"fuso\":" + String(fusoMin);
  j += ",\"ultima\":" + jsonTexto(ultimaTxt);
  j += ",\"ack\":" + String(ultimoAck);
  j += ",\"inet\":" + String(usarInternet ? "true" : "false");
  j += ",\"wifi\":" + jsonTexto(wifiNome);
  j += ",\"wifiSite\":" + String(wifiDoSite ? "true" : "false");
  j += ",\"wifiOk\":" + String(wifiOk ? "true" : "false");
  j += ",\"nuvem\":" + String(mqtt.connected() ? "true" : "false");
  j += ",\"ver\":\"" + String(VERSAO_FW) + "\"";
  j += ",\"ip\":\"" + (wifiOk ? WiFi.localIP().toString() : String("")) + "\"";
  j += ",\"reg\":" + String(fsOk ? "true" : "false");
  j += ",\"regKB\":" + String((unsigned long)((regBytes + 1023) / 1024));
  // Valores que oscilam (a partir de "chuva") ficam no fim e não contam como mudança.
  j += ",\"chuva\":" + String(leituraChuva);
  j += ",\"rssi\":" + String(wifiOk ? WiFi.RSSI() : 0);
  j += "}";
  return j;
}

// =====================================================================
//  Internet: Wi-Fi do local, relógio (NTP) e EMQX (MQTT com TLS)
// =====================================================================
// Chamada a cada sincronização do NTP (cerca de 1 h)
void aoSincronizarNtp(struct timeval* tv) { ntpSincronizado = true; }

void cuidarWifi() {
  if (!usarInternet) return;

  if (WiFi.status() == WL_CONNECTED) {
    if (!wifiDesde) {
      wifiDesde = millis() | 1;
      Serial.printf("Wi-Fi \"%s\" conectado. IP %s, sinal %d dBm\n",
                    wifiNome.c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
      registrar("wifi_on", String("ip=") + WiFi.localIP().toString() + " conexao_ms=" + String(millis() - ultimaTentWifi));
      if (!ntpIniciado) {   // NTP em UTC; o fuso fica em fusoMin
        sntp_set_time_sync_notification_cb(aoSincronizarNtp);
        configTime(0, 0, "pool.ntp.org", "a.st1.ntp.br", "time.google.com");
        ntpIniciado = true;
      }
    }
    return;
  }

  if (wifiDesde) { wifiDesde = 0; Serial.println("Wi-Fi do local caiu."); registrar("wifi_off"); }

  // Intervalo entre tentativas: a busca troca o canal do rádio e afeta a rede própria.
  if (ultimaTentWifi && millis() - ultimaTentWifi < WIFI_RETENTAR) return;
  if (buscaWifiAte && (long)(buscaWifiAte - millis()) > 0) return;  // busca de redes em andamento
  ultimaTentWifi = millis() | 1;
  Serial.printf("Wi-Fi: procurando \"%s\"...\n", wifiNome.c_str());
  WiFi.disconnect();                          // só a estação; a rede própria continua
  WiFi.begin(wifiNome.c_str(), wifiSenha.c_str());
}

// Troca o Wi-Fi da internet (site local). nome vazio = sem internet; padrao = segredos.h.
// A senha não vai para os registros nem para o JSON.
void trocarWifi(const String& nome, const String& senha, bool padrao) {
  if (padrao) {
    prefs.remove("wn"); prefs.remove("ws");
    wifiNome = WIFI_CASA_NOME; wifiSenha = WIFI_CASA_SENHA; wifiDoSite = false;
  } else {
    prefs.putString("wn", nome); prefs.putString("ws", senha);
    wifiNome = nome; wifiSenha = senha; wifiDoSite = true;
  }
  usarInternet = wifiNome.length() > 0;
  registrar("config", String("wifi=") + (usarInternet ? wifiNome : String("(sem internet)")) +
                      (padrao ? " origem=segredos.h" : " origem=site_local"));
  if (mqtt.connected()) mqtt.disconnect();
  WiFi.disconnect();
  ultimaTentWifi = 0;            // tenta a nova rede imediatamente
  buscaWifiAte = 0;
}

const char* explicaMqtt(int estado) {
  switch (estado) {
    case -4: return "o servidor não respondeu a tempo";
    case -3: return "a conexão caiu";
    case -2: return "não conectou: confira MQTT_HOST, a porta 8883 e o certificado";
    case -1: return "desconectado";
    case  2: return "ID de cliente recusado";
    case  3: return "servidor indisponível";
    case  4: return "usuário ou senha errados";
    case  5: return "não autorizado: confira usuário/senha no EMQX (Access Control)";
    default: return "";
  }
}

void aoReceberMqtt(char* topico, byte* dados, unsigned int tam) {
  String q;
  q.reserve(tam);
  for (unsigned int i = 0; i < tam; i++) q += (char)dados[i];
  Serial.printf("Comando pela internet: %s\n", q.c_str());
  aplicar(q, "internet");   // resposta publicada em cuidarPublicacao()
}

void cuidarMqtt() {
  if (!usarInternet) return;

  if (mqtt.connected()) { mqtt.loop(); return; }

  if (mqttEstava) {
    mqttEstava = false;
    Serial.printf("EMQX desconectou (%s).\n", explicaMqtt(mqtt.state()));
    registrar("nuvem_off", String("estado=") + mqtt.state());
    ultimaTentMqtt = millis() | 1;
    esperaMqtt = MQTT_ESPERA_MIN;
  }

  if (!wifiDesde) return;                                     // sem Wi-Fi
  if (etapa != PARADO || bomba1 || bomba2) return;  // conexão bloqueia 1–3 s: não com bomba ligada
  if (!relogioOk && millis() - wifiDesde < 30000) return;     // o TLS exige o relógio certo
  if (ultimaTentMqtt && millis() - ultimaTentMqtt < esperaMqtt) return;
  ultimaTentMqtt = millis() | 1;

  Serial.print("EMQX: conectando... ");
  String id = String("esp32-") + DISPOSITIVO_ID + "-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  // Última vontade (LWT): o broker publica online = "0" se o ESP32 cair.
  unsigned long t0 = millis();
  bool ok = mqtt.connect(id.c_str(), MQTT_USUARIO, MQTT_SENHA,
                         T_ONLINE.c_str(), 1, true, "0", true);
  unsigned long tConexao = millis() - t0;
  if (ok) {
    Serial.println("ok!");
    mqttEstava = true;
    esperaMqtt = MQTT_ESPERA_MIN;
    mqtt.publish(T_ONLINE.c_str(), "1", true);
    mqtt.subscribe(T_CMD.c_str(), 1);
    publicarAgora = true;
    registrar("nuvem_on", String("conexao_ms=") + tConexao);
  } else {
    char erro[100] = "";
    tls.lastError(erro, sizeof(erro));
    Serial.printf("falhou (%d: %s)%s%s. Nova tentativa em %lu s.\n",
                  mqtt.state(), explicaMqtt(mqtt.state()),
                  erro[0] ? " | TLS: " : "", erro, esperaMqtt / 1000);
    registrar("nuvem_falha", String("estado=") + mqtt.state() + " tempo_ms=" + tConexao + (erro[0] ? String(" tls=") + erro : String("")));
    esperaMqtt = (esperaMqtt * 2 > MQTT_ESPERA_MAX) ? MQTT_ESPERA_MAX : esperaMqtt * 2;
  }
}

// Publica o estado quando algo muda (no máx. 1x/s), após um comando e a cada
// PUB_PERIODO, como mensagem retida.
void cuidarPublicacao() {
  if (!mqtt.connected()) return;

  // Registros novos no tópico log (não retido)
  while (filaReg.length()) {
    int fim = filaReg.indexOf('\n');
    if (fim < 0) { filaReg = ""; break; }
    if (!mqtt.publish(T_LOG.c_str(), filaReg.substring(0, fim).c_str())) break;
    filaReg.remove(0, fim + 1);
  }
  if (pedidoHist) { enviarHistorico(pedidoHist); pedidoHist = 0; }

  static unsigned long ultimaPub = 0;
  static String assinaturaPub;
  static int chuvaPub = -9999;

  unsigned long agora = millis();
  unsigned long desde = agora - ultimaPub;
  if (desde < (publicarAgora ? 150UL : 1000UL)) return;

  String j = statusJson();
  String assinatura = j.substring(0, j.lastIndexOf(",\"chuva\":"));
  bool mudou = assinatura != assinaturaPub || abs(leituraChuva - chuvaPub) >= PUB_DIF_CHUVA;
  if (!publicarAgora && !mudou && desde < PUB_PERIODO) return;

  if (mqtt.publish(T_STATUS.c_str(), j.c_str(), true)) {
    ultimaPub = agora;
    assinaturaPub = assinatura;
    chuvaPub = leituraChuva;
    publicarAgora = false;
  }
}

// =====================================================================
//  Página web LOCAL (rede LimpezaSolar): abas e tela de Configurações
// =====================================================================
const char PAGINA[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="pt-BR"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover">
<meta name="theme-color" content="#14110F">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-capable" content="yes">
<title>Limpeza Solar</title>
<script>
/* aplica o tema salvo antes de desenhar a página (sem "piscar") */
(function(){var t=null;try{t=localStorage.getItem('tema')}catch(e){}
 if(!t) t=(window.matchMedia&&matchMedia('(prefers-color-scheme: light)').matches)?'claro':'escuro';
 document.documentElement.setAttribute('data-tema',t);})();
</script>
<style>
:root{
  color-scheme:dark;   /* relógio e menus nativos também escuros */
  /* tema escuro "Solar" */
  --bg:#14110F;   /* fundo   */
  --tx:#F3EEE8;   /* texto   */
  --ok:#F5A524;   /* ligado / destaque (âmbar) */
  --no:#E5484D;   /* alerta  */
  --on:#3DD68C;   /* conectado / online (bolinha verde) */
  --linha:rgba(243,238,232,.12);
  --suave:rgba(243,238,232,.05);
  --sel:rgba(243,238,232,.16);
  --mudo:rgba(243,238,232,.60);
  --bolinha:#F3EEE8;      /* bolinha do interruptor */
  --sobreOk:#14110F;      /* texto em cima do destaque */
  --sobreNo:#F3EEE8;      /* texto em cima do vermelho */
  --gap:12px;
}
/* ---------- tema claro: mesmo layout do Solar, cores do Minimal ---------- */
html[data-tema="claro"]{
  color-scheme:light;
  --bg:#FFFFFF; --tx:#111111; --ok:#2563EB; --no:#E11D48; --on:#16A34A;
  --linha:rgba(17,17,17,.10);
  --suave:rgba(17,17,17,.035);
  --sel:#FFFFFF;
  --mudo:rgba(17,17,17,.55);
  --bolinha:#FFFFFF; --sobreOk:#FFFFFF; --sobreNo:#FFFFFF;
}
html[data-tema="claro"] .tabs button.sel,
html[data-tema="claro"] .seg button.sel{box-shadow:0 1px 3px rgba(17,17,17,.16)}
body,.topo,.rodape,.box,.chip,.tabs,.seg,input{transition:background-color .25s,color .25s,border-color .25s}
*{box-sizing:border-box;margin:0;padding:0;-webkit-tap-highlight-color:transparent}
html{-webkit-text-size-adjust:100%;text-size-adjust:100%;
  touch-action:pan-y;              /* bloqueia zoom de pinça e de dois toques */
  overscroll-behavior-y:none}      /* sem "puxar para recarregar" sem querer */
body,button{-webkit-user-select:none;user-select:none;-webkit-touch-callout:none}  /* sem selecionar texto ao segurar */
input{-webkit-user-select:auto;user-select:auto}
body{font-family:system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--tx);
  font-size:16px;line-height:1.35;overscroll-behavior-y:none}
button,input{font:inherit;color:inherit;touch-action:manipulation}
.app{max-width:560px;margin:0 auto;padding:0 16px calc(100px + env(safe-area-inset-bottom))}

/* ---------- topo fixo ---------- */
.topo{position:sticky;top:0;z-index:5;background:var(--bg);padding:calc(14px + env(safe-area-inset-top)) 0 12px}
.cab{display:flex;justify-content:space-between;align-items:center;margin-bottom:12px}
h1{font-size:clamp(19px,5.5vw,22px);font-weight:700}
.con{display:flex;align-items:center;gap:6px;font-size:13px;color:var(--mudo)}
.dot{width:8px;height:8px;border-radius:50%;background:var(--on)}
.off .dot{background:var(--no)}
.dir{display:flex;align-items:center;gap:10px}
.tema{display:grid;place-items:center;width:40px;height:40px;border-radius:50%;border:1px solid var(--linha);
  background:var(--suave);color:var(--tx);cursor:pointer}
.tema svg{width:20px;height:20px}
.tema .lua{display:none}
.cfgBtn svg{width:21px;height:21px}
/* ---------- tela de Configurações ---------- */
.cfgTela{position:fixed;inset:0;z-index:15;display:grid;place-items:center;padding:16px;background:rgba(0,0,0,.6)}
.cfgTela .box{background:var(--bg);width:100%;max-width:440px;max-height:90vh;overflow:auto;padding:20px}
.cfgCab{display:flex;align-items:center;justify-content:space-between;margin-bottom:6px}
.cfgCab h2{font-size:20px}
.cfgSec{margin-top:16px}
.cfgSec .seg{margin-top:4px}
.cfgLin{display:flex;justify-content:space-between;gap:12px;padding:9px 0;border-bottom:1px solid var(--linha);font-size:15px}
.cfgLin:last-child{border-bottom:0}
.cfgLin span:first-child{color:var(--mudo)}
.cfgLin span:last-child{text-align:right;font-weight:600;word-break:break-word}
.cfgLin .bom{color:var(--on)} .cfgLin .ruim{color:var(--no)}
.wfLista{display:grid;gap:6px;margin-top:8px;max-height:260px;overflow:auto}
.wfRede{display:flex;justify-content:space-between;align-items:center;gap:10px;min-height:48px;padding:0 12px;border:1px solid var(--linha);
  border-radius:12px;background:var(--suave);color:var(--tx);font:inherit;font-size:15px;text-align:left;cursor:pointer}
.wfRede.atual{border-color:var(--on)}
.wfRede small{color:var(--mudo);font-size:12px;white-space:nowrap}
.wfCampo{display:block;margin-top:12px}
.wfCampo .rot{display:block;margin-bottom:4px}
.wfCampo input{width:100%;box-sizing:border-box;min-height:50px;padding:0 14px;border:1px solid var(--linha);border-radius:12px;
  background:var(--bg);color:var(--tx);font:inherit;font-size:16px}
.wfCampo input:disabled{opacity:.6}
.wfSenha{display:flex;gap:8px;align-items:center}
.wfSenha input{flex:1;min-width:0}
.wfLink{background:none;border:0;color:var(--mudo);text-decoration:underline;font:inherit;font-size:14px;cursor:pointer;min-height:44px;padding:0 4px}

html[data-tema="claro"] .tema .sol{display:none}
html[data-tema="claro"] .tema .lua{display:block}
.chips{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin-bottom:12px}
.chip{background:var(--suave);border:1px solid var(--linha);border-radius:12px;padding:10px 12px;min-width:0}
.tabs{display:grid;grid-template-columns:repeat(3,1fr);gap:4px;padding:4px;border-radius:12px;background:var(--linha)}
.tabs button{border:0;border-radius:9px;min-height:42px;font-size:14px;font-weight:600;background:transparent;color:var(--mudo);cursor:pointer}
.tabs button.sel{background:var(--sel);color:var(--tx)}

/* ---------- abas ---------- */
.aba{display:none;gap:var(--gap);padding-top:4px}
.aba.ativa{display:grid;animation:entra .18s ease}
@keyframes entra{from{opacity:0;transform:translateY(4px)}to{opacity:1;transform:none}}

/* ---------- blocos ---------- */
.box{background:var(--suave);border:1px solid var(--linha);border-radius:16px;padding:16px}
.rot{font-size:12px;font-weight:600;color:var(--mudo);text-transform:uppercase;letter-spacing:.05em;margin-bottom:6px}
.val{font-size:17px;font-weight:700;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.val.ok{color:var(--ok)} .val.no{color:var(--no)}
.sub{display:block;font-size:13px;color:var(--mudo);margin-top:3px}
.dica{font-size:13px;color:var(--mudo);margin-top:12px;text-align:center}

.btn{display:block;width:100%;min-height:56px;border:0;border-radius:14px;padding:14px;font-size:17px;font-weight:700;cursor:pointer;transition:transform .1s,opacity .2s,background .2s,color .2s}
.btn:active{transform:scale(.98)}
.prim{background:var(--ok);color:var(--sobreOk)}
.prim:disabled{opacity:.5;cursor:default}

.seg{display:grid;grid-template-columns:1fr 1fr;gap:4px;padding:4px;border-radius:12px;background:var(--linha)}
.seg button{border:0;border-radius:9px;min-height:48px;font-size:16px;font-weight:600;background:transparent;color:var(--mudo);cursor:pointer}
.seg button.sel{background:var(--sel);color:var(--tx)}
.seg button:disabled{cursor:default}
.seg.trava{opacity:.5}
.modo{margin-top:14px}
.modo .rot{margin-bottom:8px}

.barra{height:6px;border-radius:6px;background:var(--linha);margin-top:14px;overflow:hidden}
.barra i{display:block;height:100%;width:0;background:var(--ok);transition:width .6s linear}

/* linha inteira clicável com interruptor */
button.item{display:flex;align-items:center;justify-content:space-between;gap:14px;width:100%;
  text-align:left;background:none;border:0;padding:0;cursor:pointer}
button.box{background:var(--suave);border:1px solid var(--linha);padding:16px;min-height:76px}
@media (hover:none){button.item:active{opacity:.8}}
.item b{display:block;font-size:17px}
.item>span:first-child{min-width:0}
.sw{position:relative;flex-shrink:0;width:60px;height:36px;border-radius:36px;background:var(--linha);transition:background .2s}
.sw::after{content:"";position:absolute;top:4px;left:4px;width:28px;height:28px;border-radius:50%;background:var(--bolinha);
  box-shadow:0 1px 3px rgba(0,0,0,.35);transition:transform .2s}
.sw.on{background:var(--ok)} .sw.on::after{transform:translateX(24px)}

/* seletor de horário próprio (o relógio nativo do Android cortava o botão "Definir") */
.hora{display:flex;align-items:flex-start;justify-content:center;gap:10px;margin-top:14px}
.campo{display:flex;flex-direction:column;align-items:center;gap:6px;font-size:12px;color:var(--mudo)}
.hora select{-webkit-appearance:none;appearance:none;width:104px;min-height:62px;padding:0 8px;
  font:inherit;font-size:30px;font-weight:700;color:var(--tx);text-align:center;text-align-last:center;
  background:var(--bg);border:1px solid var(--linha);border-radius:12px;cursor:pointer}
.hora select:focus{outline:2px solid var(--ok);outline-offset:1px}
.hora .dois{font-size:30px;font-weight:700;line-height:62px}
.rep{display:flex;flex-direction:column;gap:10px}
.rep select,.rep input{-webkit-appearance:none;appearance:none;width:100%;box-sizing:border-box;min-height:50px;padding:0 14px;
  font:inherit;font-size:17px;font-weight:600;color:var(--tx);background-color:var(--bg);border:1px solid var(--linha);border-radius:12px}
.rep select{cursor:pointer;padding-right:40px;background-repeat:no-repeat;background-size:6px 6px;
  background-image:linear-gradient(45deg,transparent 50%,var(--mudo) 50%),linear-gradient(135deg,var(--mudo) 50%,transparent 50%);
  background-position:calc(100% - 24px) 50%,calc(100% - 18px) 50%}
.rep select:focus,.rep input:focus{outline:2px solid var(--ok);outline-offset:1px}
.rep label{display:flex;flex-direction:column;gap:6px;font-size:12px;color:var(--mudo)}

/* ---------- botão PARAR sempre visível ---------- */
.rodape{position:fixed;left:0;right:0;bottom:0;z-index:6;background:var(--bg);border-top:1px solid var(--linha);
  padding:12px 16px calc(12px + env(safe-area-inset-bottom))}
.rodape .btn{max-width:528px;margin:0 auto}
.parar{background:transparent;color:var(--no);border:1.5px solid var(--no)}
.parar.ativo{background:var(--no);color:var(--sobreNo)}
.nota{font-size:12px;color:var(--mudo);text-align:center;padding:4px 0}

/* telas grandes (tablet/PC) */
[hidden]{display:none!important}
/* ---------- aviso de sol forte (choque térmico) ---------- */
.alerta{color:var(--no)}
.item b.menor{font-size:16px}
.modal{position:fixed;inset:0;z-index:20;display:grid;place-items:center;padding:16px;background:rgba(0,0,0,.6)}
.modal .box{background:var(--bg);width:100%;max-width:420px;padding:20px}
.modal h2{display:flex;align-items:center;gap:8px;font-size:19px;color:var(--no);margin-bottom:10px}
.modal h2 svg{width:24px;height:24px;flex-shrink:0}
.modal p{font-size:15px;line-height:1.45}
.modal p+p{margin-top:8px;color:var(--mudo)}
.modal .acoes{display:grid;gap:8px;margin-top:18px}
.perigo{background:var(--no);color:var(--sobreNo)}
.sec{background:transparent;border:1px solid var(--linha)}
.tabs{grid-template-columns:repeat(4,1fr)!important}
.tabs button{font-size:13px!important}
/* ---------- aba Registros ---------- */
a.btn{text-align:center;text-decoration:none;color:inherit}
a.btn.prim{color:var(--sobreOk)}
.acoes2{display:grid;gap:8px;margin-top:12px}
.lista{display:grid;gap:6px;margin-top:10px;max-height:460px;overflow:auto}
.ev{display:grid;grid-template-columns:auto 1fr;gap:1px 10px;padding:8px 10px;border-radius:10px;
  background:var(--bg);border:1px solid var(--linha);font-size:13px;-webkit-user-select:text;user-select:text}
.ev .q{grid-row:span 2;color:var(--mudo);font-size:12px;line-height:1.3;white-space:pre;font-variant-numeric:tabular-nums}
.ev b{font-size:14px}
.ev .d{color:var(--mudo);word-break:break-word}
.ev.bom b{color:var(--on)} .ev.ruim b{color:var(--no)}
.selo{font-size:12px;font-weight:700}
/* acionamentos (aba Registros) */
.filtroAc{display:flex;flex-wrap:wrap;gap:6px;margin-top:12px}
.filtroAc button{border:1px solid var(--linha);background:transparent;color:var(--tx);border-radius:999px;min-height:36px;padding:0 12px;
  font:inherit;font-size:13px;cursor:pointer}
.filtroAc button.sel{background:var(--sel);border-color:var(--mudo);font-weight:700}
.filtroAc button.ruim{color:var(--no)}
.ac{--av:#F5A524;--cor:var(--on);display:grid;gap:4px;padding:10px 12px;border-radius:12px;background:var(--bg);
  border:1px solid var(--linha);border-left:4px solid var(--cor);font-size:13px;-webkit-user-select:text;user-select:text}
html[data-tema="claro"] .ac{--av:#B45309}
.ac.atencao{--cor:var(--no)} .ac.interrompida,.ac.andamento{--cor:var(--av)}
.acTopo{display:flex;justify-content:space-between;gap:8px;align-items:baseline}
.ac .selo{color:var(--cor)}
.ac .q{color:var(--mudo);font-size:12px;font-variant-numeric:tabular-nums}
.ac b{font-size:15px}
.ac .grp{color:var(--mudo);font-size:12px}
.ac p{margin:2px 0 0;line-height:1.4}
.ac ul{margin:4px 0 0;padding:0;list-style:none;display:grid;gap:3px}
.ac li{position:relative;padding-left:20px;line-height:1.35;color:var(--mudo)}
.ac li::before{position:absolute;left:0;font-weight:700}
.ac li.ok::before{content:"✓";color:var(--on)}
.ac li.erro{color:var(--tx)} .ac li.erro::before{content:"✗";color:var(--no)}
.ac li.info::before{content:"i";color:var(--av);left:4px}
.metricas{display:grid;grid-template-columns:repeat(4,1fr);gap:6px;margin:8px 0;text-align:center}
.metricas b{display:block;font-size:20px;font-variant-numeric:tabular-nums}
.metricas span{font-size:11px;color:var(--mudo)}
@media (min-width:720px){
  .app{max-width:720px}
  .aba.ativa{grid-template-columns:1fr 1fr}
  .larga{grid-column:1/-1}
  .rodape .btn{max-width:688px}
}
/* celulares bem pequenos */
@media (max-width:340px){
  :root{--gap:10px}
  .box,button.box{padding:14px}
  .item b{font-size:16px}
  .tabs button{font-size:13px}
}
/* celular deitado */
@media (max-height:480px) and (orientation:landscape){
  .topo{position:static}
}
@media (prefers-reduced-motion:reduce){*{animation:none!important;transition:none!important}}
</style></head><body>

<div class="app">
  <div class="topo">
    <div class="cab">
      <h1>Limpeza solar</h1>
      <div class="dir">
        <span id="con" class="con"><span class="dot"></span><span id="contx">Conectado</span></span>
        <button class="tema cfgBtn" onclick="abreCfg()" aria-label="Configurações (tema e rede)"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.7 1.7 0 0 0 .3 1.8l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.7 1.7 0 0 0-1.8-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.1a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.8.3l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1a1.7 1.7 0 0 0 .3-1.8 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.1a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.8l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.7 1.7 0 0 0 1.8.3H9a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.7 1.7 0 0 0 1 1.5 1.7 1.7 0 0 0 1.8-.3l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.7 1.7 0 0 0-.3 1.8V9a1.7 1.7 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.7 1.7 0 0 0-1.5 1z"/></svg></button>
      </div>
    </div>
    <div class="chips">
      <div class="chip"><div class="rot">Ciclo</div><div id="etapa" class="val">—</div><span id="etapaS" class="sub">aguardando</span></div>
      <div class="chip"><div class="rot">Chuva</div><div id="chuva" class="val">—</div><span id="chuvaS" class="sub">sensor</span></div>
    </div>
    <nav class="tabs" role="tablist">
      <button id="tab0" role="tab" onclick="aba(0)">Limpeza</button>
      <button id="tab1" role="tab" onclick="aba(1)">Automático</button>
      <button id="tab2" role="tab" onclick="aba(2)">Manual</button>
      <button id="tab3" role="tab" onclick="aba(3)">Registros</button>
    </nav>
  </div>

  <!-- ABA 1: LIMPEZA -->
  <section id="aba0" class="aba" role="tabpanel">
    <div class="box">
      <div class="rot">Tempo de cada bomba</div>
      <div id="segm" class="seg" role="radiogroup" aria-label="Tempo da limpeza manual">
        <button id="m5"  role="radio" onclick="tempo('m',5)">5 s</button>
        <button id="m10" role="radio" onclick="tempo('m',10)">10 s</button>
      </div>
      <div id="dicam" class="dica"></div>
    </div>
    <div class="box">
      <button id="limpar" class="btn prim" onclick="limpar()">Iniciar limpeza</button>
      <div class="barra"><i id="prog"></i></div>
      <div id="ultima" class="dica"></div>
    </div>
  </section>

  <!-- ABA 2: AUTOMÁTICO -->
  <section id="aba1" class="aba" role="tabpanel">
    <div class="box">
      <button class="item" onclick="autoTg('autoHora','ah','ah')">
        <span><b>Horário programado</b><span class="sub">Limpa no horário e na repetição abaixo</span></span>
        <span id="ah" class="sw" role="switch" aria-label="Horário programado"></span>
      </button>
      <div class="hora">
        <label class="campo"><select id="hh" aria-label="Hora da limpeza" onchange="mudaHora()"></select>hora</label>
        <span class="dois">:</span>
        <label class="campo"><select id="mm" aria-label="Minuto da limpeza" onchange="mudaHora()"></select>minuto</label>
      </div>
      <span id="relogio" class="sub" style="text-align:center;margin-top:10px"></span>
      <span id="avisoHora" class="sub alerta" style="text-align:center" hidden>⚠ Horário de sol forte (10h–17h): risco de choque térmico na placa</span>
      <div class="modo rep">
        <div class="rot">Repetir</div>
        <select id="rp" aria-label="Repetir a limpeza programada" onchange="mudaRep()"></select>
        <label id="pdBox" hidden>Data da próxima limpeza<input id="pd" type="date" onchange="mudaRep()"></label>
        <div id="repS" class="dica" style="margin-top:2px"></div>
      </div>
      <div class="modo">
        <div class="rot">Tempo de cada bomba</div>
        <div id="segh" class="seg" role="radiogroup" aria-label="Tempo da limpeza programada">
          <button id="h5"  role="radio" onclick="tempo('h',5)">5 s</button>
          <button id="h10" role="radio" onclick="tempo('h',10)">10 s</button>
        </div>
        <div id="dicah" class="dica"></div>
      </div>
    </div>
    <div class="box">
      <button class="item" onclick="autoTg('autoChuva','ac','ac')">
        <span><b>Quando chover</b>
          <span class="sub">Após 10 s de chuva · no máx. 1x por dia</span>
          <span id="chuvaN" class="sub"></span></span>
        <span id="ac" class="sw" role="switch" aria-label="Limpar quando chover"></span>
      </button>
      <div class="modo">
        <button class="item" onclick="tgChuvaSol()">
          <span><b class="menor">Permitir entre 10h e 17h</b>
            <span id="csS" class="sub"></span></span>
          <span id="cs" class="sw" role="switch" aria-label="Permitir limpeza por chuva entre 10h e 17h"></span>
        </button>
      </div>
      <div class="modo">
        <div class="rot">Tempo de cada bomba</div>
        <div id="segc" class="seg" role="radiogroup" aria-label="Tempo da limpeza por chuva">
          <button id="c5"  role="radio" onclick="tempo('c',5)">5 s</button>
          <button id="c10" role="radio" onclick="tempo('c',10)">10 s</button>
        </div>
        <div id="dicac" class="dica"></div>
      </div>
    </div>
  </section>

  <!-- ABA 3: MANUAL -->
  <section id="aba2" class="aba" role="tabpanel">
    <button class="box item" onclick="tg(1)">
      <span><b>Bomba 1</b><span class="sub">Detergente · <span id="t1">desligada</span></span></span>
      <span id="b1" class="sw" role="switch" aria-label="Bomba 1"></span>
    </button>
    <button class="box item" onclick="tg(2)">
      <span><b>Bomba 2</b><span class="sub">Água · <span id="t2">desligada</span></span></span>
      <span id="b2" class="sw" role="switch" aria-label="Bomba 2"></span>
    </button>
    <div class="nota larga">Só uma bomba liga por vez · cada uma desliga sozinha após 60 s</div>
    <div id="rede" class="nota larga"></div>
  </section>

  <!-- ABA 4: REGISTROS (testes) -->
  <section id="aba3" class="aba" role="tabpanel">
    <div class="box larga">
      <div class="rot">Registros para os testes</div>
      <span class="sub">Cada limpeza (com o tempo medido de cada etapa), chuva, comando, conexão e queda fica gravada no ESP32 com data e hora.</span>
      <span id="regInfo" class="sub"></span>
      <div class="acoes2">
        <a class="btn prim" href="/registros.csv" download>Baixar todos os registros (CSV)</a>
        <button class="btn sec" onclick="baixaAcionamentos()">Baixar acionamentos (CSV)</button>
        <button class="btn sec" onclick="apagaReg()">Apagar registros</button>
      </div>
    </div>
    <div class="box larga">
      <div class="rot">Acionamentos e últimos eventos</div>
            <div id="vistaRegSeg" class="seg" role="radiogroup" aria-label="Como mostrar os registros" style="margin-top:12px">
        <button id="vAc" class="sel" role="radio" aria-checked="true" onclick="vistaReg('ac')">Acionamentos</button>
        <button id="vEv" role="radio" aria-checked="false" onclick="vistaReg('ev')">Todos os eventos</button>
      </div>
      <div id="acBox">
        <span class="sub" style="display:block;margin-top:10px">Cada limpeza ou bomba ligada, separada pelo modo de acionamento, com a explicação de como foi acionada e a conferência do que o ESP32 fez (✓ certo · ✗ errado · i informação).</span>
        <div id="filtrosAc" class="filtroAc" role="group" aria-label="Filtrar por modo"></div>
        <span id="resumoAc" class="sub" style="display:block;margin-top:8px"></span>
        <div id="acion" class="lista"></div>
      </div>
      <div id="lista" class="lista" hidden><span class="sub">Carregando…</span></div>
    </div>
  </section>
</div>

<div id="cfgTela" class="cfgTela" role="dialog" aria-modal="true" aria-labelledby="cfgTit" hidden>
  <div class="box">
    <div class="cfgCab"><h2 id="cfgTit">Configurações</h2>
      <button class="tema" onclick="fechaCfg()" aria-label="Fechar configurações"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M6 6l12 12M18 6L6 18"/></svg></button></div>
    <div class="cfgSec">
      <div class="rot">Aparência</div>
      <div class="seg" role="radiogroup" aria-label="Tema">
        <button id="tEsc" role="radio" onclick="poeTema('escuro')">Escuro</button>
        <button id="tCla" role="radio" onclick="poeTema('claro')">Claro</button>
      </div>
    </div>
    <div class="cfgSec">
      <div class="rot">Rede do ESP32 (internet)</div>
      <div class="cfgLin"><span>Wi-Fi</span><span id="cWifi">—</span></div>
      <div class="cfgLin"><span>Escolhida</span><span id="cOrig">—</span></div>
      <div class="cfgLin"><span>Situação</span><span id="cEstado">—</span></div>
      <div class="cfgLin"><span>Sinal</span><span id="cSinal">—</span></div>
      <div class="cfgLin"><span>IP na rede</span><span id="cIp">—</span></div>
      <div class="cfgLin"><span>Acesso pela internet</span><span id="cNuvem">—</span></div>
    </div>
    <div class="cfgSec">
      <div class="rot">ESP32</div>
      <div class="cfgLin"><span>Rede própria</span><span>LimpezaSolar · 192.168.4.1</span></div>
      <div class="cfgLin"><span>Relógio</span><span id="cRel">—</span></div>
      <div class="cfgLin"><span>Firmware</span><span id="cVer">—</span></div>
    </div>
    <div class="cfgSec">
      <div class="rot">Trocar o Wi-Fi da internet</div>
      <button id="wfBusca" class="btn sec" onclick="buscaRedes()">Procurar redes</button>
      <div id="wfLista" class="wfLista"></div>
      <label class="wfCampo"><span class="rot">Nome da rede</span>
        <input id="wfNome" maxlength="32" autocomplete="off" autocapitalize="off" autocorrect="off" spellcheck="false" placeholder="toque numa rede ou digite"></label>
      <label class="wfCampo"><span class="rot">Senha</span>
        <span class="wfSenha"><input id="wfSenha" type="password" maxlength="63" autocomplete="off" autocapitalize="off" spellcheck="false">
        <button type="button" id="wfOlho" class="wfLink" onclick="olhoSenha()" aria-label="Mostrar senha">Mostrar</button></span></label>
      <button id="wfSalvar" class="btn prim" style="margin-top:12px" onclick="salvaWifi()">Salvar e conectar</button>
      <span id="wfMsg" class="sub" role="status" style="display:block;margin-top:8px"></span>
      <button type="button" class="wfLink" onclick="padraoWifi()">Voltar para a rede do segredos.h</button>
      <span class="sub" style="display:block">Só aparecem redes de 2,4 GHz (o ESP32 não usa 5 GHz). Ao trocar, o celular pode sair da LimpezaSolar por alguns segundos.</span>
    </div>
  </div>
</div>

<div id="modal" class="modal" role="alertdialog" aria-modal="true" aria-labelledby="mTit" aria-describedby="mTxt" hidden>
  <div class="box">
    <h2><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M10.3 3.9 1.8 18a2 2 0 0 0 1.7 3h17a2 2 0 0 0 1.7-3L13.7 3.9a2 2 0 0 0-3.4 0z"/><path d="M12 9v4M12 17h.01"/></svg><span id="mTit"></span></h2>
    <p id="mTxt"></p>
    <p id="mObs">Prefira limpar antes das 10h ou depois das 17h.</p>
    <div class="acoes">
      <button id="mNao" class="btn prim">Cancelar</button>
      <button id="mSim" class="btn perigo"></button>
    </div>
  </div>
</div>

<div class="rodape"><button id="parar" class="btn parar" onclick="cmd('parar')">Parar tudo</button></div>

<script>
const $=id=>document.getElementById(id);
let est={};
function liga(id,on){ $(id).classList.toggle('on',!!on); $(id).setAttribute('aria-checked',!!on); }
function aba(i){
  for(let k=0;k<4;k++){
    $('aba'+k).classList.toggle('ativa',k===i);
    $('tab'+k).classList.toggle('sel',k===i);
    $('tab'+k).setAttribute('aria-selected',k===i);
  }
  try{localStorage.setItem('aba',i)}catch(e){}
  if(i===3) carregaReg();
  window.scrollTo(0,0);
}
function textoRede(s){
  if(!s.inet) return 'Internet desligada (Wi-Fi do local não configurado)';
  if(!s.wifiOk) return 'Procurando o Wi-Fi "'+s.wifi+'"…';
  return 'Wi-Fi "'+s.wifi+'" ('+s.rssi+' dBm) · '+(s.nuvem?'acesso pela internet ativo':'conectando à nuvem…');
}
function pinta(s){
  est=s;
  const rodando=s.etapa!=='Parado';
  $('etapa').textContent=s.etapa;
  $('etapaS').textContent=rodando?'faltam '+s.resta+' s':'aguardando';
  $('etapa').className='val'+(rodando?' ok':'');
  $('chuva').textContent=s.chovendo?'Molhado':'Seco';
  $('chuva').className='val'+(s.chovendo?' no':'');
  $('chuvaS').textContent='leitura '+s.chuva;

  pintaSeg('m',s.tm,rodando);
  pintaSeg('h',s.th,false);
  pintaSeg('c',s.tc,false);
  $('limpar').disabled=rodando;
  $('limpar').textContent=rodando?'Limpando… '+s.resta+' s':'Iniciar limpeza';
  $('prog').style.width=s.prog+'%';
  $('ultima').textContent=s.ultima?'Última limpeza: '+s.ultima:'';

  liga('ah',s.autoHora); liga('ac',s.autoChuva); pintaChuvaSol();
  if(document.activeElement!==$('hh')&&document.activeElement!==$('mm')&&$('modal').hidden){
    const p=s.hora.split(':'); $('hh').value=p[0]; $('mm').value=p[1];
  }
  $('relogio').textContent=s.relogio?'Relógio do ESP32: '+s.relogio:'Relógio não acertado — mantenha esta página aberta';
  $('relogio').style.color=s.relogio?'':'var(--no)';
  notaHora();
  $('chuvaN').textContent='Leitura agora: '+s.chuva+(s.chuvaHoje?' · já limpou por chuva hoje':'');

  [1,2].forEach(n=>{ liga('b'+n,s['b'+n]); $('t'+n).textContent=s['b'+n]?'ligada':'desligada'; });
  $('parar').classList.toggle('ativo',rodando||s.b1||s.b2);
  $('regInfo').textContent=textoRegInfo(s);
  $('rede').textContent=textoRede(s);
  if(!$('cfgTela').hidden) pintaCfg();
  acompanhaWifi(s);
}
/* ---- comunicação com o ESP32 ----
   O ESP32 atende um pedido por vez. Para a tela não "pular":
   - nunca manda um pedido de status em cima do outro;
   - depois de um toque, ignora respostas antigas que chegam atrasadas;
   - a tela muda na hora do toque (sem esperar o ESP32 responder);
   - só mostra "Sem conexão" depois de 3 falhas seguidas. */
let ocupado=false, pendente=false, versao=0, falhas=0;
function req(url){
  const c=new AbortController(), t=setTimeout(()=>c.abort(),4000);
  return fetch(url,{signal:c.signal,cache:'no-store'}).finally(()=>clearTimeout(t));
}
function online(ok){
  falhas=ok?0:falhas+1;
  const on=falhas<3;
  $('con').classList.toggle('off',!on);
  $('contx').textContent=on?'Conectado':'Sem conexão';
}
function atualiza(){
  if(ocupado){ pendente=true; return; }
  ocupado=true; const v=versao;
  req('/status').then(r=>r.json())
    .then(s=>{ if(v===versao) pinta(s); online(true); })
    .catch(()=>online(false))
    .finally(()=>{ ocupado=false; if(pendente){ pendente=false; atualiza(); } });
}
function envia(url){
  versao++;                                   // descarta status antigos
  req(url).then(()=>online(true)).catch(()=>online(false)).finally(atualiza);
}
function cmd(a){ envia('/cmd?a='+a); }
function cfg(q){ envia('/cfg?'+q); }
function tg(n){
  const on=!est['b'+n];
  if(on) comAvisoSol('Ligar a bomba '+n,()=>trocaBomba(n,true));   // desligar nunca pergunta
  else trocaBomba(n,false);
}
function trocaBomba(n,on){
  const k='b'+n, o='b'+(3-n);
  if(on&&est[o]){ est[o]=false; liga(o,false); $('t'+(3-n)).textContent='desligada'; }   // uma bomba por vez
  est[k]=on; liga(k,on); $('t'+n).textContent=on?'ligada':'desligada';   // muda na hora
  $('parar').classList.toggle('ativo',est.b1||est.b2||est.etapa!=='Parado');
  cmd(k+(on?'on':'off'));
}
/* seletor de tempo de cada modo: m = manual, h = horário, c = chuva */
function textoCiclo(t){ return 'Ciclo total '+(t*2+15)+' s · detergente '+t+' s · pausa 15 s · água '+t+' s'; }
function pintaSeg(m,t,trava){
  [5,10].forEach(x=>{
    const b=$(m+x), sel=t===x;
    b.classList.toggle('sel',sel); b.setAttribute('aria-checked',sel); b.disabled=trava;
  });
  $('seg'+m).classList.toggle('trava',trava);
  $('dica'+m).textContent=textoCiclo(t);
}
function tempo(m,t){
  const k='t'+m;
  if(est[k]===t) return;
  if(m==='m'&&est.etapa!=='Parado') return;
  est[k]=t; pintaSeg(m,t,false);                // muda na hora
  cfg(k+'='+t);
}
function autoTg(campo,id,chave){
  est[campo]=!est[campo]; liga(id,est[campo]); notaHora();
  cfg(chave+'='+(est[campo]?1:0));
}
function mudaHora(){
  const h=+$('hh').value, m=+$('mm').value;
  document.activeElement.blur();
  const aplica=()=>{ est.hora=dd(h)+':'+dd(m); cfg('h='+h+'&m='+m); notaHora(); };
  if(solForte(h+m/60))
    perguntaSol('Horário de sol forte',
      'A limpeza programada para '+dd(h)+':'+dd(m)+' cai no período mais quente do dia. '+TXT_SOL,
      'Usar este horário', aplica,
      ()=>{ const p=(est.hora||'06:00').split(':'); $('hh').value=p[0]; $('mm').value=p[1]; });   // volta ao anterior
  else aplica();
}

/* ---- aviso de choque térmico: limpar entre 10h e 17h ----
   Usa o relógio do ESP32 (horário do local da placa); se ele ainda não acertou, o deste aparelho.
   Depois de confirmar, não pergunta de novo por 10 min (para testar as bombas sem ficar repetindo). */
const SOL_INI=10, SOL_FIM=17, SOL_PAUSA=10*60000;
const TXT_SOL='Nesse horário a placa costuma estar muito quente. Água fria no vidro quente pode causar choque térmico '+
  '(microfissuras no vidro e nas células) e deixar manchas, porque a água evapora rápido demais.';
const dd=n=>String(n).padStart(2,'0');
let solOkAte=0, aoCancelar=null;
function horaAgora(){
  if(est.relogio){ const p=est.relogio.split(':'); return {h:+p[0],m:+p[1]}; }
  const d=new Date(); return {h:d.getHours(),m:d.getMinutes()};
}
function solForte(h){ return h>=SOL_INI && h<SOL_FIM; }
function perguntaSol(titulo,texto,botao,seguir,cancelar,obs){
  $('mTit').textContent=titulo; $('mTxt').textContent=texto; $('mSim').textContent=botao;
  $('mObs').textContent=obs===undefined?'Prefira limpar antes das 10h ou depois das 17h.':obs;
  aoCancelar=cancelar||null;
  $('mSim').onclick=()=>{ fechaSol(); seguir(); };
  $('mNao').onclick=()=>{ fechaSol(); if(aoCancelar) aoCancelar(); };
  $('modal').hidden=false; $('mNao').focus();
}
function fechaSol(){ $('modal').hidden=true; }
function comAvisoSol(oque,acao){
  const a=horaAgora();
  if(!solForte(a.h+a.m/60) || Date.now()<solOkAte){ acao(); return; }
  perguntaSol('Sol forte: risco de choque térmico',
    'Agora são '+dd(a.h)+':'+dd(a.m)+' no local da placa. '+TXT_SOL,
    oque+' mesmo assim', ()=>{ solOkAte=Date.now()+SOL_PAUSA; acao(); });
}
function limpar(){ comAvisoSol('Limpar',()=>cmd('limpar')); }
/* chuva entre 10h e 17h: a decisão fica no ESP32 (opção cs); aqui só o interruptor */
function pintaChuvaSol(){
  liga('cs',est.chuvaSol);
  $('csS').textContent=est.chuvaEspera?(est.esperaRelogio?'Chovendo agora: esperando o relógio do ESP32 acertar':'Chovendo agora: a limpeza espera passar das 17h')
    :est.chuvaSol?'Ligado: a chuva dispara a limpeza a qualquer hora'
    :'Desligado: entre 10h e 17h a chuva não dispara a limpeza';
  $('csS').classList.toggle('alerta',!!est.chuvaEspera);
}
function tgChuvaSol(){
  const troca=()=>{ est.chuvaSol=!est.chuvaSol; pintaChuvaSol(); cfg('cs='+(est.chuvaSol?1:0)); };
  if(est.chuvaSol){ troca(); return; }   // desligar nunca pergunta
  perguntaSol('Chuva com sol forte',
    'Quando a chuva começa entre 10h e 17h, a placa ainda pode estar muito quente. Água fria no vidro quente pode causar '+
    'choque térmico (microfissuras no vidro e nas células).',
    'Permitir mesmo assim', troca);
}
function notaHora(){
  const p=(est.hora||'').split(':'), forte=p.length===2&&solForte(+p[0]+(+p[1])/60);
  $('avisoHora').hidden=!(forte&&est.autoHora);
  pintaRep();
}
/* ---- repetição: todo dia ou a cada N meses (de mês em mês, de 2 em 2...) ----
   O ESP32 guarda a data da próxima limpeza e calcula as seguintes sozinho. */
const dataBR=d=>d?d.slice(8,10)+'/'+d.slice(5,7)+'/'+d.slice(0,4):'';
function hojeISO(){ const d=new Date(); return d.getFullYear()+'-'+dd(d.getMonth()+1)+'-'+dd(d.getDate()); }
function textoRep(n){ return n===0?'Todo dia':n===1?'Todo mês':n===12?'Uma vez por ano (a cada 12 meses)':'A cada '+n+' meses'; }
function mudaRep(){
  const n=+$('rp').value; let d=$('pd').value;
  if(n>0&&(!d||d<hojeISO())){ d=hojeISO(); $('pd').value=d; }
  document.activeElement.blur();
  est.rep=n; est.prox=n>0?d:''; pintaRep();       // muda na hora; o ESP32 confirma a data
  cfg('rp='+n+(n>0?'&pd='+d.replace(/-/g,''):''));
}
function pintaRep(){
  const n=est.rep||0, foco=document.activeElement;
  if(foco!==$('rp')&&foco!==$('pd')){ $('rp').value=n; if(est.prox) $('pd').value=est.prox; }
  $('pd').min=hojeISO();
  $('pdBox').hidden=n===0;
  let t;
  if(n===0) t='Limpa todos os dias às '+(est.hora||'--:--')+'.';
  else if(!est.prox) t='Escolha a data da próxima limpeza.';
  else {
    t='Próxima limpeza: '+dataBR(est.prox)+' às '+est.hora+'. Depois, '+(n===1?'todo mês':n===12?'uma vez por ano':'a cada '+n+' meses')+'.';
    const dia=+est.prox.slice(8);
    if(dia>28) t+=' Nos meses que não têm o dia '+dia+', limpa no último dia do mês.';
  }
  if(n>0&&!est.autoHora) t+=' (ligue o Horário programado acima)';
  $('repS').textContent=t;
}
document.addEventListener('keydown',e=>{ if(e.key==='Escape'&&!$('modal').hidden) $('mNao').click(); });
$('modal').addEventListener('click',e=>{ if(e.target===$('modal')) $('mNao').click(); });   // toque fora = cancelar
/* preenche as opções 00–23 e 00–59 */
(function(){
  const dd=n=>String(n).padStart(2,'0');
  for(let i=0;i<24;i++) $('hh').add(new Option(dd(i),dd(i)));
  for(let n=0;n<=12;n++) $('rp').add(new Option(textoRep(n),n));
  for(let i=0;i<60;i++) $('mm').add(new Option(dd(i),dd(i)));
})();
function acerta(){ const a=Date.now(); req('/sync?t='+Math.floor(a/1000)+'&ms='+(a%1000)+'&tz='+new Date().getTimezoneOffset()).catch(()=>{}); }


/* ================= REGISTROS (aba 4) ================= */
const NOME_EV={ligou:'ESP32 ligou',wifi_on:'Wi-Fi conectado',wifi_off:'Wi-Fi caiu',nuvem_on:'Nuvem conectada',
  nuvem_off:'Nuvem caiu',nuvem_falha:'Falha ao conectar na nuvem',relogio_ok:'Relógio acertado',
  limpeza_inicio:'Limpeza iniciada',limpeza_fim:'Limpeza concluída',limpeza_interrompida:'Limpeza interrompida',
  comando_ignorado:'Comando ignorado',intertravamento:'Intertravamento (uma bomba por vez)',bomba_liga:'Bomba ligada',bomba_desliga:'Bomba desligada',
  seguranca:'Desligamento de segurança',chuva_molhou:'Sensor molhou',chuva_secou:'Sensor secou',
  chuva_bloqueada:'Chuva bloqueada (10h–17h)',chuva_ignorada:'Chuva ignorada (já limpou hoje)',horario_ignorado:'Horário ignorado (limpeza em andamento)',leitura:'Leitura do sensor',config:'Configuração alterada',
  registros_apagados:'Registros apagados'};
const ORIGEM={auto:'',site_local:'pelo site local',internet:'pela internet'};
const MODO={manual:'modo manual',horario:'modo horário',chuva:'modo chuva',manual_bomba:'bomba manual',seguranca:'segurança'};
const CAB_REG='data_hora;uptime_ms;evento;modo;origem;bomba1_detergente;bomba2_agua;etapa;leitura_chuva;sensor;detalhe;rssi_dbm';
function pintaLista(linhas){
  const el=$('lista'); el.textContent='';
  const vis=linhas.filter(l=>l.split(';')[2]!=='leitura').slice(-60).reverse();   // leituras periódicas só no CSV
  if(!vis.length){ const s=document.createElement('span'); s.className='sub'; s.textContent='Nenhum evento ainda.'; el.append(s); return; }
  for(const l of vis){
    /* colunas: 0 data_hora, 1 uptime_ms, 2 evento, 3 modo, 4 origem, 5 bomba1, 6 bomba2, 7 etapa, 8 leitura, 9 sensor, 10 detalhe */
    const c=l.split(';'); if(c.length<11) continue;
    const ev=document.createElement('div');
    ev.className='ev'+(/falha|_off|seguranca|interrompida|bloqueada|ignorad/.test(c[2])?' ruim':/limpeza_fim|_on$|relogio_ok/.test(c[2])?' bom':'');
    const q=document.createElement('span'); q.className='q';
    q.textContent=c[0]?c[0].slice(11,19)+'\n'+c[0].slice(8,10)+'/'+c[0].slice(5,7):'+'+Math.round(c[1]/1000)+' s\n(sem hora)';
    const t=document.createElement('b'); t.textContent=NOME_EV[c[2]]||c[2];
    const d=document.createElement('span'); d.className='d';
    d.textContent=[c[10],MODO[c[3]],ORIGEM[c[4]],
      'B1 '+(c[5]==='1'?'ligada':'desl.')+' · B2 '+(c[6]==='1'?'ligada':'desl.'),
      'chuva '+c[8]+' ('+c[9]+')'].filter(Boolean).join(' · ');
    ev.append(q,t,d); el.append(ev);
  }
}
const TXT_SEM_AC='Nenhum acionamento nos últimos registros.';
/* ================= ACIONAMENTOS =================
   Junta os eventos de cada acionamento (uma limpeza, uma bomba ligada à mão, uma chuva que não limpou)
   e confere, com os números gravados pelo ESP32, se ele fez o que devia. */
const LIMIAR_AC=800, PAUSA_AC=15000, TOL_AC=500;
const TIPO_AC={
  horario:{grupo:'Automático',nome:'Horário programado',f:'horario'},
  chuva:{grupo:'Automático',nome:'Sensor de chuva',f:'chuva'},
  chuva_sem:{grupo:'Automático',nome:'Sensor de chuva (sem limpeza)',f:'chuva'},
  horario_sem:{grupo:'Automático',nome:'Horário programado (sem limpeza)',f:'horario'},
  manual:{grupo:'Manual',nome:'Limpeza completa',f:'manual'},
  manual_bomba:{grupo:'Manual',nome:'Uma bomba por vez',f:'bomba'}};
const FILTROS_AC=[['todos','Todos'],['horario','Horário'],['chuva','Sensor de chuva'],['manual','Manual (completa)'],['bomba','Manual (1 bomba)'],['atencao','Conferir']];
const NOME_B={1:'Bomba 1 (detergente)',2:'Bomba 2 (água)'};
const ORIG_AC={auto:'pelo próprio ESP32',site_local:'pelo site local',internet:'pela internet'};
const SELO_AC={ok:'✓ Certo',atencao:'⚠ Conferir',interrompida:'■ Interrompida',andamento:'● Em andamento'};
let filtroAc='todos', vistaAc='ac', linhasAc=[];
function kvAc(t){ const o={}; (t||'').split(' ').forEach(p=>{ const i=p.indexOf('='); if(i>0) o[p.slice(0,i)]=p.slice(i+1); }); return o; }
const sAc=ms=>(ms/1000).toFixed(1).replace('.',',')+' s';
const brAc=d=>d?d.slice(8,10)+'/'+d.slice(5,7)+'/'+d.slice(0,4):'';
const quandoAc=c=>c[0]?c[0].slice(11,19)+' · '+c[0].slice(8,10)+'/'+c[0].slice(5,7):'(sem hora) +'+Math.round(c[1]/1000)+' s';

function montaAcionamentos(linhas){
  const lista=[], man={1:null,2:null}, chuvaDia={};
  let ciclo=null, pre=[], inter=null, temHora=true, ultCfgHora=null, ultFim=null;
  const fechaCiclo=m=>{ if(ciclo&&m) ciclo.semFim=m; ciclo=null; };
  for(const l of linhas){
    const c=l.split(';'); if(c.length<11||c[2]==='evento') continue;
    const ev=c[2], d=kvAc(c[10]);
    if(c[5]==='1'&&c[6]==='1'){ if(ciclo) ciclo.juntas=true; [1,2].forEach(n=>{ if(man[n]) man[n].juntas=true; }); }
    if(ev==='relogio_ok'){ temHora=true; continue; }
    if(ev==='config'&&/horario=|horario_auto=1/.test(c[10])){ ultCfgHora=c; continue; }
    if(ev==='ligou'){
      temHora=false;
      fechaCiclo('o ESP32 reiniciou antes de terminar (queda de energia ou travamento?)');
      [1,2].forEach(n=>{ if(man[n]){ man[n].semFim='o ESP32 reiniciou com a bomba ligada'; man[n]=null; } });
      pre=[]; inter=null; continue;
    }
    if(ev==='limpeza_inicio'){
      fechaCiclo('começou outra limpeza antes desta terminar');
      ciclo={tipo:TIPO_AC[c[3]]?c[3]:'manual', ini:c, d, bombas:pre, juntas:false,
             semHora:!temHora&&d.hora_certa!=='1', cfgHora:ultCfgHora, fimAntes:ultFim};
      pre=[];
      if(ciclo.tipo==='chuva'&&d.teste!=='1'){ const k=c[0].slice(0,10); ciclo.ordemDia=chuvaDia[k]=(chuvaDia[k]||0)+1; }
      lista.push(ciclo); continue;
    }
    if(ev==='limpeza_fim'&&ciclo){ ciclo.fim=c; ciclo.df=d; ultFim=c; ciclo=null; continue; }
    if(ev==='limpeza_interrompida'&&ciclo){ ciclo.inter=c; ciclo.di=d; ciclo=null; continue; }
    if(ev==='intertravamento'){ inter=c; continue; }
    if(ev==='seguranca'){ const n=+(c[10].match(/bomba (\d)/)||[])[1]; if(man[n]) man[n].seg=true; if(ciclo) ciclo.seg=true; continue; }
    if(ev==='bomba_liga'||ev==='bomba_desliga'){
      const n=+d.bomba, modoCic=!['manual_bomba','seguranca','-'].includes(c[3]);
      if(ev==='bomba_liga'){
        if(c[3]==='manual_bomba'){ const a={tipo:'manual_bomba',n,ini:c,inter,juntas:false}; man[n]=a; lista.push(a); }
        else if(modoCic) (ciclo?ciclo.bombas:pre).push(['liga',n,c]);
        inter=null;
      } else {
        if(man[n]){ const a=man[n]; a.fim=c; a.ms=+d.ligada_ms; a.fimPor=inter?'trava':modoCic?'ciclo':c[3]==='seguranca'?'seguranca':'mao'; man[n]=null; }
        else if(modoCic) (ciclo?ciclo.bombas:pre).push(['desliga',n,c]);
      }
      continue;
    }
    if(ev==='horario_ignorado'){ lista.push({tipo:'horario_sem',ini:c,ev,d}); continue; }
    if(ev==='chuva_ignorada'||ev==='chuva_bloqueada'){
      const k=c[0].slice(0,10);
      lista.push({tipo:'chuva_sem',ini:c,ev,jaHoje:chuvaDia[k]||0}); continue;
    }
  }
  return lista.map(avaliaAc);
}

function avaliaAc(a){
  const c=a.ini, d=a.d||{}, ch=[], orig=ORIG_AC[c[4]]||'';
  const r={a, tipo:a.tipo, quando:quandoAc(c), dataHora:c[0], origem:orig, checks:ch, desc:'', dur:''};
  const T=TIPO_AC[a.tipo]; r.grupo=T.grupo; r.nome=T.nome; r.f=T.f;
  const hora=c[0]?+c[0].slice(11,13):-1;

  if(a.tipo==='horario_sem'){
    const bomba=/bomba ligada/.test(c[10]);
    r.desc='No horário programado'+(d.programado?' ('+d.programado+')':'')+(bomba?', uma bomba estava ligada pela aba Manual.':', já havia uma limpeza em andamento.')+
           ' Ela valeu como a limpeza do horário.';
    ch.push(['ok','Não iniciou uma segunda limpeza depois da que estava em andamento']);
    if(d.proxima) ch.push(['info','Próxima limpeza programada em '+brAc(d.proxima)]);
    r.status='ok'; return r;
  }
  if(a.tipo==='chuva_sem'){
    if(a.ev==='chuva_ignorada'){
      r.desc='Choveu de novo, mas o sensor de chuva já tinha feito a limpeza de hoje.';
      ch.push(['ok','Não limpou: o limite de 1 limpeza por chuva por dia funcionou']);
      if(!a.jaHoje) ch.push(['info','A limpeza por chuva anterior deste dia não está entre os registros carregados']);
    } else if(/relogio/.test(c[10])){
      r.desc='Choveu logo depois de o ESP32 ligar, antes de o relógio acertar.';
      ch.push(['ok','Não limpou sem saber a hora: espera o relógio acertar para respeitar o bloqueio de 10h–17h e o limite de 1x por dia']);
    } else {
      r.desc='Choveu entre 10h e 17h com a opção “Permitir entre 10h e 17h” desligada.';
      ch.push(hora<0||(hora>=10&&hora<17)?['ok','Não limpou no sol forte: espera passar das 17h (proteção contra choque térmico)']
                                         :['erro','Bloqueou a chuva fora do horário de 10h–17h']);
    }
    r.status=ch.some(x=>x[0]==='erro')?'atencao':'ok';
    return r;
  }

  if(a.tipo==='manual_bomba'){
    r.nome=NOME_B[a.n]||('Bomba '+a.n); r.grupo='Manual · uma bomba por vez';
    r.desc=(NOME_B[a.n]||'Bomba')+' ligada manualmente '+orig+'.';
    if(a.inter) ch.push(['ok','A outra bomba estava ligada e foi desligada antes: a trava de uma bomba por vez funcionou']);
    ch.push(a.juntas?['erro','As duas bombas ficaram ligadas ao mesmo tempo']:['ok','Só esta bomba ficou ligada (nunca as duas juntas)']);
    if(a.fim){
      r.dur=sAc(a.ms);
      const por={trava:'pela trava, para ligar a outra bomba',ciclo:'porque uma limpeza começou',
                 seguranca:'pela segurança, que desliga sozinha depois de 60 s',mao:'manualmente '+(ORIG_AC[a.fim[4]]||'')}[a.fimPor];
      ch.push(['ok','Ficou ligada '+sAc(a.ms)+' e foi desligada '+por]);
      if(a.fimPor==='seguranca'||a.seg) ch.push(a.ms<=61500?['info','Ficou ligada até o limite: a segurança desligou após 60 s (funcionou como esperado)']
                                                         :['erro','A segurança desligou só depois de '+sAc(a.ms)+' (devia ser 60 s)']);
      else if(a.ms>61500) ch.push(['erro','Ficou mais de 60 s ligada sem a segurança desligar']);
    } else if(a.semFim) ch.push(['erro','Não tem o desligamento: '+a.semFim]);
    r.status=ch.some(x=>x[0]==='erro')?'atencao':(a.fim?'ok':'andamento');
    return r;
  }

  /* ---- limpeza completa (horário, chuva, manual) ---- */
  const tb=(+d.tempo_bomba_s||5)*1000;
  if(a.tipo==='horario'){
    const rep=d.repetir_meses?(d.repetir_meses==='1'?'todo mês':'a cada '+d.repetir_meses+' meses'):'todo dia';
    r.desc='Limpeza automática pelo horário programado'+(d.programado?' das '+d.programado:'')+' ('+rep+
           (d.proxima?'; próxima em '+brAc(d.proxima):'')+'). Cada bomba: '+(tb/1000)+' s.';
    if(d.atraso_ms!==undefined){ const at=+d.atraso_ms, min=c[0].slice(0,16);
      const mudou=a.cfgHora&&a.cfgHora[0].slice(0,16)===min, depois=a.fimAntes&&a.fimAntes[0].slice(0,16)===min;
      if(at<1000) ch.push(['ok','Começou na hora certa: a bomba 1 ligou '+at+' ms depois de '+(d.programado||c[0].slice(11,16))+':00']);
      else if(mudou) ch.push(['info','O horário foi mudado às '+a.cfgHora[0].slice(11,19)+', já dentro do minuto programado: começou logo em seguida ('+sAc(at)+' depois do :00, mas não é atraso do ESP32)']);
      else if(depois) ch.push(['info','Às '+c[0].slice(11,16)+':00 outra limpeza ainda estava em andamento: esta começou assim que ela terminou ('+sAc(at)+' depois do :00)']);
      else ch.push(['erro','Começou '+sAc(at)+' depois do horário (devia ser menos de 1 s)']); }
    if(d.programado&&c[0]&&c[0].slice(11,16)!==d.programado) ch.push(['erro','Começou às '+c[0].slice(11,16)+', mas o programado era '+d.programado]);
    if(d.atrasada_desde) ch.push(['info','Estava marcada para '+brAc(d.atrasada_desde)+', mas o ESP32 estava desligado nesse dia: limpou no 1º dia ligado, no mesmo horário (como deve ser)']);
  } else if(a.tipo==='chuva'){
    const teste=d.teste==='1', sim=d.simulado==='1';
    r.desc=sim?'Chuva simulada pelo modo teste (botão “Simular chuva”), sem água no sensor.'
              :'Limpeza automática pelo sensor de chuva'+(d.molhado_s?': o sensor ficou molhado por '+d.molhado_s+' s seguidos':'')+'.';
    r.desc+=' Cada bomba: '+(tb/1000)+' s.';
    if(teste){ r.nome='Sensor de chuva (modo teste)'; r.desc+=' Modo teste ligado: sem o limite de 1x por dia e sem o bloqueio de 10h–17h.'; }
    if(!sim){ const lt=+c[8], lim=+d.limiar||LIMIAR_AC;
      ch.push(lt>lim?['ok','Sensor molhado: leitura '+lt+', acima do limite de '+lim]:['erro','Leitura '+lt+' abaixo do limite de '+lim+' (não devia ter limpado)']);
      if(d.molhado_s) ch.push(+d.molhado_s>=10?['ok','Só limpou depois de confirmar a chuva ('+d.molhado_s+' s molhado; mínimo 10 s)']:['erro','Limpou com só '+d.molhado_s+' s molhado (mínimo 10 s)']);
    }
    if(!teste&&a.semHora) ch.push(['erro','Começou antes de o ESP32 acertar o relógio (logo depois de ligar): ele não sabia se era sol forte nem se já tinha limpado hoje. Corrigido na versão nova do firmware.']);
    if(d.esperou_relogio) ch.push(['ok','Choveu antes de o relógio acertar: esperou saber a hora para decidir']);
    if(!teste){
      ch.push(a.ordemDia>1?['erro','É a '+a.ordemDia+'ª limpeza por chuva neste dia (devia ser no máximo 1)']:['ok','1ª limpeza por chuva do dia (limite de 1x por dia respeitado)']);
      if(d.esperou_17h) ch.push(['ok','A chuva veio no sol forte: esperou passar das 17h para limpar (proteção contra choque térmico)']);
      else if(hora>=10&&hora<17) ch.push(d.sol_10h17h==='permitido'?['info','Limpou entre 10h e 17h porque a opção “Permitir entre 10h e 17h” estava ligada']
                                                                 :['erro','Limpou entre 10h e 17h (devia esperar passar das 17h)']);
    }
  } else {
    r.desc='Limpeza completa iniciada manualmente'+(orig?' '+orig:'')+'. Cada bomba: '+(tb/1000)+' s.';
    if(hora>=10&&hora<17) ch.push(['info','Feita entre 10h e 17h, depois do aviso de sol forte (risco de choque térmico)']);
  }

  ch.push(a.juntas||a.seg?['erro',a.juntas?'As duas bombas ficaram ligadas ao mesmo tempo':'A segurança de 60 s precisou desligar uma bomba no meio da limpeza']
                         :['ok','Uma bomba por vez: nunca as duas ligadas juntas']);
  if(a.fim){
    const ult=a.bombas.slice(-4), certa=ult.map(b=>b[0]+b[1]).join(',')==='liga1,desliga1,liga2,desliga2';
    ch.push(certa?['ok','Ordem certa: detergente → pausa → água']
                 :['erro','Ordem das bombas diferente do esperado ('+ult.map(b=>'B'+b[1]+' '+b[0]).join(' → ')+')']);
    const f=a.df, det=+f.detergente_ms, pa=+f.pausa_ms, ag=+f.agua_ms, tot=+f.total_ms, prev=+f.previsto_ms, er=+f.erro_ms;
    const okT=Math.abs(det-tb)<=TOL_AC&&Math.abs(pa-PAUSA_AC)<=TOL_AC&&Math.abs(ag-tb)<=TOL_AC;
    ch.push([okT?'ok':'erro','Tempos medidos: detergente '+sAc(det)+' · pausa '+sAc(pa)+' · água '+sAc(ag)+
            ' (previsto '+sAc(tb)+' · '+sAc(PAUSA_AC)+' · '+sAc(tb)+'; tolerância 0,5 s)']);
    ch.push([Math.abs(er)<=1000?'ok':'erro','Duração total '+sAc(tot)+' (prevista '+sAc(prev)+'; diferença '+(er>=0?'+':'')+er+' ms)']);
    r.dur=sAc(tot);
  } else if(a.inter){
    const por=a.di.por==='bomba_manual'?'porque ligaram/desligaram uma bomba manualmente':'pelo botão Parar', onde=ORIG_AC[a.inter[4]];
    ch.push(['info','Interrompida na etapa “'+(a.di.etapa||'?')+'” depois de '+sAc(+a.di.apos_ms||0)+', '+por+(onde?' ('+onde.replace(/^pel[oa] /,'')+')':'')]);
    r.dur=sAc(+a.di.apos_ms||0);
  } else if(a.semFim) ch.push(['erro','Não terminou: '+a.semFim]);
  r.status=ch.some(x=>x[0]==='erro')?'atencao':a.inter?'interrompida':a.fim?'ok':a.semFim?'atencao':'andamento';
  return r;
}

function pintaAcion(linhas){
  linhasAc=linhas;
  const todos=montaAcionamentos(linhas), conta={};
  FILTROS_AC.forEach(([k])=>conta[k]=k==='todos'?todos.length:k==='atencao'?todos.filter(r=>r.status==='atencao').length:todos.filter(r=>r.f===k).length);
  const fil=$('filtrosAc'); fil.textContent='';
  for(const [k,nome] of FILTROS_AC){
    const b=document.createElement('button'); b.type='button';
    b.textContent=nome+' ('+conta[k]+')'; b.className=(filtroAc===k?'sel':'')+(k==='atencao'&&conta[k]?' ruim':'');
    b.setAttribute('aria-pressed',filtroAc===k); b.onclick=()=>{ filtroAc=k; pintaAcion(linhasAc); };
    fil.append(b);
  }
  const certos=todos.filter(r=>r.status==='ok').length;
  $('resumoAc').textContent=todos.length?todos.length+' acionamentos nos registros carregados · '+certos+' certos · '+
    conta.atencao+' para conferir'+(todos.length-certos-conta.atencao?' · '+(todos.length-certos-conta.atencao)+' interrompidos ou em andamento':''):'';
  const vis=todos.filter(r=>filtroAc==='todos'||(filtroAc==='atencao'?r.status==='atencao':r.f===filtroAc)).reverse().slice(0,80);
  const el=$('acion'); el.textContent='';
  if(!vis.length){ const s=document.createElement('span'); s.className='sub';
    s.textContent=todos.length?'Nenhum acionamento deste tipo nos registros carregados.':TXT_SEM_AC; el.append(s); return; }
  for(const r of vis){
    const card=document.createElement('div'); card.className='ac '+r.status;
    const topo=document.createElement('div'); topo.className='acTopo';
    const selo=document.createElement('span'); selo.className='selo'; selo.textContent=SELO_AC[r.status];
    const q=document.createElement('span'); q.className='q'; q.textContent=r.quando;
    topo.append(selo,q);
    const t=document.createElement('b'); t.textContent=r.nome;
    const g=document.createElement('span'); g.className='grp'; g.textContent=[r.grupo,r.tipo==='manual_bomba'||r.tipo==='chuva_sem'?'':r.origem,r.dur].filter(Boolean).join(' · ');
    const p=document.createElement('p'); p.textContent=r.desc;
    const ul=document.createElement('ul');
    for(const [st,txt] of r.checks){ const li=document.createElement('li'); li.className=st; li.textContent=txt; ul.append(li); }
    card.append(topo,t,g,p,ul); el.append(card);
  }
}
function vistaReg(v){
  vistaAc=v;
  [['ac','vAc'],['ev','vEv']].forEach(([k,id])=>{ $(id).classList.toggle('sel',k===v); $(id).setAttribute('aria-checked',k===v); });
  $('acBox').hidden=v!=='ac'; $('lista').hidden=v!=='ev';
}
function pintaRegs(linhas){ pintaLista(linhas); pintaAcion(linhas); }
function baixaAcionamentos(){
  const q=s=>'"'+String(s).replace(/"/g,'""')+'"';
  const ls=['data_hora;grupo;tipo;origem;resultado;duracao;descricao;verificacoes'].concat(
    montaAcionamentos(linhasAc).map(r=>[r.dataHora,r.grupo,r.nome,r.origem,SELO_AC[r.status].slice(2),r.dur,q(r.desc),
      q(r.checks.map(([st,t])=>({ok:'[OK] ',erro:'[ERRO] ',info:'[INFO] '}[st])+t).join(' | '))].join(';')));
  baixa('acionamentos_'+hoje()+'.csv',ls);
}
function baixa(nome,linhas){   /* CSV com ; e BOM: abre direto no Excel em português */
  const blob=new Blob(['﻿'+linhas.join('\r\n')+'\r\n'],{type:'text/csv;charset=utf-8'});
  const a=document.createElement('a'); a.href=URL.createObjectURL(blob); a.download=nome;
  document.body.append(a); a.click(); setTimeout(()=>{URL.revokeObjectURL(a.href); a.remove();},1000);
}
function hoje(){ const d=new Date(); return d.getFullYear()+'-'+dd(d.getMonth()+1)+'-'+dd(d.getDate())+'_'+dd(d.getHours())+'h'+dd(d.getMinutes()); }
function textoRegInfo(s){
  return s.reg?('Gravados na memória do ESP32: '+s.regKB+' KB (guarda até ~1 MB; os mais antigos saem primeiro).')
              :'A memória de registros do ESP32 não iniciou: eles só aparecem no Monitor Serial.';
}

function carregaReg(){
  req('/registros.txt?n=400').then(r=>r.text()).then(t=>pintaRegs(t.split('\n').map(l=>l.trim()).filter(Boolean))).catch(()=>{});
}
function apagaReg(){
  perguntaSol('Apagar os registros?','Isso apaga todos os registros gravados no ESP32.','Apagar registros',
    ()=>req('/registros/apagar').then(carregaReg).catch(()=>{}),null,'Se for usar nos testes do TCC, baixe o CSV antes.');
}
setInterval(()=>{ if($('aba3').classList.contains('ativa')) carregaReg(); },5000);

/* ---- tela de Configurações (tema + rede do ESP32) ---- */
function abreCfg(){ pintaCfg(); $('cfgTela').hidden=false; $('cfgTela').querySelector('.tema').focus(); }
function fechaCfg(){ $('cfgTela').hidden=true; }
function poeTema(t){ if((document.documentElement.getAttribute('data-tema')==='claro')!==(t==='claro')) trocaTema(); pintaCfg(); }
function qualidadeSinal(r){ return r>=-55?'ótimo':r>=-67?'bom':r>=-75?'fraco':'muito fraco'; }
function pintaCfg(){
  const claro=document.documentElement.getAttribute('data-tema')==='claro';
  [['tEsc',!claro],['tCla',claro]].forEach(([id,s])=>{ $(id).classList.toggle('sel',s); $(id).setAttribute('aria-checked',s); });
  const s=est||{}, on=(id,txt,cl)=>{ $(id).textContent=txt; $(id).className=cl||''; };
  if(!s.inet){ on('cWifi','não configurado'); on('cEstado','só a rede própria (sem internet)'); on('cSinal','—'); on('cIp','—'); }
  else {
    on('cWifi',s.wifi||'—');
    on('cEstado',s.wifiOk?'Conectado':'Procurando a rede…',s.wifiOk?'bom':'ruim');
    on('cSinal',s.wifiOk&&s.rssi?s.rssi+' dBm ('+qualidadeSinal(s.rssi)+')':'—', s.wifiOk&&s.rssi<-75?'ruim':'');
    on('cIp',s.wifiOk&&s.ip?s.ip:'—');
  }
  on('cOrig',!s.inet&&!s.wifiSite?'—':s.wifiSite?'pelo site local':'no segredos.h');
  on('cNuvem',s.nuvem?'Ativo':'Desconectado',s.nuvem?'bom':'ruim');
  on('cRel',s.relogio?s.relogio+(typeof textoFuso==='function'?textoFuso(s.fuso):''):'ainda não acertado');
  on('cVer',s.ver?'versão '+s.ver:'—');
}
document.addEventListener('keydown',e=>{ if(e.key==='Escape'&&!$('cfgTela').hidden) fechaCfg(); });
$('cfgTela').addEventListener('click',e=>{ if(e.target===$('cfgTela')) fechaCfg(); });
/* ---- trocar o Wi-Fi da internet (só no site local) ---- */
let wfEsperando='', wfDesde=0;
const wfMsg=t=>{ $('wfMsg').textContent=t; };
function barras(r){ return r>=-55?'▂▄▆█':r>=-67?'▂▄▆':r>=-75?'▂▄':'▂'; }
function buscaRedes(){
  const b=$('wfBusca'); b.disabled=true; b.textContent='Procurando…'; $('wfLista').textContent=''; wfMsg('');
  const fim=t=>{ b.disabled=false; b.textContent='Procurar de novo'; if(t) wfMsg(t); };
  const pede=n=>req('/wifi/redes').then(r=>r.json()).then(j=>{
    if(j.buscando){ if(n<15) setTimeout(()=>pede(n+1),1000); else fim('A busca não terminou. Tente de novo.'); return; }
    fim(j.redes.length?'':'Nenhuma rede de 2,4 GHz encontrada.');
    for(const r of j.redes){
      const x=document.createElement('button'); x.type='button'; x.className='wfRede'; x.dataset.n=r.n;
      const nm=document.createElement('span'); nm.textContent=r.n;
      const inf=document.createElement('small'); inf.textContent=(r.a?'aberta · ':'🔒 ')+barras(r.r)+' '+r.r+' dBm';
      x.append(nm,inf);
      x.onclick=()=>{ $('wfNome').value=r.n; $('wfSenha').value=''; $('wfSenha').disabled=r.a;
        $('wfSenha').placeholder=r.a?'rede aberta, sem senha':''; if(!r.a) $('wfSenha').focus(); };
      $('wfLista').append(x);
    }
    marcaAtual();
  }).catch(()=>fim('Sem resposta do ESP32. O celular está na rede LimpezaSolar?'));
  pede(0);
}
function marcaAtual(){   // destaca na lista a rede em que o ESP32 está conectado agora
  document.querySelectorAll('.wfRede').forEach(x=>{ const at=x.dataset.n===est.wifi&&est.wifiOk;
    x.classList.toggle('atual',at); x.firstChild.textContent=x.dataset.n+(at?' (atual)':''); });
}
function olhoSenha(){ const i=$('wfSenha'), v=i.type==='password'; i.type=v?'text':'password';
  $('wfOlho').textContent=v?'Ocultar':'Mostrar'; $('wfOlho').setAttribute('aria-label',v?'Ocultar senha':'Mostrar senha'); }
function enviaWifi(corpo,nome){
  $('wfSalvar').disabled=true;
  return fetch('/wifi',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams(corpo),cache:'no-store'})
    .then(r=>r.text().then(t=>{ if(!r.ok) throw new Error(t); }))
    .then(()=>{ wfEsperando=nome; wfDesde=Date.now(); $('wfSenha').value='';
      wfMsg(nome?'Salvo. Conectando em "'+nome+'"…':'Salvo. Internet desligada (só a rede LimpezaSolar).'); })
    .catch(e=>wfMsg(e.message&&e.message.length<120&&!/fetch|network|abort/i.test(e.message)?e.message:'Não foi possível salvar. O celular está na rede LimpezaSolar?'))
    .finally(()=>{ $('wfSalvar').disabled=false; });
}
function salvaWifi(){
  const n=$('wfNome').value.trim(), s=$('wfSenha').disabled?'':$('wfSenha').value;
  if(!n){ wfMsg('Toque numa rede da lista ou digite o nome.'); return; }
  if(s&&s.length<8){ wfMsg('A senha do Wi-Fi tem pelo menos 8 caracteres.'); return; }
  enviaWifi({nome:n,senha:s},n);
}
function padraoWifi(){ enviaWifi({padrao:'1'},'*'); }
function acompanhaWifi(s){
  marcaAtual();
  if(!wfEsperando) return;
  if(wfEsperando==='*'){ wfEsperando=s.wifi||''; if(!wfEsperando){ wfMsg('Voltou ao segredos.h: sem internet configurada.'); return; } }
  if(s.wifi===wfEsperando&&s.wifiOk){ wfMsg('✓ Conectado em "'+s.wifi+'"'+(s.nuvem?' e com acesso pela internet.':'. Conectando à nuvem…')); if(s.nuvem) wfEsperando=''; }
  else if(Date.now()-wfDesde>30000) wfMsg('Ainda não conectou em "'+wfEsperando+'". Confira a senha, o nome (maiúsculas e espaços) e se a rede é de 2,4 GHz. O ESP32 continua tentando.');
}
function trocaTema(){
  const r=document.documentElement, novo=r.getAttribute('data-tema')==='claro'?'escuro':'claro';
  r.setAttribute('data-tema',novo);
  try{localStorage.setItem('tema',novo)}catch(e){}
  corBarra();
}
function corBarra(){   /* cor da barra do navegador acompanha o tema */
  const claro=document.documentElement.getAttribute('data-tema')==='claro';
  document.querySelector('meta[name=theme-color]').setAttribute('content',claro?'#FFFFFF':'#14110F');
}
corBarra();

let inicial=0; try{inicial=+(localStorage.getItem('aba')||0)}catch(e){}
aba(inicial>=0&&inicial<4?inicial:0);
acerta(); setInterval(acerta,600000);
atualiza(); setInterval(atualiza,1500);
document.addEventListener('visibilitychange',()=>{ if(!document.hidden){ acerta(); atualiza(); } });
</script>
</body></html>
)rawliteral";

// =====================================================================
//  Rotas do servidor local
// =====================================================================
void handleRaiz()   { server.send_P(200, "text/html; charset=utf-8", PAGINA); }
void handleStatus() { server.send(200, "application/json; charset=utf-8", statusJson()); }

void handleComando() {   // /cmd?a=limpar   /cfg?ah=1   /sync?t=...&tz=...
  String q;
  for (int i = 0; i < server.args(); i++) {
    if (q.length()) q += '&';
    q += server.argName(i) + "=" + server.arg(i);
  }
  aplicar(q, "site_local");
  server.send(200, "text/plain", "ok");
}

// ---- Registros pelo site local ----
void enviarArquivoHttp(const char* arq, bool pularCabecalho) {
  File f = LittleFS.open(arq, FILE_READ);
  if (!f) return;
  if (pularCabecalho) f.readStringUntil('\n');
  char b[1024];
  while (f.available()) {
    int r = f.read((uint8_t*)b, sizeof(b));
    if (r <= 0) break;
    server.sendContent(b, r);
  }
  f.close();
}

void handleRegistrosCsv() {   // /registros.csv  (arquivo completo: antigo + atual)
  bool temAnt = fsOk && LittleFS.exists(ARQ_REG_ANT);
  bool temAtual = fsOk && LittleFS.exists(ARQ_REG);
  server.sendHeader("Content-Disposition", "attachment; filename=\"registros_limpeza_solar.csv\"");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/csv; charset=utf-8", "");
  server.sendContent("\xEF\xBB\xBF");          // BOM UTF-8 (acentos no Excel)
  if (temAnt)   enviarArquivoHttp(ARQ_REG_ANT, false);
  if (temAtual) enviarArquivoHttp(ARQ_REG, temAnt);
  if (!temAnt && !temAtual) server.sendContent(String(REG_CABECALHO) + "\r\n");
  server.sendContent("");                         // fim
}

void handleRegistrosTxt() {   // /registros.txt?n=60  (últimas linhas, para a lista do site)
  int n = server.hasArg("n") ? constrain(server.arg("n").toInt(), 1, 300) : 60;
  server.send(200, "text/plain; charset=utf-8", ultimasLinhas(n));
}

// ---------- Wi-Fi pelo site local (só pela rede própria) ----------
// GET /wifi/redes: busca assíncrona (~3 s); a página consulta de novo.
void handleWifiRedes() {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_FAILED) {                    // nenhuma busca: inicia uma
    if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();   // libera o rádio para a busca
    buscaWifiAte = millis() + 10000;
    WiFi.scanNetworks(true, false);
    server.send(200, "application/json", "{\"buscando\":true}");
    return;
  }
  if (n == WIFI_SCAN_RUNNING) { server.send(200, "application/json", "{\"buscando\":true}"); return; }
  // Remove nomes repetidos e ordena pelo sinal
  String j = "{\"redes\":[";
  int usados = 0;
  bool feito[64] = {false};
  int total = n > 64 ? 64 : n;
  for (int k = 0; k < 20; k++) {
    int melhor = -1;
    for (int i = 0; i < total; i++) {
      if (feito[i] || WiFi.SSID(i).length() == 0) continue;
      if (melhor < 0 || WiFi.RSSI(i) > WiFi.RSSI(melhor)) melhor = i;
    }
    if (melhor < 0) break;
    String nome = WiFi.SSID(melhor);
    for (int i = 0; i < total; i++) if (WiFi.SSID(i) == nome) feito[i] = true;
    if (usados++) j += ",";
    j += "{\"n\":" + jsonTexto(nome) + ",\"r\":" + String(WiFi.RSSI(melhor)) +
         ",\"a\":" + String(WiFi.encryptionType(melhor) == WIFI_AUTH_OPEN ? "true" : "false") + "}";
  }
  j += "]}";
  WiFi.scanDelete();
  buscaWifiAte = 0;
  server.send(200, "application/json", j);
}

// POST /wifi  nome=...&senha=...   ou   padrao=1 (volta ao segredos.h)
void handleWifi() {
  if (server.method() != HTTP_POST) { server.send(405, "text/plain", "use POST"); return; }
  origemAtual = "site_local";
  if (server.hasArg("padrao")) {
    trocarWifi("", "", true);
  } else {
    String nome = server.arg("nome"), senha = server.arg("senha");
    if (nome.length() > 32) { origemAtual = "auto"; server.send(400, "text/plain", "Nome da rede com mais de 32 caracteres"); return; }
    if (senha.length() && (senha.length() < 8 || senha.length() > 63)) {
      origemAtual = "auto"; server.send(400, "text/plain", "A senha do Wi-Fi precisa ter de 8 a 63 caracteres"); return;
    }
    trocarWifi(nome, senha, false);
  }
  origemAtual = "auto";
  server.send(200, "text/plain", "ok");
}

void handleRegistrosApagar() {
  origemAtual = "site_local";
  apagarRegistros();
  origemAtual = "auto";
  server.send(200, "text/plain", "ok");
}

// ---------- setup() e loop() ----------
void setup() {
  digitalWrite(PIN_BOMBA1, RELE_DESLIGA);
  digitalWrite(PIN_BOMBA2, RELE_DESLIGA);
  pinMode(PIN_BOMBA1, OUTPUT);
  pinMode(PIN_BOMBA2, OUTPUT);
  pinMode(PIN_CHUVA_VCC, OUTPUT);
  digitalWrite(PIN_CHUVA_VCC, LOW);
  analogReadResolution(12);

  Serial.begin(115200);
  delay(500);

  prefs.begin("limpeza", false);               // memória não volátil
  tempoManual = valida(prefs.getULong("tm", prefs.getULong("tempo", 5000)));
  tempoHora   = valida(prefs.getULong("th", 5000));
  tempoChuva  = valida(prefs.getULong("tc", 5000));
  autoHora  = prefs.getBool("ah", false);
  autoChuva = prefs.getBool("ac", false);
  chuvaSol  = prefs.getBool("cs", false);
  horaProg  = prefs.getInt("h", 6);
  minProg   = prefs.getInt("m", 0);
  repeteMeses = constrain(prefs.getInt("rp", 0), 0, 12);
  proxData    = prefs.getLong("pd", 0);
  diaRef      = constrain(prefs.getInt("dr", 1), 1, 31);
  if (proxData && !dataValida(proxData)) proxData = 0;
  diaChuva    = prefs.getLong("dchuva", 0);
  fusoMin   = prefs.getInt("tz", 180);

  if (prefs.isKey("wn")) {                 // rede escolhida pelo site local
    wifiNome = prefs.getString("wn", ""); wifiSenha = prefs.getString("ws", ""); wifiDoSite = true;
  } else {                                 // rede do segredos.h
    wifiNome = WIFI_CASA_NOME; wifiSenha = WIFI_CASA_SENHA;
  }
  usarInternet = wifiNome.length() > 0;

  // Sistema de arquivos dos registros (formata na 1ª vez)
  fsOk = LittleFS.begin(true);
  if (fsOk) regBytes = tamanhoArquivo(ARQ_REG) + tamanhoArquivo(ARQ_REG_ANT);
  else Serial.println("AVISO: LittleFS não iniciou: registros só no Monitor Serial/MQTT.");

  // Rede própria e Wi-Fi do local ao mesmo tempo
  WiFi.mode(WIFI_AP_STA);             // AP_STA: permite buscar redes pelo site
  WiFi.softAP(AP_NOME, AP_SENHA);
  WiFi.setSleep(false);               // sem economia de energia: menor latência
  Serial.println();
  Serial.print("Rede criada: "); Serial.println(AP_NOME);
  Serial.print("Site local: http://"); Serial.println(WiFi.softAPIP());

  WiFi.setAutoReconnect(false);       // reconexão feita por cuidarWifi()
  {

    String base = String("limpezasolar/") + DISPOSITIVO_ID + "/";
    T_STATUS = base + "status";
    T_ONLINE = base + "online";
    T_CMD    = base + "cmd";
    T_LOG    = base + "log";
    T_HIST   = base + "hist";

    tls.setCACert(CA_RAIZ);
    tls.setHandshakeTimeout(10);      // segundos (o padrão é 120)
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    tls.setConnectionTimeout(8000);   // ms (o padrão é 30 s)
#endif
    mqtt.setServer(MQTT_HOST, MQTT_PORTA);
    mqtt.setCallback(aoReceberMqtt);
    mqtt.setBufferSize(1024);         // o JSON de estado passa dos 256 bytes padrão
    mqtt.setKeepAlive(15);            // queda detectada em ~20 s
    mqtt.setSocketTimeout(5);
    if (usarInternet) Serial.printf("Internet: Wi-Fi \"%s\"%s + EMQX %s (tópicos %s*)\n",
                                    wifiNome.c_str(), wifiDoSite ? " (escolhido no site)" : "", MQTT_HOST, base.c_str());
    else Serial.println("Internet desligada (nenhum Wi-Fi configurado).");
  }

  server.on("/", handleRaiz);
  server.on("/status", handleStatus);
  server.on("/cmd", handleComando);
  server.on("/cfg", handleComando);
  server.on("/sync", handleComando);
  server.on("/registros.csv", handleRegistrosCsv);
  server.on("/registros.txt", handleRegistrosTxt);
  server.on("/registros/apagar", handleRegistrosApagar);
  server.on("/wifi/redes", handleWifiRedes);
  server.on("/wifi", handleWifi);
  server.begin();

  leituraChuva = lerChuva();
  registrar("ligou", String("versao=") + VERSAO_FW + " motivo_reset=" + motivoReset() +
                     " memoria_livre=" + String(ESP.getFreeHeap()) + " registros_kb=" + String((unsigned long)(regBytes / 1024)));
}

void loop() {
  server.handleClient();
  atualizarCiclo();
  segurancaTempo();

  cuidarWifi();
  cuidarMqtt();
  cuidarPublicacao();

  if (millis() - ultimoTick >= 1000) {   // 1 vez por segundo
    ultimoTick = millis();
    verificarAutomatico();
  }
  verificarHorario();
}
