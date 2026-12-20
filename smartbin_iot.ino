/*
  BINOVA SMART TRASH BIN
  ESP32-S3 CAM N16R8 + OV5640

  FITUR:
  1. HC-SR04: pengukuran kepenuhan tong
  2. LED hijau, LED merah, buzzer
  3. Tombol BOOT dan tombol scan Blynk
  4. Foto objek menggunakan OV5640
  5. Identifikasi objek menggunakan Gemini API
  6. OLED menampilkan status dan hasil scan
  7. Blynk mengirim data dan notifikasi
  8. Live Camera + pengaturan kamera melalui browser
*/

// =====================================================
// 1. BLYNK CONFIGURATION
// =====================================================

#define BLYNK_TEMPLATE_ID → "YOUR_TEMPLATE_ID"           // ID template dari Blynk Console
#define BLYNK_TEMPLATE_NAME "YOUR_TEMPLATE_NAME"         // nama template
#define BLYNK_AUTH_TOKEN "YOUR_BLYNK_AUTH_TOKEN"" // token device

#define BLYNK_PRINT Serial

#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <BlynkSimpleEsp32.h>

#include "esp_camera.h"
#include "esp_http_server.h"
#include "mbedtls/base64.h"

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

// =====================================================
// 2. WIFI DAN GEMINI
// =====================================================

const char* WIFI_SSID = "YOUR_WIFI_SSID";        // nama WiFi / hotspot HP (harus 2.4 GHz)
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";           // password WiFi
const char* API_KEY   = "YOUR_GEMINI_API_KEY""; // API key dari aistudio.google.com
const char* MODEL     = "YOUR_GEMINI_MODEL";   //


// =====================================================
// 3. PIN SENSOR DAN KOMPONEN
// =====================================================

#define OLED_SDA   1
#define OLED_SCL   2

#define TRIG_PIN   3
#define ECHO_PIN   21

#define BUZZER_PIN 48
#define LED_R_PIN  41
#define LED_G_PIN  42

#define BTN_SCAN   0

// =====================================================
// 4. PIN KAMERA OV5640 ESP32-S3 CAM
// =====================================================

#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1

#define XCLK_GPIO_NUM  15
#define SIOD_GPIO_NUM  4
#define SIOC_GPIO_NUM  5

#define Y9_GPIO_NUM    16
#define Y8_GPIO_NUM    17
#define Y7_GPIO_NUM    18
#define Y6_GPIO_NUM    12
#define Y5_GPIO_NUM    10
#define Y4_GPIO_NUM    8
#define Y3_GPIO_NUM    9
#define Y2_GPIO_NUM    11

#define VSYNC_GPIO_NUM 6
#define HREF_GPIO_NUM  7
#define PCLK_GPIO_NUM  13

// =====================================================
// 5. PENGATURAN TONG SAMPAH
// =====================================================

const float TINGGI_TONG_CM = 25.0;

const float BATAS_HAMPIR = 50.0;
const float BATAS_MERAH = 75.0;

// =====================================================
// 6. OBJEK DAN VARIABEL GLOBAL
// =====================================================

Adafruit_SSD1306 oled(128, 64, &Wire, -1);

httpd_handle_t camera_httpd = NULL;
httpd_handle_t stream_httpd = NULL;

SemaphoreHandle_t cameraMutex = NULL;

String hasilObjek = "-";
String hasilKategori = "-";

unsigned long lastUkur = 0;
unsigned long lastBuzzer = 0;
unsigned long lastBlynk = 0;
unsigned long lastReconnect = 0;

bool notifPenuhTerkirim = false;

volatile bool scanDariApp = false;
volatile bool scanInProgress = false;

volatile bool animAktif = false;
volatile bool animSelesai = true;

volatile int fase = 0;

bool oledReady = false;

// =====================================================
// 7. HTML LIVE CAMERA
// =====================================================

const char* CAMERA_HTML = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">

<title>BINOVA Camera</title>

<style>
body {
  font-family: Arial;
  background: #101820;
  color: white;
  text-align: center;
  margin: 15px;
}

