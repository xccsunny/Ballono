/* Ballono_14B: independent latching vision switch + priority push-to-talk dialogue.
 * XIAO ESP32-S3 Sense + MAX98357A + 8-ohm speaker.
 * Requires Arduino-ESP32 3.x, PSRAM enabled, and Gateway V8.
 * D7 / GPIO44 -> PTT button -> GND. Hold to record, release to reply.
 * D8 / GPIO7 -> latching switch -> GND. LOW = vision ON. Do not use microSD.
 * Commands: m = reset dialogue, w = network config, s = streaming/buffered, v = show physical camera state, t = TTS, r = voice-only, +/- = volume, n = normalization.
 * Private network/device token stored locally in NVS after one-time Serial setup.
 * Bench test only: use non-personal objects/adult test audio.
 * Background observation is a periodic single JPEG; no autonomous speech yet.
 * Switching OFF stops new image requests; cloud requests already started cannot be recalled.
 */
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <cstdlib>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <ESP_I2S.h>
#include "esp_camera.h"
#include "esp_err.h"
#include <math.h>
#include <string.h>

// Handover: no private network defaults; new NVS namespace avoids loading the old settings.
// NVS stores one configuration record, not any conversation history.
String ssid;
String password;
String gatewayURL;
String deviceToken;
const char* CONFIG_NAMESPACE = "ballono-14b";
const char* CONFIG_KEY = "config";

// Known working PDM microphone pins.
const int MIC_CLK = 42;
const int MIC_DATA = 41;
// Known working external I2S speaker pins.
const int SPK_BCLK = 1;  // D0
const int SPK_LRC = 2;   // D1
const int SPK_DOUT = 4;  // D3
const int PTT_PIN = 44;   // XIAO D7, normally-open button to GND
const int VISION_PIN = 7;  // XIAO D8, latching switch to GND; no microSD
const unsigned long BUTTON_DEBOUNCE_MS = 30;
const unsigned long VISION_DEBOUNCE_MS = 35;
const unsigned long BACKGROUND_INTERVAL_MS = 3000;

const uint32_t RECORD_RATE = 16000;
const uint32_t PLAYBACK_RATE = 24000;
const uint32_t RECORD_SECONDS = 5;
const size_t RECORD_BYTES = RECORD_RATE * RECORD_SECONDS * sizeof(int16_t);
const size_t MAX_RECORD_BYTES = RECORD_RATE * 10 * sizeof(int16_t);
const size_t MIN_RECORD_BYTES = RECORD_RATE * sizeof(int16_t) * 3 / 10;
const size_t MAX_PLAYBACK_BYTES = 2880000;
const size_t PLAYER_FRAMES = 240;
const size_t MAX_IMAGE_BYTES = 512 * 1024;
const size_t FUSED_HEADER_BYTES = 12;
const size_t STREAM_BUFFER_BYTES = 65536; // ~1.36 s at 24 kHz mono PCM
const size_t STREAM_START_BYTES = 14400; // 300 ms initial/rebuffer cushion
const uint32_t STREAM_FRAME_MAX = 8192;

I2SClass microphone;
I2SClass speaker;
uint8_t* recordBuffer = nullptr;
int16_t speakerBuffer[PLAYER_FRAMES * 2];
float volume = 0.70f;
bool normalizeEnabled = true;
bool streamEnabled = true; // s toggles the verified buffered playback path.
// Main loop owns the camera; background task only owns a copied JPEG.
std::atomic<bool> visionEnabled{false};
std::atomic<bool> audioTurnBusy{false};
std::atomic<bool> visionInFlight{false};
std::atomic<uint32_t> visionGeneration{0};
struct VisionJob {
  uint8_t* jpeg;
  size_t bytes;
  uint32_t generation;
  uint32_t sequence;
};
QueueHandle_t visionQueue = nullptr;
bool backgroundWorkerReady = false;
bool backgroundCameraReady = false;
bool lastVisionRaw = false;
unsigned long visionRawChange = 0;
unsigned long nextBackgroundCapture = 0;
unsigned long nextCameraRetry = 0;
unsigned long nextWifiRetry = 0;
uint32_t backgroundSequence = 0;
unsigned long processingStarted = 0;
bool lastRawPressed = false;
bool stablePressed = false;
unsigned long lastButtonChange = 0;

void printHelp() {
  Serial.println("\nCommands:");
  Serial.println("t : Test DeepSeek TTS");
  Serial.println("r : Record 5 seconds and get VOICE-ONLY reply");
  Serial.println("v : Show camera switch status (D8 controls ON/OFF)");
  Serial.println("s : Toggle STREAMING / BUFFERED playback");
  Serial.println("m : Clear conversation memory (start a new participant/session)");
  Serial.println("w : Change WiFi / Gateway / device token in local flash");
  Serial.println("BUTTON (D7): Hold to record, release to send (max 10 s)");
  Serial.println("SWITCH (D8): ON = observe periodically and use image in PTT; OFF = voice only");
  Serial.println("+ : Increase playback volume");
  Serial.println("- : Decrease playback volume");
  Serial.println("n : Toggle quiet-audio normalization");
  Serial.println("? : Show commands");
  Serial.print("Volume (digital amplitude): ");
  Serial.print((int)roundf(volume * 100));
  Serial.println("%");
  Serial.print("Quiet-audio normalization: ");
  Serial.println(normalizeEnabled ? "ON" : "OFF");
  Serial.print("Button mode: ");
  Serial.println(visionEnabled.load() && digitalRead(VISION_PIN) == LOW ? "VOICE + IMAGE (ON)" : "VOICE ONLY (camera OFF)");
  Serial.print("Playback mode: "); Serial.println(streamEnabled ? "STREAMING" : "BUFFERED");
}

