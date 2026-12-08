# UPS Mini ESP32 + Peringatan Telegram

Listrik PLN padam mendadak, komputer mati seketika dan pekerjaan yang
belum tersimpan ikut hilang? UPS mini ini mendeteksi padamnya PLN lewat
optocoupler PC817, langsung memindahkan beban ke baterai 12V lewat
relay, lalu mengirim peringatan ke Telegram — supaya kamu sempat
menyimpan pekerjaan sebelum baterai habis.

Video penjelasan (60 detik):
https://youtube.com/shorts/mR7A-pdcWXE

## Komponen

| Bagian | Keterangan |
|---|---|
| ESP32 DevKit | Otak alat, WiFi untuk Telegram |
| Optocoupler PC817 | Deteksi ada/tidaknya tegangan PLN (terisolasi) |
| Resistor 1k | Pembatas arus LED PC817 dari adaptor 12V |
| Relay 1 channel (aktif LOW) | Alih beban PLN ↔ baterai 12V |
| Baterai / aki 12V 7Ah | Cadangan saat PLN padam |
| Resistor 30k + 7,5k | Pembagi tegangan baca tegangan baterai |
| Buzzer aktif | Bunyi putus-putus saat pakai baterai |
| LED hijau + resistor 220 ohm | Menyala saat PLN normal |
| LED merah + resistor 220 ohm | Menyala saat pakai baterai |
| Adaptor 12V | Catu deteksi PLN (ikut padam saat PLN padam) |
| Adaptor 5V 2A (USB) | Catu ESP32 + relay |

## Wiring

| Dari | Ke |
|---|---|
| Adaptor 12V (+) | PC817 anoda via resistor 1k |
| PC817 katoda | GND |
| PC817 kolektor | ESP32 GPIO35 (INPUT_PULLUP; LOW = PLN menyala) |
| PC817 emitor | GND |
| Baterai 12V (+) | Pembagi 30k → GPIO34, lalu 7,5k → GND |
| Baterai 12V (-) | GND |
| Relay IN | ESP32 GPIO26 (aktif LOW) |
| Relay VCC | 5V |
| Relay GND | GND |
| Relay COM | Beban (komputer 12V) |
| Relay NO | Baterai 12V (+) |
| Relay NC | Adaptor 12V (+) |
| Buzzer (+) | ESP32 GPIO25 (aktif HIGH) |
| Buzzer (-) | GND |
| LED hijau (anoda) | ESP32 GPIO33 via resistor 220 ohm |
| LED merah (anoda) | ESP32 GPIO32 via resistor 220 ohm |
| LED (katoda) | GND |
| Adaptor 5V (+) | ESP32 VIN 5V + relay VCC |
| Adaptor 5V (-) | GND |
| Semua GND | Digabung |

Skema lengkap: [schematic.png](schematic.png)

## Cara kerja

1. Adaptor 12V dicolok ke stopkontak PLN, jadi ikut padam saat PLN
   padam. Selama adaptor menyala, LED di dalam PC817 menyala dan
   transistornya menghantar, sehingga GPIO35 terbaca LOW (PLN menyala).
2. Saat PLN padam, LED PC817 ikut mati dan GPIO35 naik ke HIGH. ESP32
   menunggu 500 ms (`KONFIRMASI_PADAM_MS`) supaya kedip sesaat tidak
   langsung dianggap padam.
3. Setelah terkonfirmasi, ESP32 mengaktifkan relay (LOW): kontak pindah
   dari NC (adaptor 12V) ke NO (baterai 12V), jadi beban tetap hidup
   dari baterai tanpa putus.
4. Buzzer berbunyi putus-putus, LED hijau padam dan LED merah menyala,
   dan pesan Telegram "Listrik PLN padam!" terkirim sekali.
5. Tegangan baterai dibaca terus lewat pembagi tegangan di GPIO34
   (12,6V penuh → 2,52V di pin). Bila turun di bawah 11,0V, buzzer
   berbunyi lebih cepat dan peringatan baterai rendah terkirim sekali.
6. Saat PLN kembali, relay lepas (beban kembali ke adaptor 12V), LED
   hijau menyala lagi, dan Telegram "Listrik PLN kembali normal"
   terkirim.

## Konfigurasi (di awal sketch)

- `USE_TELEGRAM` (1) — 1 = kirim peringatan Telegram, 0 = tanpa Telegram.
- `WIFI_SSID` / `WIFI_PASS` — nama dan kata sandi WiFi.
- `BOT_TOKEN` / `CHAT_ID` — token bot Telegram (dari @BotFather) dan ID chat tujuan.
- `AMBANG_BATERAI_RENDAH_V` (11.0) — peringatan baterai rendah di bawah tegangan ini.
- `KONFIRMASI_PADAM_MS` (500) — PLN harus padam selama ini baru dianggap padam.
- `RESISTOR_ATAS_KOHM` (30.0) / `RESISTOR_BAWAH_KOHM` (7.5) — pembagi tegangan baterai.
- `TIMEOUT_WIFI_MS` (20000) — berhenti mencoba WiFi setelah 20 detik.

## Library yang dibutuhkan

| Library | Versi | Keterangan |
|---|---|---|
| UniversalTelegramBot | 1.3.0 | Kirim pesan Telegram (hanya bila USE_TELEGRAM 1) |
| ArduinoJson | 6.21.5 | Dependensi UniversalTelegramBot, WAJIB v6 |

Library di atas juga tersedia sebagai ZIP di folder [`libraries/`](libraries/)
— install lewat Arduino IDE: Sketch → Include Library → Add .ZIP Library.

## Compile

```sh
arduino-cli compile --fqbn esp32:esp32:esp32 UpsMiniEsp32Telegram
```

Terverifikasi 8 Des 2026: sketch 1.074.269 byte (81% flash),
RAM 50.608 byte (15%), ESP32 core 4.0.0.

## Peringatan keselamatan

Rangkaian ini bekerja di sisi DC 12V saja. Jangan pernah menyambungkan
ESP32 langsung ke tegangan AC 220V. Deteksi PLN dilakukan lewat adaptor
12V yang dicolok ke stopkontak — saat PLN padam, adaptor ikut mati dan
PC817 ikut mati. Itulah yang dideteksi.

## Lisensi

MIT — lihat [LICENSE](LICENSE).