.box {
  max-width: 640px;
  margin: auto;
  background: #202c35;M
  padding: 15px;
  border-radius: 12px;
}

img {
  width: 100%;
  max-width: 640px;
  border-radius: 10px;
  background: #222;
}

input, select, button {
  width: 100%;
  margin: 8px 0 15px;
  box-sizing: border-box;
}

button {
  padding: 12px;
  border: 0;
  border-radius: 8px;
  background: #16a085;
  color: white;
  font-size: 16px;
}

label {
  display: block;
  text-align: left;
}
</style>
</head>

<body>

<div class="box">

<h2>BINOVA LIVE CAMERA</h2>

<img id="camera" alt="Camera Stream">

<button onclick="toggleCamera()">
PAUSE / RESUME CAMERA
</button>

<h3>Camera Settings</h3>

<label>Resolusi</label>

<select onchange="control('framesize',this.value)">
<option value="0">QVGA 320x240</option>
<option value="1">VGA 640x480</option>
<option value="2" selected>SVGA 800x600</option>
<option value="3">XGA 1024x768</option>
<option value="4">UXGA 1600x1200</option>
</select>

<label>Brightness</label>

<input type="range" min="-2" max="2" value="0"
oninput="control('brightness',this.value)">

<label>Contrast</label>

<input type="range" min="-2" max="2" value="0"
oninput="control('contrast',this.value)">

<label>Saturation</label>

<input type="range" min="-2" max="2" value="0"
oninput="control('saturation',this.value)">

<label>JPEG Quality (angka kecil = kualitas lebih tinggi)</label>

<input type="range" min="10" max="30" value="12"
oninput="control('quality',this.value)">

</div>

<script>

let running = true;

const streamURL =
  'http://' + location.hostname + ':81/stream';

window.addEventListener('load', function() {
  document.getElementById('camera').src = streamURL;
});

function toggleCamera() {

  let cam = document.getElementById('camera');

  if (running) {
    cam.src = '';
    running = false;
  } else {
    cam.src = streamURL + '?t=' + Date.now();
    running = true;
  }
}

function control(name, value) {

  fetch('/control?var=' + name + '&val=' + value)
    .catch(err => console.log(err));

}

</script>

</body>
</html>
)rawliteral";

// =====================================================
// 8. BLYNK BUTTON
// =====================================================

BLYNK_WRITE(V5) {

  if (param.asInt() == 1) {
    scanDariApp = true;
  }

}

// =====================================================
// 9. LED DAN BUZZER
// =====================================================

void setLed(bool merah, bool hijau) {

  digitalWrite(LED_R_PIN, merah);
  digitalWrite(LED_G_PIN, hijau);

}

void beep(int jumlah) {

  for (int i = 0; i < jumlah; i++) {

    digitalWrite(BUZZER_PIN, HIGH);
    delay(120);

    digitalWrite(BUZZER_PIN, LOW);
    delay(120);

  }

}

// =====================================================
// 10. SENSOR HC-SR04
// =====================================================

float bacaJarakSekali() {

  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);

  digitalWrite(TRIG_PIN, LOW);

  long durasi = pulseIn(ECHO_PIN, HIGH, 30000);

  if (durasi == 0) {
    return -1;
  }

  return durasi * 0.0343 / 2.0;

}

float bacaJarakCm() {

  float total = 0;
  int valid = 0;

  for (int i = 0; i < 5; i++) {

    float jarak = bacaJarakSekali();

    if (jarak > 0) {
      total += jarak;
      valid++;
    }

    delay(30);

  }

  if (valid == 0) {
    return -1;
  }

  return total / valid;

}

// =====================================================
// 11. OLED
// =====================================================

void tampilStatus(float persen, const char* status) {

  if (!oledReady) return;

  oled.clearDisplay();

  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);

  oled.setCursor(0, 0);
  oled.println("SMART TRASH BIN");

  oled.setTextSize(2);

  oled.setCursor(0, 12);
  oled.print("Isi:");
  oled.print((int)persen);
  oled.println("%");

  oled.setTextSize(1);

  oled.setCursor(0, 32);
  oled.print("Status: ");
  oled.println(status);

  oled.setCursor(0, 44);
  oled.print("Ini: ");
  oled.println(hasilObjek);

  oled.setCursor(0, 54);
  oled.print("Jenis: ");
  oled.println(hasilKategori);

  oled.display();

}