// Network config is a four-line record, written as one NVS string.
// Arduino Serial Monitor must use Newline (or Both NL & CR).
String readConfigLine(const char* prompt, const String& previous) {
  Serial.println(prompt);
  if (previous.length() > 0) Serial.println("Enter - to keep existing/default value.");
  String line;
  line.reserve(256);
  bool overflow = false;
  while (true) {
    while (Serial.available()) {
      char c = (char)Serial.read();
      if (c == '\r') continue;
      if (c == '\n') {
        if (overflow) {
          Serial.println("Input too long. Try again.");
          line = "";
          overflow = false;
          continue;
        }
        if (line.length() == 0) continue; // Ignore trailing newline from 'w'.
        if (line == "-" && previous.length() > 0) return previous;
        return line;
      }
      if (line.length() < 255) line += c;
      else overflow = true;
    }
    delay(10);
  }
}

bool validNetworkConfig(const String& network, const String& pass,
                        const String& host, const String& token) {
  return network.length() > 0 && network.length() <= 32 &&
         pass.length() >= 8 && pass.length() <= 64 &&
         host.startsWith("http://") && host.length() > 7 && host.length() <= 120 &&
         host.indexOf(' ') < 0 && token != "-" && token.length() > 0 && token.length() <= 128;
}

bool loadNetworkConfig() {
  Preferences prefs;
  if (!prefs.begin(CONFIG_NAMESPACE, true)) return false;
  String packed = prefs.getString(CONFIG_KEY, "");
  prefs.end();
  int a = packed.indexOf('\n');
  if (a < 0) return false;
  int b = packed.indexOf('\n', a + 1);
  if (b < 0) return false;
  int c = packed.indexOf('\n', b + 1);
  if (c < 0) return false;
  String network = packed.substring(0, a);
  String pass = packed.substring(a + 1, b);
  String host = packed.substring(b + 1, c);
  String token = packed.substring(c + 1);
  if (!validNetworkConfig(network, pass, host, token)) return false;
  ssid = network;
  password = pass;
  gatewayURL = host;
  deviceToken = token;
  Serial.println("Network configuration loaded from local flash.");
  return true;
}

bool configureNetwork() {
  Serial.println("\n===== ONE-TIME NETWORK SETUP =====");
  Serial.println("Set Serial Monitor line ending to Newline.");
  Serial.println("Values are not printed back by the firmware.");
  Serial.println("Enter your own trusted WiFi SSID and password.");
  String network = readConfigLine("WiFi SSID:", ssid);
  String pass = readConfigLine("WiFi password:", password);
  String host = readConfigLine("Gateway URL (e.g. http://192.168.1.100:8000):", gatewayURL);
  String token = readConfigLine("Ballono device token:", deviceToken);
  host.trim();
  token.trim();
  while (host.endsWith("/")) host.remove(host.length()-1);
  if (!validNetworkConfig(network, pass, host, token)) {
    Serial.println("Invalid configuration. No changes saved.");
    return false;
  }
  Preferences prefs;
  if (!prefs.begin(CONFIG_NAMESPACE, false)) {
    Serial.println("Could not open NVS. No changes saved.");
    return false;
  }
  String packed = network + "\n" + pass + "\n" + host + "\n" + token;
  size_t saved = prefs.putString(CONFIG_KEY, packed);
  prefs.end();
  if (saved == 0) {
    Serial.println("NVS save FAILED.");
    return false;
  }
  ssid = network;
  password = pass;
  gatewayURL = host;
  deviceToken = token;
  Serial.println("Network configuration saved to local flash.");
  return true;
}

bool connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return true;
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), password.c_str());
  Serial.print("Connecting to WiFi");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 30000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi connection FAILED!");
    return false;
  }
  Serial.print("ESP32 IP: ");
  Serial.println(WiFi.localIP());
  return true;
}

bool initCamera() {
  if (!psramFound()) {
    Serial.println("PSRAM not detected. Enable OPI PSRAM in Tools.");
    return false;
  }

  // Official XIAO ESP32-S3 Sense camera wiring.
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_pwdn = -1;
  config.pin_reset = -1;
  config.pin_xclk = 10;
  config.pin_sccb_sda = 40;
  config.pin_sccb_scl = 39;
  config.pin_d7 = 48;
  config.pin_d6 = 11;
  config.pin_d5 = 12;
  config.pin_d4 = 14;
  config.pin_d3 = 16;
  config.pin_d2 = 18;
  config.pin_d1 = 17;
  config.pin_d0 = 15;
  config.pin_vsync = 38;
  config.pin_href = 47;
  config.pin_pclk = 13;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = FRAMESIZE_VGA; // 640 x 480
  config.jpeg_quality = 12;
  config.fb_count = 1;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera initialization FAILED: 0x%X (%s)\n", (unsigned)err, esp_err_to_name(err));
    return false;
  }
  Serial.println("Camera initialized successfully!");
  sensor_t* sensor = esp_camera_sensor_get();
  if (sensor) Serial.printf("Sensor PID: 0x%04X\n", (unsigned)sensor->id.PID);
  return true;
}


// Physical switch is authoritative. OFF is immediate; ON requires a stable LOW.
bool visionSwitchActive() {
  return visionEnabled.load() && digitalRead(VISION_PIN) == LOW;
}

bool backgroundAllowed(uint32_t epoch) {
  return visionSwitchActive() && !audioTurnBusy.load() &&
         digitalRead(PTT_PIN) == HIGH && visionGeneration.load() == epoch;
}

bool timeDue(unsigned long when) {
  return (int32_t)(millis() - when) >= 0;
}

