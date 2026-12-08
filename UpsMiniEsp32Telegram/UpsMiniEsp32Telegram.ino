// UpsMiniEsp32Telegram.ino — UPS mini ESP32 + peringatan Telegram
//
// Masalah: listrik PLN padam mendadak, komputer mati seketika dan
// pekerjaan yang belum tersimpan ikut hilang. UPS mini ini mendeteksi
// padamnya PLN lewat optocoupler PC817, langsung memindahkan beban ke
// baterai 12V lewat relay, lalu mengirim peringatan ke Telegram.
//
// Cara kerja:
//   - PC817 mendeteksi ada/tidaknya tegangan PLN (dari adaptor 12V yang
//     ikut padam saat PLN padam). Keluaran optocoupler dibaca di GPIO35.
//   - PLN padam terkonfirmasi selama KONFIRMASI_PADAM_MS -> status BATERAI:
//     relay ON (beban pindah ke baterai 12V), buzzer bunyi putus-putus,
//     LED merah menyala, dan pesan Telegram "Listrik PLN padam!" terkirim
//     SEKALI tiap masuk status ini.
//   - PLN kembali -> status PLN: relay OFF (beban kembali ke PLN),
//     LED hijau menyala, buzzer diam, Telegram "Listrik PLN kembali."
//   - Tegangan baterai dibaca lewat pembagi tegangan di GPIO34. Bila
//     baterai di bawah AMBANG_BATERAI_RENDAH_V, buzzer berbunyi lebih
//     cepat dan Telegram peringatan baterai rendah terkirim SEKALI.
//   - Semua ambang dan waktu ada sebagai konstanta bernama di bawah —
//     tidak ada angka ajaib tersembunyi di logika.
//
// Pin (ESP32 DevKit):
//   GPIO35 : keluaran PC817 (INPUT_PULLUP, LOW = PLN menyala, HIGH = padam)
//   GPIO34 : tegangan baterai via pembagi tegangan (ADC1, input only)
//   GPIO26 : relay 1 channel (aktif LOW)
//   GPIO25 : buzzer aktif (HIGH = bunyi)
//   GPIO33 : LED hijau PLN (seri resistor 220 ohm ke GND)
//   GPIO32 : LED merah baterai (seri resistor 220 ohm ke GND)
//
// Peringatan keselamatan: rangkaian ini bekerja di sisi DC 12V saja.
// Jangan pernah menyambungkan ESP32 langsung ke tegangan AC 220V.
// Deteksi PLN dilakukan lewat adaptor 12V yang dicolok ke stopkontak —
// saat PLN padam, adaptor ikut mati dan PC817 ikut mati.
//
// Library yang dibutuhkan (semua tersedia di Library Manager):
//   - UniversalTelegramBot 1.3.0 (hanya bila USE_TELEGRAM 1)
//   - ArduinoJson 6.21.5 (dependensi UniversalTelegramBot, WAJIB v6 — v7 tidak dipakai)
// Compile: arduino-cli compile --fqbn esp32:esp32:esp32 UpsMiniEsp32Telegram
// Terverifikasi 8 Des 2026: sketch 1.074.269 byte (81% flash),
// RAM 50.608 byte (15%), ESP32 core 4.0.0, COMPILE_RC=0.

// ---------- KONFIGURASI ----------
#define USE_TELEGRAM 1  // 1 = kirim peringatan Telegram, 0 = tanpa Telegram

#define PIN_DETEK_PLN 35   // keluaran PC817, INPUT_PULLUP
#define PIN_BATERAI_ADC 34 // ADC1, input analog saja
#define PIN_RELAY 26       // relay aktif LOW
#define PIN_BUZZER 25      // buzzer aktif, HIGH = bunyi
#define PIN_LED_PLN 33     // LED hijau: PLN menyala
#define PIN_LED_BATERAI 32 // LED merah: sedang pakai baterai

// Pembagi tegangan baterai 12V: R atas 30k, R bawah 7,5k.
// Tegangan di pin ADC = tegangan baterai x 7,5 / (30 + 7,5) = x 0,2.
// Jadi 12,6V penuh -> 2,52V di pin, masih di bawah referensi ADC 3,3V.
#define RESISTOR_ATAS_KOHM 30.0f
#define RESISTOR_BAWAH_KOHM 7.5f
#define ADC_MAKSIMUM 4095.0f
#define TEGANGAN_REFERENSI_ADC_V 3.3f