void tampilPesan(const char* baris1, const char* baris2) {

  if (!oledReady) return;

  oled.clearDisplay();

  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);

  oled.setCursor(0, 20);
  oled.println(baris1);

  oled.setCursor(0, 36);
  oled.println(baris2);

  oled.display();

}

// =====================================================
// 12. KIRIM HASIL KE BLYNK
// =====================================================

void kirimHasilScan() {

  if (!Blynk.connected()) return;

  Blynk.virtualWrite(V2, hasilObjek);
  Blynk.virtualWrite(V3, hasilKategori);

}

// =====================================================
// 13. MEMBACA TEKS DARI JSON GEMINI
// =====================================================

bool ambilTeksGemini(const String& json, String& hasil) {

  int posisi = json.indexOf("\"text\"");

  if (posisi < 0) {
    return false;
  }

  int awal = json.indexOf(':', posisi);

  if (awal < 0) {
    return false;
  }

  awal = json.indexOf('"', awal + 1);

  if (awal < 0) {
    return false;
  }

  hasil = "";

  bool escape = false;

  for (int i = awal + 1; i < json.length(); i++) {

    char c = json[i];

    if (escape) {

      if (c == 'n') hasil += '\n';
      else if (c == 'r') hasil += '\r';
      else hasil += c;

      escape = false;
      continue;

    }

    if (c == '\\') {
      escape = true;
      continue;
    }

    if (c == '"') {
      return true;
    }

    hasil += c;

  }

  return false;

}

// =====================================================
// 14. PROSES SCAN GEMINI
// =====================================================