void updateVisionSwitch() {
  bool raw = digitalRead(VISION_PIN) == LOW;
  unsigned long now = millis();
  if (raw != lastVisionRaw) {
    lastVisionRaw = raw;
    visionRawChange = now;
  }
  bool desired = raw && now - visionRawChange >= VISION_DEBOUNCE_MS;
  // Do not disable an already-enabled switch during a stable LOW.
  if (visionEnabled.load() == desired) return;
  visionGeneration.fetch_add(1);
  visionEnabled.store(desired);
  nextBackgroundCapture = now;
  nextCameraRetry = now;
  Serial.println(desired ? "\nVISION ON: continuous observation enabled."
                         : "\nVISION OFF: no new images; outstanding results invalidated.");
}

void stopBackgroundCamera() {
  if (!backgroundCameraReady) return;
  esp_err_t status = esp_camera_deinit();
  backgroundCameraReady = false;
  Serial.printf("Background camera stopped: 0x%X\n", (unsigned)status);
}

void beginAudioTurn() {
  // Cancel local/queued background work; an already-started request can finish.
  audioTurnBusy.store(true);
  visionGeneration.fetch_add(1);
  stopBackgroundCamera();
  Serial.println("Audio priority: background vision paused.");
}

void endAudioTurn() {
  audioTurnBusy.store(false);
  nextBackgroundCapture = millis();
  nextCameraRetry = millis();
  updateVisionSwitch();
  if (visionSwitchActive()) Serial.println("Audio turn finished; resuming background observation.");
}

void visionWorker(void*) {
  VisionJob job;
  for (;;) {
    if (xQueueReceive(visionQueue, &job, portMAX_DELAY) != pdTRUE) continue;
    if (backgroundAllowed(job.generation) && WiFi.status() == WL_CONNECTED) {
      WiFiClient client;
      HTTPClient http;
      if (http.begin(client, gatewayURL + "/vision")) {
        http.setConnectTimeout(5000);
        http.setTimeout(20000);
        http.addHeader("Content-Type", "image/jpeg");
        http.addHeader("X-Ballono-Token", deviceToken);
        if (backgroundAllowed(job.generation)) {
          unsigned long start = millis();
          Serial.printf("Background frame %lu -> AI (%u bytes)\n",
                        (unsigned long)job.sequence, (unsigned)job.bytes);
          int code = http.POST(job.jpeg, job.bytes);
          if (backgroundAllowed(job.generation)) {
            if (code > 0) {
              String result = http.getString();
              if (backgroundAllowed(job.generation)) {
                Serial.printf("Background frame %lu | HTTP %d | %lu ms\n",
                              (unsigned long)job.sequence, code, millis() - start);
                Serial.println(result);
              }
            } else {
              Serial.printf("Background vision HTTP error: %d\n", code);
            }
          } else {
            Serial.println("Background result ignored (switch changed or voice turn).");
          }
        }
        http.end();
      } else {
        Serial.println("Background HTTP initialization failed.");
      }
    }
    free(job.jpeg);
    visionInFlight.store(false);
  }
}

void reconcileBackgroundCamera() {
  bool wanted = backgroundWorkerReady && visionSwitchActive() && !audioTurnBusy.load() &&
                digitalRead(PTT_PIN) == HIGH && WiFi.status() == WL_CONNECTED;
  if (!wanted) {
    stopBackgroundCamera();
    return;
  }
  if (!backgroundCameraReady && timeDue(nextCameraRetry)) {
    backgroundCameraReady = initCamera();
    nextCameraRetry = millis() + 5000;
    nextBackgroundCapture = millis() + 300;  // exposure settling
    if (!visionSwitchActive() || digitalRead(PTT_PIN) == LOW) stopBackgroundCamera();
  }
}

void captureBackgroundIfDue() {
  uint32_t epoch = visionGeneration.load();
  if (!backgroundCameraReady || !backgroundAllowed(epoch) || visionInFlight.load() ||
      WiFi.status() != WL_CONNECTED || !timeDue(nextBackgroundCapture)) return;
  nextBackgroundCapture = millis() + BACKGROUND_INTERVAL_MS;

  // Discard an old buffered image to get the current scene.
  camera_fb_t* stale = esp_camera_fb_get();
  if (stale) esp_camera_fb_return(stale);
  if (!backgroundAllowed(epoch)) return;
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("Background capture failed.");
    return;
  }
  size_t jpegBytes = 0;
  if (fb->len >= 4 && fb->buf[0] == 0xff && fb->buf[1] == 0xd8) {
    for (size_t i = fb->len - 2; i > 1; --i) {
      if (fb->buf[i] == 0xff && fb->buf[i+1] == 0xd9) { jpegBytes = i + 2; break; }
    }
  }
  uint8_t* copy = nullptr;
  if (jpegBytes >= 4 && jpegBytes <= MAX_IMAGE_BYTES && backgroundAllowed(epoch)) {
    copy = (uint8_t*)ps_malloc(jpegBytes);
    if (copy) memcpy(copy, fb->buf, jpegBytes);
  }
  esp_camera_fb_return(fb);
  if (!copy) {
    Serial.println("No background frame queued (invalid image, cancelled, or allocation failed).");
    return;
  }
  if (!backgroundAllowed(epoch)) {
    free(copy);
    return;
  }
  VisionJob job{copy, jpegBytes, epoch, ++backgroundSequence};
  visionInFlight.store(true);
  if (xQueueSend(visionQueue, &job, 0) != pdTRUE) {
    visionInFlight.store(false);
    free(copy);
    Serial.println("Background vision queue unavailable.");
  }
}

// Write a uint32 explicitly in little-endian byte order.
void writeLE32(uint8_t* out, uint32_t value) {
  for (int i = 0; i < 4; ++i) out[i] = (uint8_t)(value >> (8*i));
}