// Ambang tegangan baterai (aki 12V): penuh ~12,6V, rendah ~11,0V.
#define AMBANG_BATERAI_RENDAH_V 11.0f

#define KONFIRMASI_PADAM_MS 500  // PLN harus padam 500 ms baru dianggap padam
#define INTERVAL_BACA_MS 200     // baca sensor tiap 200 ms
#define TIMEOUT_WIFI_MS 20000    // berhenti mencoba WiFi setelah 20 detik

// Pola buzzer: bunyi putus-putus saat pakai baterai, lebih cepat saat
// baterai rendah.
#define DURASI_BUNYI_MS 300
#define DURASI_DIAM_MS 700
#define DURASI_DIAM_BATERAI_RENDAH_MS 200

const char *WIFI_SSID = "NAMA_WIFI";
const char *WIFI_PASS = "PASSWORD_WIFI";
const char *BOT_TOKEN = "TOKEN_BOT_TELEGRAM";
const char *CHAT_ID = "CHAT_ID_TELEGRAM";

// ---------- STATUS ----------
enum StatusDaya { PLN, BATERAI };

StatusDaya statusSekarang = PLN;
unsigned long padamSejakMs = 0;     // awal PLN terdeteksi padam (belum terkonfirmasi)
unsigned long bacaTerakhirMs = 0;   // waktu baca sensor terakhir
unsigned long waktuBuzzerMs = 0;    // terakhir buzzer ganti kondisi
bool buzzerMenyala = false;
bool peringatanBateraiTerkirim = false;  // peringatan baterai rendah sudah terkirim
float teganganBateraiV = 12.6f;      // bacaan terakhir tegangan baterai

#if USE_TELEGRAM
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <ArduinoJson.h>

WiFiClientSecure telegramClient;
UniversalTelegramBot bot(BOT_TOKEN, telegramClient);

// Sambungkan WiFi (berhenti sendiri setelah TIMEOUT_WIFI_MS).
void sambungWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long mulai = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - mulai < TIMEOUT_WIFI_MS) {
    delay(250);
  }
}

// Kirim pesan Telegram; diam saja bila WiFi belum tersambung.
void kirimTelegram(const String &pesan) {
  if (WiFi.status() != WL_CONNECTED) return;
  bot.sendMessage(CHAT_ID, pesan, "");
}
#else
void kirimTelegram(const String &) {}
#endif

// Baca tegangan baterai (volt) dari ADC lewat pembagi tegangan.
float bacaTeganganBaterai() {
  int nilaiAdc = analogRead(PIN_BATERAI_ADC);
  float teganganPin = nilaiAdc * TEGANGAN_REFERENSI_ADC_V / ADC_MAKSIMUM;
  float rasioPembagi = RESISTOR_BAWAH_KOHM / (RESISTOR_ATAS_KOHM + RESISTOR_BAWAH_KOHM);
  return teganganPin / rasioPembagi;
}

// PLN menyala bila keluaran PC817 LOW (transistor optocoupler menghantar).
bool plnMenyala() {
  return digitalRead(PIN_DETEK_PLN) == LOW;
}

// Pindah beban ke baterai (relay ON, aktif LOW) atau kembali ke PLN.
void aturRelay(bool pakaiBaterai) {
  digitalWrite(PIN_RELAY, pakaiBaterai ? LOW : HIGH);
}