void prosesScan() {

  scanInProgress = true;
  fase = 1;

  // Beri waktu stream browser berhenti.
  delay(500);

  camera_fb_t* fb = nullptr;

  // Ambil gambar dengan mutex.
  if (xSemaphoreTake(cameraMutex, pdMS_TO_TICKS(10000)) == pdTRUE) {

    // Buang frame pertama agar mendapatkan frame terbaru.
    camera_fb_t* framePertama = esp_camera_fb_get();

    if (framePertama) {
      esp_camera_fb_return(framePertama);
    }

    fb = esp_camera_fb_get();

    xSemaphoreGive(cameraMutex);

  }

  if (!fb) {

    hasilObjek = "Kamera error";
    hasilKategori = "-";

    scanInProgress = false;
    return;

  }

  // Hitung kebutuhan buffer Base64.
  size_t b64Len = 4 * ((fb->len + 2) / 3) + 1;

  unsigned char* b64 =
    (unsigned char*)ps_malloc(b64Len);

  if (!b64) {

    esp_camera_fb_return(fb);

    hasilObjek = "Memori error";
    hasilKategori = "-";

    scanInProgress = false;
    return;

  }

  size_t outLen = 0;

  int encodeResult = mbedtls_base64_encode(
    b64,
    b64Len,
    &outLen,
    fb->buf,
    fb->len
  );

  esp_camera_fb_return(fb);

  if (encodeResult != 0) {

    free(b64);

    hasilObjek = "Encode error";
    hasilKategori = "-";

    scanInProgress = false;
    return;

  }

  // Susun JSON request Gemini.
  String awal =
    "{\"contents\":[{\"parts\":[{\"text\":\""
    "Identifikasi satu objek utama di foto ini. "
    "Jawab HANYA dengan format NAMA|KATEGORI. "
    "NAMA maksimal 3 kata. "
    "KATEGORI pilih salah satu: Organik, Anorganik, Elektronik, B3."
    "\"},{\"inline_data\":{\"mime_type\":\"image/jpeg\",\"data\":\"";

  String akhir = "\"}}]}]}";

  size_t total =
    awal.length() + outLen + akhir.length() + 1;

  char* body = (char*)ps_malloc(total);

  if (!body) {

    free(b64);

    hasilObjek = "Memori error";
    hasilKategori = "-";

    scanInProgress = false;
    return;

  }

  memcpy(body, awal.c_str(), awal.length());

  memcpy(
    body + awal.length(),
    b64,
    outLen
  );

  memcpy(
    body + awal.length() + outLen,
    akhir.c_str(),
    akhir.length() + 1
  );

  free(b64);

  // ===================================================
  // Kirim foto ke Gemini API
  // ===================================================

  fase = 2;

  WiFiClientSecure client;

  // Untuk pengujian awal.
  // Produksi sebaiknya menggunakan validasi sertifikat.
  client.setInsecure();

  HTTPClient http;

  String url =
    String("https://generativelanguage.googleapis.com/v1beta/models/") +
    MODEL +
    ":generateContent?key=" +
    API_KEY;

  if (!http.begin(client, url)) {

    free(body);

    hasilObjek = "HTTP gagal";
    hasilKategori = "-";

    scanInProgress = false;
    return;

  }

  http.addHeader("Content-Type", "application/json");
  http.setTimeout(45000);

  int kode = http.POST(
    (uint8_t*)body,
    total - 1
  );

  free(body);

  if (kode != 200) {

    Serial.print("Gemini HTTP error: ");
    Serial.println(kode);

    if (kode > 0) {
      Serial.println(http.getString());
    }

    hasilObjek = "Error " + String(kode);
    hasilKategori = "-";

    http.end();

    scanInProgress = false;
    return;

  }

  String response = http.getString();

  http.end();

  // ===================================================
  // Parsing jawaban Gemini
  // ===================================================

  String teks;

  if (!ambilTeksGemini(response, teks)) {

    Serial.println("Jawaban Gemini tidak ditemukan.");
    Serial.println(response);

    hasilObjek = "Tdk dikenali";
    hasilKategori = "-";

    scanInProgress = false;
    return;

  }

  teks.trim();

  int pemisah = teks.indexOf('|');

  if (pemisah > 0) {

    hasilObjek = teks.substring(0, pemisah);
    hasilKategori = teks.substring(pemisah + 1);

    hasilObjek.trim();
    hasilKategori.trim();

  } else {

    hasilObjek = teks;
    hasilKategori = "-";

  }

  if (hasilObjek.length() > 14) {
    hasilObjek = hasilObjek.substring(0, 14);
  }

  Serial.print("Objek: ");
  Serial.println(hasilObjek);

  Serial.print("Kategori: ");
  Serial.println(hasilKategori);

  scanInProgress = false;

}

// =====================================================
// 15. ANIMASI OLED SAAT SCAN
// =====================================================

void taskAnimasi(void* param) {

  int y = 14;
  int arah = 3;
  int sweep = 0;

  const int L = 10;

  while (animAktif) {

    oled.clearDisplay();

    // Bracket scanner.
    oled.drawFastHLine(0, 0, L, SSD1306_WHITE);
    oled.drawFastVLine(0, 0, L, SSD1306_WHITE);

    oled.drawFastHLine(118, 0, L, SSD1306_WHITE);
    oled.drawFastVLine(127, 0, L, SSD1306_WHITE);

    oled.drawFastHLine(0, 63, L, SSD1306_WHITE);
    oled.drawFastVLine(0, 54, L, SSD1306_WHITE);

    oled.drawFastHLine(118, 63, L, SSD1306_WHITE);
    oled.drawFastVLine(127, 54, L, SSD1306_WHITE);

    // Garis scan.
    y += arah;

    if (y >= 48 || y <= 14) {
      arah = -arah;
    }

    oled.drawFastHLine(4, y, 120, SSD1306_WHITE);

    oled.setTextSize(1);
    oled.setCursor(14, 3);

    if (fase == 1) {
      oled.print("MEMOTRET...");
    } else {
      oled.print("ANALISA AI...");
    }

    // Progress bar.
    oled.drawRect(14, 53, 100, 7, SSD1306_WHITE);

    if (fase == 1) {

      oled.fillRect(16, 55, 30, 3, SSD1306_WHITE);

    } else {

      sweep = (sweep + 6) % 70;

      oled.fillRect(
        16 + sweep,
        55,
        20,
        3,
        SSD1306_WHITE
      );

    }

    oled.display();

    vTaskDelay(pdMS_TO_TICKS(50));

  }

  animSelesai = true;

  vTaskDelete(NULL);

}