// One fresh JPEG is copied into a bounded PSRAM packet, then the camera is shut down.
// This deliberately avoids keeping camera resources active during record/playback.
uint8_t* makeFusedPacket(size_t recorded, size_t* packetBytes) {
  *packetBytes = 0;
  unsigned long start = millis();
  updateVisionSwitch();
  if (!visionSwitchActive()) return nullptr;
  Serial.println("Initializing camera for this turn...");
  if (!initCamera()) return nullptr;

  // Allow exposure to settle, and recheck the physical switch before every capture.
  delay(300);
  updateVisionSwitch();
  camera_fb_t* fb = nullptr;
  if (visionSwitchActive()) {
    camera_fb_t* stale = esp_camera_fb_get();
    if (stale) esp_camera_fb_return(stale);
    if (visionSwitchActive()) fb = esp_camera_fb_get();
  }
  uint8_t* packet = nullptr;
  if (fb) {
    size_t jpegBytes = 0;
    if (fb->len >= 4 && fb->buf[0] == 0xff && fb->buf[1] == 0xd8) {
      for (size_t i = fb->len - 2; i > 1; --i) {
        if (fb->buf[i] == 0xff && fb->buf[i+1] == 0xd9) {
          jpegBytes = i + 2;
          break;
        }
      }
    }
    if (jpegBytes >= 4 && jpegBytes <= MAX_IMAGE_BYTES && visionSwitchActive()) {
      *packetBytes = FUSED_HEADER_BYTES + recorded + jpegBytes;
      packet = (uint8_t*)ps_malloc(*packetBytes);
      if (packet) {
        memcpy(packet, "BLN1", 4);
        writeLE32(packet + 4, (uint32_t)recorded);
        writeLE32(packet + 8, (uint32_t)jpegBytes);
        memcpy(packet + FUSED_HEADER_BYTES, recordBuffer, recorded);
        memcpy(packet + FUSED_HEADER_BYTES + recorded, fb->buf, jpegBytes);
        Serial.printf("JPEG: %u x %u, %u bytes\n", (unsigned)fb->width,
                      (unsigned)fb->height, (unsigned)jpegBytes);
        Serial.printf("Fused packet bytes: %u\n", (unsigned)*packetBytes);
      } else {
        Serial.println("Fused packet allocation FAILED.");
      }
    } else {
      Serial.println("Invalid JPEG markers or image too large.");
    }
    esp_camera_fb_return(fb);
  } else {
    Serial.println("Image capture failed or cancelled by vision switch.");
  }
  esp_err_t stopResult = esp_camera_deinit();
  if (stopResult != ESP_OK) {
    Serial.printf("Camera deinit error: 0x%X\n", (unsigned)stopResult);
    if (packet) { free(packet); packet = nullptr; }
  }
  Serial.printf("Camera setup + capture + shutdown (ms): %lu\n", millis() - start);
  Serial.printf("Free PSRAM (bytes): %u\n", (unsigned)ESP.getFreePsram());
  updateVisionSwitch();
  if (packet && !visionSwitchActive()) {
    free(packet);
    packet = nullptr;
    Serial.println("Vision switch OFF: discarded fused picture before upload.");
  }
  if (!packet) *packetBytes = 0;
  return packet;
}