// Kendalikan buzzer + LED sesuai status. Dipanggil tiap loop
// (non-blocking: pola bunyi dijadwalkan dengan millis(), bukan delay).
void kendaliAlarm(StatusDaya status, bool bateraiRendah) {
  unsigned long sekarang = millis();
  if (status == PLN) {
    // PLN normal: LED hijau menyala, LED merah + buzzer mati.
    digitalWrite(PIN_LED_PLN, HIGH);
    digitalWrite(PIN_LED_BATERAI, LOW);
    digitalWrite(PIN_BUZZER, LOW);
    buzzerMenyala = false;
    return;
  }
  // Pakai baterai: LED merah menyala, LED hijau mati.
  digitalWrite(PIN_LED_PLN, LOW);
  digitalWrite(PIN_LED_BATERAI, HIGH);
  // Buzzer putus-putus; jeda lebih pendek bila baterai sudah rendah.
  unsigned long durasiDiam = bateraiRendah ? DURASI_DIAM_BATERAI_RENDAH_MS : DURASI_DIAM_MS;
  unsigned long durasi = buzzerMenyala ? DURASI_BUNYI_MS : durasiDiam;
  if (sekarang - waktuBuzzerMs >= durasi) {
    buzzerMenyala = !buzzerMenyala;
    waktuBuzzerMs = sekarang;
  }
  digitalWrite(PIN_BUZZER, buzzerMenyala ? HIGH : LOW);
}

// Tangani perubahan status PLN (dengan konfirmasi anti-kedip sesaat).
// Mengirim pesan Telegram SEKALI tiap kali status berubah.
void tanganiStatusPln() {
  unsigned long sekarang = millis();
  if (statusSekarang == PLN) {
    if (!plnMenyala()) {
      // PLN mulai padam: tunggu sampai terkonfirmasi.
      if (padamSejakMs == 0) {
        padamSejakMs = sekarang;
      } else if (sekarang - padamSejakMs >= KONFIRMASI_PADAM_MS) {
        statusSekarang = BATERAI;
        padamSejakMs = 0;
        aturRelay(true);
        peringatanBateraiTerkirim = false;
        kirimTelegram("Listrik PLN padam! Komputer sekarang jalan dari baterai 12V. Segera simpan pekerjaanmu.");
      }
    } else {
      padamSejakMs = 0;  // kedip sesaat saja, abaikan
    }
  } else {
    if (plnMenyala()) {
      statusSekarang = PLN;
      aturRelay(false);
      kirimTelegram("Listrik PLN kembali normal. Beban sudah pindah kembali ke PLN.");
    }
  }
}

// Peringatan baterai rendah, terkirim SEKALI selama status BATERAI.
void tanganiBateraiRendah() {
  if (statusSekarang != BATERAI) {
    peringatanBateraiTerkirim = false;
    return;
  }
  if (teganganBateraiV < AMBANG_BATERAI_RENDAH_V && !peringatanBateraiTerkirim) {
    peringatanBateraiTerkirim = true;
    String pesan = "Baterai UPS sudah rendah (";
    pesan += String(teganganBateraiV, 1);
    pesan += " V). Segera matikan komputer dengan aman!";
    kirimTelegram(pesan);
  }
}

// Tampilkan status ke Serial Monitor (untuk kalibrasi & debug).
void tampilkanStatus() {
  Serial.print(statusSekarang == PLN ? "PLN" : "BATERAI");
  Serial.print(" | Baterai: ");
  Serial.print(teganganBateraiV, 2);
  Serial.println(" V");
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_DETEK_PLN, INPUT_PULLUP);
  pinMode(PIN_BATERAI_ADC, INPUT);
  pinMode(PIN_RELAY, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED_PLN, OUTPUT);
  pinMode(PIN_LED_BATERAI, OUTPUT);
  digitalWrite(PIN_RELAY, HIGH);  // relay OFF: beban di PLN
  digitalWrite(PIN_BUZZER, LOW);
  digitalWrite(PIN_LED_PLN, HIGH);
  digitalWrite(PIN_LED_BATERAI, LOW);
  analogReadResolution(12);

#if USE_TELEGRAM
  telegramClient.setInsecure();
  sambungWiFi();
#endif
}

void loop() {
  unsigned long sekarang = millis();
  if (sekarang - bacaTerakhirMs >= INTERVAL_BACA_MS) {
    bacaTerakhirMs = sekarang;
    teganganBateraiV = bacaTeganganBaterai();
    tanganiStatusPln();
    tanganiBateraiRendah();
    tampilkanStatus();
  }

  bool bateraiRendah = teganganBateraiV < AMBANG_BATERAI_RENDAH_V;
  kendaliAlarm(statusSekarang, bateraiRendah);
}