// =====================================================
// 16. TAMPILKAN HASIL SCAN
// =====================================================

void tampilHasil() {

  if (!oledReady) return;

  oled.clearDisplay();

  oled.setTextColor(SSD1306_WHITE);

  oled.drawRect(0, 0, 128, 64, SSD1306_WHITE);

  oled.setTextSize(1);
  oled.setCursor(32, 4);

  oled.print("HASIL SCAN");

  oled.drawFastHLine(0, 14, 128, SSD1306_WHITE);

  oled.setTextSize(
    hasilObjek.length() <= 10 ? 2 : 1
  );

  oled.setCursor(6, 24);
  oled.println(hasilObjek);

  oled.setTextSize(1);

  oled.setCursor(6, 48);
  oled.print("Jenis: ");
  oled.print(hasilKategori);

  oled.display();

  beep(1);

  delay(4000);

}

// =====================================================
// 17. SCAN LENGKAP
// =====================================================

void scanObjek() {

  animAktif = true;
  animSelesai = false;

  BaseType_t taskResult = xTaskCreatePinnedToCore(
    taskAnimasi,
    "anim",
    4096,
    NULL,
    1,
    NULL,
    0
  );

  if (taskResult != pdPASS) {

    animAktif = false;
    animSelesai = true;

    Serial.println("Task animasi gagal dibuat.");

  }

  prosesScan();

  animAktif = false;

  while (!animSelesai) {
    delay(10);
  }

  tampilHasil();

}

// =====================================================
// 18. HALAMAN WEB KAMERA
// =====================================================

esp_err_t index_handler(httpd_req_t *req) {

  httpd_resp_set_type(req, "text/html");

  return httpd_resp_send(
    req,
    CAMERA_HTML,
    HTTPD_RESP_USE_STRLEN
  );

}

// =====================================================
// 19. KONTROL KAMERA
// =====================================================

esp_err_t control_handler(httpd_req_t *req) {

  if (scanInProgress) {
    return httpd_resp_send_500(req);
  }

  char query[100];
  char variable[32];
  char value[16];

  if (
    httpd_req_get_url_query_str(
      req,
      query,
      sizeof(query)
    ) != ESP_OK
  ) {
    return httpd_resp_send_404(req);
  }

 if (
  httpd_query_key_value(
    query,
    "var",
    variable,
    sizeof(variable)
  ) != ESP_OK
) {
  return httpd_resp_send_err(
    req,
    HTTPD_400_BAD_REQUEST,
    "Bad Request"
  );
}

if (
  httpd_query_key_value(
    query,
    "val",
    value,
    sizeof(value)
  ) != ESP_OK
) {
  return httpd_resp_send_err(
    req,
    HTTPD_400_BAD_REQUEST,
    "Bad Request"
  );
}

  int val = atoi(value);

  if (
    xSemaphoreTake(
      cameraMutex,
      pdMS_TO_TICKS(3000)
    ) != pdTRUE
  ) {
    return httpd_resp_send_500(req);
  }

  sensor_t* s = esp_camera_sensor_get();

  if (!s) {

    xSemaphoreGive(cameraMutex);

    return httpd_resp_send_500(req);

  }

  if (strcmp(variable, "framesize") == 0) {

    switch (val) {

      case 0:
        s->set_framesize(s, FRAMESIZE_QVGA);
        break;

      case 1:
        s->set_framesize(s, FRAMESIZE_VGA);
        break;

      case 2:
        s->set_framesize(s, FRAMESIZE_SVGA);
        break;

      case 3:
        s->set_framesize(s, FRAMESIZE_XGA);
        break;

      case 4:
        s->set_framesize(s, FRAMESIZE_UXGA);
        break;

    }

  }

  else if (strcmp(variable, "brightness") == 0) {

    s->set_brightness(s, constrain(val, -2, 2));

  }

  else if (strcmp(variable, "contrast") == 0) {

    s->set_contrast(s, constrain(val, -2, 2));

  }

  else if (strcmp(variable, "saturation") == 0) {

    s->set_saturation(s, constrain(val, -2, 2));

  }

  else if (strcmp(variable, "quality") == 0) {

    s->set_quality(s, constrain(val, 10, 30));

  }

  xSemaphoreGive(cameraMutex);

  httpd_resp_set_type(req, "text/plain");

  return httpd_resp_sendstr(req, "OK");

}