size_t recordAudio(bool pushToTalk) {
  if (!pushToTalk) {
    Serial.println("\nGet ready to speak...");
    for (int i = 3; i > 0; i--) {
      Serial.println(i);
      delay(1000);
    }
  }
  microphone.setPinsPdmRx(MIC_CLK, MIC_DATA);
  if (!microphone.begin(I2S_MODE_PDM_RX, RECORD_RATE,
                        I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    Serial.println("Microphone initialization FAILED!");
    return 0;
  }
  Serial.println(pushToTalk ? "RECORDING - release button to send!" : "RECORDING NOW!");
  size_t total = 0;
  size_t limit = pushToTalk ? MAX_RECORD_BYTES : RECORD_BYTES;
  unsigned long start = millis();
  unsigned long releaseStart = 0;
  bool releasing = false;
  while (total < limit) {
    // 20 ms audio blocks allow responsive button-release detection.
    size_t remaining = limit - total;
    size_t chunk = remaining < 640 ? remaining : 640;
    size_t n = microphone.readBytes((char*)(recordBuffer + total), chunk);
    if (n == 0) {
      Serial.println("Audio read FAILED!");
      microphone.end();
      return 0;
    }
    total += n;
    updateVisionSwitch();
    if (pushToTalk) {
      if (digitalRead(PTT_PIN) == HIGH) {
        if (!releasing) { releasing = true; releaseStart = millis(); }
        if (millis() - releaseStart >= BUTTON_DEBOUNCE_MS) break;
      } else {
        releasing = false;
      }
    }
  }
  microphone.end(); // Release PDM RX before starting I2S TX.
  total -= total % sizeof(int16_t);
  Serial.print("Recorded bytes: "); Serial.println(total);
  Serial.print("Recording time (ms): "); Serial.println(millis() - start);
  if (pushToTalk && total == limit) Serial.println("Maximum recording length reached.");
  if (total < MIN_RECORD_BYTES) {
    Serial.println("Recording too short; request skipped.");
    return 0;
  }
  return total;
}

bool playPCM(const uint8_t* audio, size_t bytes, unsigned long requestStarted) {
  if (!audio || bytes < 2 || bytes % 2 != 0) return false;
  // Inspect original TTS signal, then boost quiet audio only when headroom exists.
  const int16_t* inputSamples = reinterpret_cast<const int16_t*>(audio);
  const size_t inputCount = bytes / sizeof(int16_t);
  int32_t peak = 0;
  double sumSquares = 0;
  for (size_t i = 0; i < inputCount; ++i) {
    int32_t s = inputSamples[i];
    int32_t a = s < 0 ? -s : s;
    if (a > peak) peak = a;
    sumSquares += (double)s * s;
  }
  float normalization = 1.0f;
  if (normalizeEnabled && peak > 0) {
    normalization = fminf(3.0f, fmaxf(1.0f, 0.88f * 32767.0f / peak));
  }
  float effectiveGain = volume * normalization;
  Serial.print("Original PCM peak (% FS): "); Serial.println(100.0f * peak / 32768.0f, 1);
  Serial.print("Original PCM RMS (% FS): "); Serial.println(100.0 * sqrt(sumSquares / inputCount) / 32768.0, 2);
  Serial.print("Normalization factor: "); Serial.println(normalization, 2);
  Serial.print("Playback volume: "); Serial.print((int)roundf(volume * 100)); Serial.println("%");
  Serial.print("Estimated output peak (% FS): "); Serial.println(100.0f * peak * effectiveGain / 32768.0f, 1);

  speaker.setPins(SPK_BCLK, SPK_LRC, SPK_DOUT);
  if (!speaker.begin(I2S_MODE_STD, PLAYBACK_RATE,
                     I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) {
    Serial.println("I2S speaker initialization FAILED!");
    return false;
  }
  Serial.println("PLAYING BALLONO AUDIO...");
  Serial.printf("Request to playback start (ms): %lu\n", millis() - requestStarted);
  if (processingStarted != 0) {
    Serial.printf("Post-recording to playback start (ms): %lu\n", millis() - processingStarted);
  }
  const int16_t* samples = (const int16_t*)audio;
  size_t count = bytes / sizeof(int16_t);
  size_t offset = 0;
  const size_t fadeFrames = PLAYBACK_RATE / 100;
  bool ok = true;
  while (offset < count) {
    updateVisionSwitch();
    size_t frames = count - offset;
    if (frames > PLAYER_FRAMES) frames = PLAYER_FRAMES;
    for (size_t i = 0; i < frames; ++i) {
      size_t index = offset + i;
      float envelope = 1.0f;
      if (index < fadeFrames) envelope = (float)index / fadeFrames;
      size_t remaining = count - 1 - index;
      if (remaining < fadeFrames) envelope = fminf(envelope, (float)remaining / fadeFrames);
      float scaled = (float)samples[index] * effectiveGain * envelope;
      int16_t sample = (int16_t)fmaxf(-32768.0f, fminf(32767.0f, scaled));
      // Duplicate mono PCM to both slots so either amplifier channel works.
      speakerBuffer[2*i] = sample;
      speakerBuffer[2*i+1] = sample;
    }
    size_t wanted = frames * 2 * sizeof(int16_t);
    if (speaker.write((uint8_t*)speakerBuffer, wanted) != wanted) {
      Serial.println("I2S write incomplete!");
      ok = false;
      break;
    }
    offset += frames;
  }
  // Flush with silence before releasing TX.
  memset(speakerBuffer, 0, sizeof(speakerBuffer));
  for (int i = 0; i < 12; i++) {
    speaker.write((uint8_t*)speakerBuffer, sizeof(speakerBuffer));
  }
  delay(80);
  speaker.end();
  if (ok) Serial.println("Playback finished!");
  return ok;
}

// Receive close-delimited BLPCM1 frames: uint32 LE size, even PCM bytes.
 // Size 0 marks clean completion; 0xffffffff marks synthesis failure.
 // A bounded ring buffer decouples variable network arrival from I2S playback.
bool playStreamingPCM(HTTPClient& http, unsigned long requestStarted) {
  uint8_t* ring = (uint8_t*)ps_malloc(STREAM_BUFFER_BYTES);
  if (!ring) {
    Serial.println("Streaming buffer allocation FAILED.");
    return false;
  }
  auto* net = http.getStreamPtr();
  size_t head = 0, tail = 0, buffered = 0, received = 0, playedFrames = 0;
  uint8_t header[4];
  size_t headerUsed = 0;
  uint32_t frameRemaining = 0;
  bool ended = false, failed = false, started = false, waiting = true;
  unsigned long lastData = millis();
  unsigned int rebuffers = 0;
  float adaptive = 1.0f;
  int16_t mono[PLAYER_FRAMES];
  Serial.printf("Streaming prebuffer: %u ms\n", (unsigned)(1000 * STREAM_START_BYTES / (PLAYBACK_RATE * 2)));

  while (!failed) {
    updateVisionSwitch();
    // Read whatever is available, never waiting for a complete network frame.
    while (!ended && !failed && buffered < STREAM_BUFFER_BYTES && net->available() > 0) {
      int available = net->available();
      if (available <= 0) break;
      if (frameRemaining == 0) {
        size_t need = 4 - headerUsed;
        if (need > (size_t)available) need = (size_t)available;
        int n = net->read(header + headerUsed, need);
        if (n < 0) { failed = true; break; }
        if (n == 0) break;
        headerUsed += (size_t)n;
        lastData = millis();
        if (headerUsed < 4) continue;
        uint32_t len = (uint32_t)header[0] | ((uint32_t)header[1] << 8) |
                       ((uint32_t)header[2] << 16) | ((uint32_t)header[3] << 24);
        headerUsed = 0;
        if (len == 0) { ended = true; break; }
        if (len == 0xffffffffUL || len > STREAM_FRAME_MAX ||
            len % 2 != 0 || received + len > MAX_PLAYBACK_BYTES) {
          Serial.println("Invalid/failed streaming frame.");
          failed = true;
          break;
        }
        frameRemaining = len;
      }
      available = net->available();
      if (available <= 0) break;
      size_t want = frameRemaining;
      if (want > (size_t)available) want = (size_t)available;
      if (want > STREAM_BUFFER_BYTES - buffered) want = STREAM_BUFFER_BYTES - buffered;
      if (want > STREAM_BUFFER_BYTES - tail) want = STREAM_BUFFER_BYTES - tail;
      if (want == 0) break;
      int n = net->read(ring + tail, want);
      if (n < 0) { failed = true; break; }
      if (n == 0) break;
      tail = (tail + (size_t)n) % STREAM_BUFFER_BYTES;
      buffered += (size_t)n;
      received += (size_t)n;
      frameRemaining -= (uint32_t)n;
      lastData = millis();
    }
    if (failed) break;

    // Detect truncated streams. A clean end must have an explicit end frame.
    if (!ended && net->available() == 0 && !http.connected()) {
      Serial.println("Stream disconnected before end frame.");
      failed = true;
      break;
    }
    if (!ended && millis() - lastData > 15000) {
      Serial.println("Stream data timeout.");
      failed = true;
      break;
    }
    if (ended && buffered == 0) break;
    if (waiting) {
      if (buffered >= STREAM_START_BYTES || (ended && buffered >= 2)) {
        if (!started) {
          speaker.setPins(SPK_BCLK, SPK_LRC, SPK_DOUT);
          if (!speaker.begin(I2S_MODE_STD, PLAYBACK_RATE,
                             I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) {
            Serial.println("I2S speaker initialization FAILED!");
            failed = true;
            break;
          }
          started = true;
          Serial.println("PLAYING STREAMING BALLONO AUDIO...");
          Serial.printf("Request to playback start (ms): %lu\n", millis() - requestStarted);
          if (processingStarted != 0) {
            Serial.printf("Post-recording to playback start (ms): %lu\n", millis() - processingStarted);
          }
        }
        waiting = false;
      } else {
        delay(1);
        continue;
      }
    }

    size_t frames = buffered / 2;
    if (frames > PLAYER_FRAMES) frames = PLAYER_FRAMES;
    if (frames < PLAYER_FRAMES && !ended) {
      // Network temporarily ran out: collect another cushion before resuming.
      waiting = true;
      ++rebuffers;
      Serial.println("Audio rebuffering...");
      continue;
    }
    if (frames == 0) {
      if (ended) break;
      delay(1);
      continue;
    }
    int32_t peak = 0;
    for (size_t i = 0; i < frames; ++i) {
      uint16_t lo = ring[head];
      head = (head + 1) % STREAM_BUFFER_BYTES;
      uint16_t hi = ring[head];
      head = (head + 1) % STREAM_BUFFER_BYTES;
      mono[i] = (int16_t)(lo | (hi << 8));
      int32_t x = mono[i];
      int32_t a = x < 0 ? -x : x;
      if (a > peak) peak = a;
    }
    buffered -= frames * 2;
    // Bounded block-wise gain because a whole-response peak is unavailable.
    // Reduce gain immediately on loud blocks; increase slowly to reduce pumping.
    float target = 1.0f;
    if (normalizeEnabled && peak > 0) target = fminf(3.0f, fmaxf(1.0f, 0.88f * 32767.0f / peak));
    if (!normalizeEnabled) adaptive = 1.0f;
    else if (target < adaptive) adaptive = target;
    else adaptive += 0.04f * (target - adaptive);
    const size_t fadeFrames = PLAYBACK_RATE / 100;
    for (size_t i = 0; i < frames; ++i) {
      float envelope = 1.0f;
      size_t index = playedFrames + i;
      if (index < fadeFrames) envelope = (float)index / fadeFrames;
      if (ended) {
        size_t remaining = (frames - 1 - i) + buffered / 2;
        if (remaining < fadeFrames) envelope = fminf(envelope, (float)remaining / fadeFrames);
      }
      float scaled = mono[i] * volume * adaptive * envelope;
      int16_t sample = (int16_t)fmaxf(-32768.0f, fminf(32767.0f, scaled));
      speakerBuffer[2*i] = sample;
      speakerBuffer[2*i+1] = sample;
    }
    size_t wanted = frames * 2 * sizeof(int16_t);
    if (speaker.write((uint8_t*)speakerBuffer, wanted) != wanted) {
      Serial.println("I2S write incomplete!");
      failed = true;
      break;
    }
    playedFrames += frames;
  }
  if (started) {
    memset(speakerBuffer, 0, sizeof(speakerBuffer));
    for (int i = 0; i < 12; ++i) speaker.write((uint8_t*)speakerBuffer, sizeof(speakerBuffer));
    delay(80);
    speaker.end();
  }
  free(ring);
  Serial.printf("Stream PCM bytes received: %u\n", (unsigned)received);
  Serial.printf("Stream audio seconds played: %.2f\n", (double)playedFrames / PLAYBACK_RATE);
  Serial.printf("Audio rebuffer count: %u\n", rebuffers);
  bool ok = started && ended && !failed && buffered == 0 && received == playedFrames * 2;
  Serial.println(ok ? "Streaming playback finished!" : "Streaming playback incomplete.");
  return ok;
}

bool requestAndPlay(const char* endpoint, const uint8_t* body,
                    size_t bodyBytes, const char* contentType, size_t voiceFallbackBytes) {
  if (!connectWiFi()) return false;
  updateVisionSwitch();
  if (voiceFallbackBytes && !visionSwitchActive()) {
    Serial.println("Vision OFF before request: using pure voice.");
    endpoint = "/voice_audio";
    body = recordBuffer;
    bodyBytes = voiceFallbackBytes;
    voiceFallbackBytes = 0;
  }
  WiFiClient client;
  HTTPClient http;
  String selectedEndpoint = String(endpoint);
  if (streamEnabled) selectedEndpoint += "_stream";
  String url = gatewayURL + selectedEndpoint;
  if (!http.begin(client, url)) {
    Serial.println("HTTP initialization FAILED!");
    return false;
  }
  http.setConnectTimeout(8000);
  http.setTimeout(65000);
  http.addHeader("Content-Type", contentType);
  http.addHeader("X-Ballono-Token", deviceToken);
  const char* headerKeys[] = {"X-Audio-Sample-Rate", "X-Audio-Bits", "X-Audio-Channels",
                              "X-ASR-Time-Ms", "X-Chat-Time-Ms", "X-TTS-Time-Ms",
                              "X-Vision-Used", "X-TTS-First-Chunk-Ms", "X-Audio-Framing",
                              "X-Conversation-Turns"};
  http.collectHeaders(headerKeys, 10);
  Serial.print("Requesting "); Serial.println(selectedEndpoint);
  unsigned long start = millis();
  // Last local check before POST. No automatic retry after a POST has started.
  if (voiceFallbackBytes && !visionSwitchActive()) {
    http.end();
    Serial.println("Vision OFF immediately before upload: using pure voice.");
    return requestAndPlay("/voice_audio", recordBuffer, voiceFallbackBytes,
                          "application/octet-stream", 0);
  }
  int code = http.POST(const_cast<uint8_t*>(body), bodyBytes);
  Serial.print("HTTP status: "); Serial.println(code);
  if (code != 200) {
    if (code < 0) Serial.println(http.errorToString(code));
    else Serial.println(http.getString());
    http.end();
    return false;
  }
  if (http.header("X-Audio-Sample-Rate") != "24000" ||
      http.header("X-Audio-Bits") != "16" ||
      http.header("X-Audio-Channels") != "1") {
    Serial.println("Unexpected audio format!");
    http.end();
    return false;
  }
  Serial.print("ASR time (ms): "); Serial.println(http.header("X-ASR-Time-Ms"));
  bool usedVision = http.header("X-Vision-Used") == "1";
  Serial.print("Vision used by model: "); Serial.println(usedVision ? "YES" : "NO");
  Serial.print(usedVision ? "Multimodal chat time (ms): " : "Chat time (ms): ");
  Serial.println(http.header("X-Chat-Time-Ms"));
  if (http.header("X-Conversation-Turns").length() > 0) {
    Serial.print("Conversation exchanges stored: ");
    Serial.println(http.header("X-Conversation-Turns"));
  }
  if (streamEnabled) {
    Serial.print("TTS first-chunk time (ms): "); Serial.println(http.header("X-TTS-First-Chunk-Ms"));
    if (http.header("X-Audio-Framing") != "BLPCM1") {
      Serial.println("Unexpected streaming protocol. Check Gateway V7.");
      http.end();
      return false;
    }
    bool ok = playStreamingPCM(http, start);
    http.end();
    return ok;
  }
  Serial.print("TTS time (ms): "); Serial.println(http.header("X-TTS-Time-Ms"));

  int length = http.getSize();
  if (length <= 0 || ((size_t)length > MAX_PLAYBACK_BYTES) || length % 2 != 0) {
    Serial.println("Invalid output audio length!");
    http.end();
    return false;
  }
  uint8_t* audio = (uint8_t*)ps_malloc((size_t)length);
  if (!audio) {
    Serial.println("Playback PSRAM allocation FAILED!");
    http.end();
    return false;
  }
  auto* stream = http.getStreamPtr();
  size_t received = 0;
  unsigned long lastData = millis();
  while (received < (size_t)length) {
    updateVisionSwitch();
    int available = stream->available();
    if (available > 0) {
      size_t wanted = (size_t)available;
      size_t remaining = (size_t)length - received;
      if (wanted > remaining) wanted = remaining;
      if (wanted > 8192) wanted = 8192;
      int n = stream->read(audio + received, wanted);
      if (n > 0) {
        received += (size_t)n;
        lastData = millis();
      }
    } else {
      if (!http.connected() || millis() - lastData > 15000) break;
      delay(1);
    }
    if (millis() - lastData > 15000) break;
  }
  http.end();
  Serial.print("Output audio bytes: "); Serial.println(received);
  Serial.print("Request and download time (ms): "); Serial.println(millis() - start);
  if (received != (size_t)length) {
    Serial.println("Incomplete audio download; not playing.");
    free(audio);
    return false;
  }
  Serial.print("Audio duration (seconds): ");
  Serial.println((float)received / (PLAYBACK_RATE * 2), 2);
  if (processingStarted != 0) {
    Serial.printf("Post-recording to playback-ready (ms): %lu\n", millis() - processingStarted);
  }
  bool ok = playPCM(audio, received, start);
  free(audio);
  return ok;
}

void setup() {
  Serial.begin(115200);
  delay(3000);
  Serial.println("\n===== BALLONO 14B: DUAL SWITCH VOICE + VISION =====");
  pinMode(PTT_PIN, INPUT_PULLUP);
  pinMode(VISION_PIN, INPUT_PULLUP);
  lastRawPressed = stablePressed = (digitalRead(PTT_PIN) == LOW);
  lastButtonChange = millis();
  recordBuffer = (uint8_t*)ps_malloc(MAX_RECORD_BYTES);
  if (!recordBuffer) {
    Serial.println("PSRAM allocation FAILED!");
    while (true) delay(1000);
  }
  if (!loadNetworkConfig()) {
    while (!configureNetwork()) delay(200);
  }
  connectWiFi();
  // Ignore a voice button held during setup until released.
  lastRawPressed = stablePressed = (digitalRead(PTT_PIN) == LOW);
  lastButtonChange = millis();
  lastVisionRaw = digitalRead(VISION_PIN) == LOW;
  visionRawChange = millis();
  nextWifiRetry = millis() + 10000;
  visionQueue = xQueueCreate(1, sizeof(VisionJob));
  if (visionQueue && xTaskCreate(visionWorker, "vision-http", 8192, nullptr, 1, nullptr) == pdPASS) {
    backgroundWorkerReady = true;
    Serial.println("Background vision worker ready.");
  } else {
    Serial.println("Background worker unavailable; PTT voice and single-turn vision still work.");
  }
  printHelp();
}

// Synchronize button state after any blocking network/playback operation.
// A button held during playback will be ignored until it is released.
void syncButtonState() {
  stablePressed = lastRawPressed = (digitalRead(PTT_PIN) == LOW);
  lastButtonChange = millis();
}

bool resetConversation() {
  if (!connectWiFi()) return false;
  WiFiClient client;
  HTTPClient http;
  if (!http.begin(client, gatewayURL + "/session/reset")) {
    Serial.println("Session reset HTTP initialization FAILED.");
    return false;
  }
  http.setConnectTimeout(8000);
  http.setTimeout(65000);
  http.addHeader("X-Ballono-Token", deviceToken);
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(String("{}"));
  Serial.printf("Session reset HTTP status: %d\n", code);
  if (code == 200) {
    Serial.println(http.getString());
    Serial.println("Conversation memory cleared. A new session can begin.");
  } else if (code > 0) {
    Serial.println(http.getString());
  } else {
    Serial.println(http.errorToString(code));
  }
  http.end();
  return code == 200;
}

void recordAndReply(bool pushToTalk) {
  beginAudioTurn();
  size_t recorded = recordAudio(pushToTalk);
  // A 10 s recording cap must not take a photo while the button is still held.
  if (recorded > 0 && pushToTalk && digitalRead(PTT_PIN) == LOW) {
    Serial.println("Recording limit reached. Release button to send.");
    unsigned long waitStart = millis();
    bool released = false;
    while (millis() - waitStart < 5000) {
      updateVisionSwitch();
      if (digitalRead(PTT_PIN) == HIGH) {
        delay(BUTTON_DEBOUNCE_MS);
        if (digitalRead(PTT_PIN) == HIGH) { released = true; break; }
      }
      delay(5);
    }
    if (!released) {
      Serial.println("Button still held. Turn cancelled; nothing uploaded.");
      recorded = 0;
    }
  }
  if (recorded > 0) {
    processingStarted = millis();
    updateVisionSwitch();
    if (pushToTalk && visionSwitchActive()) {
      size_t packetBytes = 0;
      uint8_t* packet = makeFusedPacket(recorded, &packetBytes);
      if (packet) {
        requestAndPlay("/voice_vision_audio", packet, packetBytes, "application/octet-stream", recorded);
        free(packet);
      } else {
        // Local capture failure or physical OFF: preserve the voice-only path.
        Serial.println("Camera unavailable or disabled; using voice-only mode for this turn.");
        requestAndPlay("/voice_audio", recordBuffer, recorded, "application/octet-stream", 0);
      }
    } else {
      requestAndPlay("/voice_audio", recordBuffer, recorded, "application/octet-stream", 0);
    }
    processingStarted = 0;
  }
  endAudioTurn();
  syncButtonState();
  printHelp();
}

void loop() {
  updateVisionSwitch();
  // Physical button: debounce and start once on each new press.
  bool rawPressed = (digitalRead(PTT_PIN) == LOW);
  if (rawPressed != lastRawPressed) {
    lastRawPressed = rawPressed;
    lastButtonChange = millis();
  }
  if (rawPressed != stablePressed && millis() - lastButtonChange >= BUTTON_DEBOUNCE_MS) {
    stablePressed = rawPressed;
    if (stablePressed) {
      recordAndReply(true);
    }
  }

  // Serial fallback and sound testing, without preventing periodic vision.
  char command = Serial.available() ? (char)Serial.read() : 0;
  if (command == 't' || command == 'T') {
    beginAudioTurn();
    const char* test = R"({"text":"你好呀！我是 Ballono，很高兴见到你。我们一起去探索这个美丽的世界吧！"})";
    requestAndPlay("/tts", (const uint8_t*)test, strlen(test), "application/json; charset=utf-8", 0);
    endAudioTurn();
    syncButtonState();
    printHelp();
  } else if (command == 'r' || command == 'R') {
    recordAndReply(false);
  } else if (command == 'm' || command == 'M') {
    resetConversation();
    syncButtonState();
    printHelp();
  } else if (command == 'w' || command == 'W') {
    if (digitalRead(VISION_PIN) == HIGH && !visionInFlight.load()) {
      stopBackgroundCamera();
      if (configureNetwork()) {
        WiFi.disconnect(true);
        delay(200);
        connectWiFi();
      }
    } else {
      Serial.println("Set D8 OFF and wait for any outstanding image request before network configuration.");
    }
    syncButtonState();
    printHelp();
  } else if (command == 's' || command == 'S') {
    streamEnabled = !streamEnabled;
    printHelp();
  } else if (command == 'v' || command == 'V') {
    Serial.println("D8 physical switch controls vision; v only reports its state.");
    printHelp();
  } else if (command == '+') {
    volume = fminf(1.0f, volume + 0.10f);
    printHelp();
  } else if (command == '-') {
    volume = fmaxf(0.05f, volume - 0.10f);
    printHelp();
  } else if (command == 'n' || command == 'N') {
    normalizeEnabled = !normalizeEnabled;
    printHelp();
  } else if (command == '?') {
    printHelp();
  }
  updateVisionSwitch();
  reconcileBackgroundCamera();
  captureBackgroundIfDue();
  // Never block the switch loop with a long reconnect attempt.
  if (WiFi.status() != WL_CONNECTED && timeDue(nextWifiRetry)) {
    WiFi.reconnect();
    nextWifiRetry = millis() + 10000;
  }
  delay(5);
}