// =====================================================
// 20. LIVE CAMERA STREAM
// =====================================================

esp_err_t stream_handler(httpd_req_t *req) {

  httpd_resp_set_type(
    req,
    "multipart/x-mixed-replace;boundary=frame"
  );

  while (!scanInProgress) {

    if (
      xSemaphoreTake(
        cameraMutex,
        pdMS_TO_TICKS(3000)
      ) != pdTRUE
    ) {
      break;
    }

    camera_fb_t* fb = esp_camera_fb_get();

    if (!fb) {

      xSemaphoreGive(cameraMutex);
      break;

    }

    char header[128];

    int headerLen = snprintf(
      header,
      sizeof(header),
      "--frame\r\n"
      "Content-Type: image/jpeg\r\n"
      "Content-Length: %u\r\n\r\n",
      (unsigned int)fb->len
    );

    esp_err_t res = httpd_resp_send_chunk(
      req,
      header,
      headerLen
    );

    if (res == ESP_OK) {

      res = httpd_resp_send_chunk(
        req,
        (const char*)fb->buf,
        fb->len
      );

    }

    if (res == ESP_OK) {

      res = httpd_resp_send_chunk(
        req,
        "\r\n",
        2
      );

    }

    esp_camera_fb_return(fb);

    xSemaphoreGive(cameraMutex);

    if (res != ESP_OK) {
      break;
    }

    vTaskDelay(pdMS_TO_TICKS(40));

  }

  return ESP_OK;

}

// =====================================================
// 21. START CAMERA WEB SERVER
// =====================================================

void startCameraServer() {

  // Server halaman web dan kontrol: port 80.
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();

  config.server_port = 80;
  config.ctrl_port = 32768;

  httpd_uri_t index_uri = {};

  index_uri.uri = "/";
  index_uri.method = HTTP_GET;
  index_uri.handler = index_handler;

  httpd_uri_t control_uri = {};

  control_uri.uri = "/control";
  control_uri.method = HTTP_GET;
  control_uri.handler = control_handler;

  if (httpd_start(&camera_httpd, &config) == ESP_OK) {

    httpd_register_uri_handler(
      camera_httpd,
      &index_uri
    );

    httpd_register_uri_handler(
      camera_httpd,
      &control_uri
    );

    Serial.println("Camera control server started.");

  } else {

    Serial.println("Camera control server gagal.");

  }

  // Server stream terpisah: port 81.
  httpd_config_t streamConfig = HTTPD_DEFAULT_CONFIG();

  streamConfig.server_port = 81;
  streamConfig.ctrl_port = 32769;

  httpd_uri_t stream_uri = {};

  stream_uri.uri = "/stream";
  stream_uri.method = HTTP_GET;
  stream_uri.handler = stream_handler;

  if (httpd_start(&stream_httpd, &streamConfig) == ESP_OK) {

    httpd_register_uri_handler(
      stream_httpd,
      &stream_uri
    );

    Serial.println("Camera stream server started.");

  } else {

    Serial.println("Camera stream server gagal.");

  }

}

// =====================================================
// 22. SETUP
// =====================================================

void setup() {

  Serial.begin(115200);

  // Konfigurasi pin.
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  pinMode(BUZZER_PIN, OUTPUT);

  pinMode(LED_R_PIN, OUTPUT);
  pinMode(LED_G_PIN, OUTPUT);

  pinMode(BTN_SCAN, INPUT_PULLUP);

  digitalWrite(BUZZER_PIN, LOW);

  setLed(false, false);

  // ===================================================
  // Inisialisasi kamera
  // ===================================================

  camera_config_t cfg = {};

  cfg.ledc_channel = LEDC_CHANNEL_0;
  cfg.ledc_timer = LEDC_TIMER_0;

  cfg.pin_d0 = Y2_GPIO_NUM;
  cfg.pin_d1 = Y3_GPIO_NUM;
  cfg.pin_d2 = Y4_GPIO_NUM;
  cfg.pin_d3 = Y5_GPIO_NUM;
  cfg.pin_d4 = Y6_GPIO_NUM;
  cfg.pin_d5 = Y7_GPIO_NUM;
  cfg.pin_d6 = Y8_GPIO_NUM;
  cfg.pin_d7 = Y9_GPIO_NUM;

  cfg.pin_xclk = XCLK_GPIO_NUM;
  cfg.pin_pclk = PCLK_GPIO_NUM;

  cfg.pin_vsync = VSYNC_GPIO_NUM;
  cfg.pin_href = HREF_GPIO_NUM;

  cfg.pin_sccb_sda = SIOD_GPIO_NUM;
  cfg.pin_sccb_scl = SIOC_GPIO_NUM;

  cfg.pin_pwdn = PWDN_GPIO_NUM;
  cfg.pin_reset = RESET_GPIO_NUM;

  cfg.xclk_freq_hz = 20000000;

  cfg.pixel_format = PIXFORMAT_JPEG;

  cfg.frame_size = FRAMESIZE_SVGA;
  cfg.jpeg_quality = 12;

  cfg.fb_count = 1;

  cfg.fb_location = CAMERA_FB_IN_PSRAM;
  cfg.grab_mode = CAMERA_GRAB_LATEST;

  esp_err_t err = esp_camera_init(&cfg);

  if (err != ESP_OK) {

    Serial.printf(
      "Kamera gagal diinisialisasi: 0x%x\n",
      err
    );

    while (true) {
      delay(1000);
    }

  }

  Serial.println("Kamera berhasil diinisialisasi.");

  // Buat mutex setelah kamera berhasil.
  cameraMutex = xSemaphoreCreateMutex();

  if (cameraMutex == NULL) {

    Serial.println("Camera mutex gagal dibuat!");

    esp_camera_deinit();

    while (true) {
      delay(1000);
    }

  }

  Serial.println("Camera mutex berhasil dibuat.");

  // ===================================================
  // Inisialisasi OLED
  // ===================================================

  Wire.begin(OLED_SDA, OLED_SCL);

  if (!oled.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {

    Serial.println("OLED tidak terdeteksi.");

    while (true) {
      delay(1000);
    }

  }

  oledReady = true;

  tampilPesan(
    "BINOVA SMART BIN",
    "Menyambung WiFi..."
  );

  // ===================================================
  // Koneksi WiFi
  // ===================================================

  WiFi.mode(WIFI_STA);

  WiFi.setAutoReconnect(true);

  WiFi.begin(WIFI_SSID, WIFI_PASS);

  unsigned long waktuMulai = millis();

  while (
    WiFi.status() != WL_CONNECTED &&
    millis() - waktuMulai < 15000
  ) {

    delay(300);

  }

  if (WiFi.status() == WL_CONNECTED) {

    Serial.println("WiFi connected.");

    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());

    // Mulai server kamera.
    startCameraServer();

    Serial.print("BINOVA Camera URL: http://");
    Serial.println(WiFi.localIP());

  } else {

    Serial.println("WiFi gagal terhubung.");

  }

  // ===================================================
  // Koneksi Blynk
  // ===================================================

  Blynk.config(BLYNK_AUTH_TOKEN);

  if (WiFi.status() == WL_CONNECTED) {

    tampilPesan(
      "WiFi OK",
      "Menyambung Blynk..."
    );

    bool blynkOk = Blynk.connect(8000);

    if (blynkOk) {

      tampilPesan(
        "WiFi OK",
        "Blynk OK"
      );

      Serial.println("Blynk connected.");

    } else {

      tampilPesan(
        "WiFi OK",
        "Blynk GAGAL"
      );

      Serial.println("Blynk gagal terhubung.");

    }

  } else {

    tampilPesan(
      "WiFi GAGAL",
      "Blynk tidak aktif"
    );

  }

  beep(2);

  delay(1000);

  Serial.println("BINOVA siap.");

}

// =====================================================
// 23. LOOP UTAMA
// =====================================================

void loop() {

  // ===================================================
  // Jaga koneksi Blynk
  // ===================================================

  if (WiFi.status() == WL_CONNECTED) {

    if (Blynk.connected()) {

      Blynk.run();

    }

    else if (millis() - lastReconnect > 10000) {

      lastReconnect = millis();

      Blynk.connect(3000);

    }

  }

  // ===================================================
  // Cek permintaan scan
  // ===================================================

  bool mintaScan = scanDariApp;

  if (digitalRead(BTN_SCAN) == LOW) {

    delay(50);

    if (digitalRead(BTN_SCAN) == LOW) {

      mintaScan = true;

      while (digitalRead(BTN_SCAN) == LOW) {
        delay(10);
      }

    }

  }

  if (mintaScan) {

    scanDariApp = false;

    if (WiFi.status() == WL_CONNECTED) {

      scanObjek();

      kirimHasilScan();

    } else {

      hasilObjek = "No WiFi";
      hasilKategori = "-";

      tampilPesan(
        "Scan gagal",
        "WiFi tidak aktif"
      );

    }

    if (Blynk.connected()) {

      Blynk.virtualWrite(V5, 0);

    }

  }

  // ===================================================
  // Ukur kepenuhan tong setiap 500 ms
  // ===================================================

  if (millis() - lastUkur >= 500) {

    lastUkur = millis();

    float jarak = bacaJarakCm();

    if (jarak < 0) {

      tampilPesan(
        "Sensor error",
        "Cek wiring HC-SR04"
      );

      return;

    }

    float persen =
      (TINGGI_TONG_CM - jarak) /
      TINGGI_TONG_CM * 100.0;

    persen = constrain(persen, 0, 100);

    const char* statusTxt;

    // =================================================
    // Kondisi PENUH
    // =================================================

    if (persen >= BATAS_MERAH) {

      statusTxt = "PENUH!";

      setLed(true, false);

      if (millis() - lastBuzzer > 5000) {

        beep(3);

        lastBuzzer = millis();

      }

      if (
        !notifPenuhTerkirim &&
        Blynk.connected()
      ) {

        Blynk.logEvent(
          "tong_penuh",
          "Tong sampah penuh! Segera dikosongkan."
        );

        notifPenuhTerkirim = true;

      }

    }

    // =================================================
    // Kondisi HAMPIR PENUH
    // =================================================

    else if (persen >= BATAS_HAMPIR) {

      statusTxt = "HAMPIR";

      static bool kedip = false;

      kedip = !kedip;

      setLed(false, kedip);

    }

    // =================================================
    // Kondisi AMAN
    // =================================================

    else {

      statusTxt = "AMAN";

      setLed(false, true);

    }

    // Reset notifikasi ketika tong mulai kosong.
    if (persen < BATAS_MERAH - 5) {

      notifPenuhTerkirim = false;

    }

    // Tampilkan status ke OLED.
    tampilStatus(persen, statusTxt);

    // =================================================
    // Kirim data ke Blynk setiap 2 detik
    // =================================================

    if (
      millis() - lastBlynk >= 2000 &&
      Blynk.connected()
    ) {

      lastBlynk = millis();

      Blynk.virtualWrite(V0, (int)persen);
      Blynk.virtualWrite(V1, statusTxt);
      Blynk.virtualWrite(V4, jarak);

    }

    Serial.printf(
      "Jarak: %.1f cm | Isi: %.0f%% | Status: %s\n",
      jarak,
      persen,
      statusTxt
    );

  }

}
