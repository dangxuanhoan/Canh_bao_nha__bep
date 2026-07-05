#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

// ====================== Cau Hinh ======================

// ==== Telegram Bot Config ====
const char* BOT_TOKEN = "8420586145:AAENI2vNS0w7279cVQVLl5XAFFQqZqXPcm4";
const char* CHAT_ID   = "-1003122172246";

// ==== WiFi Config ====
const char* WIFI_SSID = "1234554321";
const char* WIFI_PASS = "12345689"; 

// ==== Sensor Pins ====
#define MQ6_PIN       A1
#define MQ2_PIN       A2
#define FLAME_PIN     8
#define TRIG_PIN      7
#define ECHO_PIN      6
#define BUZZER_PIN    21

// ==== Nguong Canh Bao ====
const int GAS_THRESHOLD       = 2000;
const int MQ2_THRESHOLD       = 2000;
const int DISTANCE_BLOCK_MIN  = 10;
const int DISTANCE_BLOCK_MAX  = 20;
const int DISTANCE_CRITICAL   = 5;

// ==== Bao Dong (Non-blocking) ====
const unsigned long ALARM_DURATION = 5000; // 5 giay
unsigned long lastSensorCheckTime = 0;
const unsigned long SENSOR_CHECK_INTERVAL = 500; // Kiem tra moi 500ms

// ====================== Bien Trang Thai ======================

bool lastGasAlert       = false;
bool lastMQ2Alert       = false;
bool lastFlameState     = HIGH;
bool lastCriticalAlert  = false;
bool alarmActive        = false;
unsigned long alarmStartTime = 0;

int alarmNoteIndex = 0;
unsigned long lastAlarmToneTime = 0;

// ====================== Dinh Nghia Tan So ======================
#define NOTE_C7 2093
#define NOTE_C8 4186

const int alarmMelody[] = {
  NOTE_C8, NOTE_C8, NOTE_C8, NOTE_C8, NOTE_C8, NOTE_C8, NOTE_C8, NOTE_C8,
  NOTE_C7, NOTE_C7, NOTE_C7, NOTE_C7, NOTE_C7, NOTE_C7, NOTE_C7, NOTE_C7
};

const int alarmDurations[] = {
  16, 16, 16, 16, 16, 16, 16, 16,
  16, 16, 16, 16, 16, 16, 16, 16
};

const int ALARM_MELODY_LENGTH = sizeof(alarmMelody) / sizeof(alarmMelody[0]);

// ====================== Ham Ho Tro ======================

// Ma hoa URL don gian (chi thay the dau cach bang %20)
void urlEncodeSimple(const char* msg, char* encoded_buffer, int max_len) {
  int i = 0;
  int j = 0;
  while (msg[i] != '\0' && j < max_len - 4) {
    if (msg[i] == ' ') {
      encoded_buffer[j++] = '%';
      encoded_buffer[j++] = '2';
      encoded_buffer[j++] = '0';
    } else {
      encoded_buffer[j++] = msg[i];
    }
    i++;
  }
  encoded_buffer[j] = '\0';
}

// Gui tin nhan Telegram
void sendTelegramMessage(const char* message) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Loi: Mat ket noi WiFi, khong gui duoc Telegram.");
    return;
  }

  const int MSG_MAX_LENGTH = 300; 
  char encodedMessage[MSG_MAX_LENGTH];
  urlEncodeSimple(message, encodedMessage, MSG_MAX_LENGTH);

  const int URL_MAX_LENGTH = 512;
  char urlBuffer[URL_MAX_LENGTH];

  int len = snprintf(
    urlBuffer, 
    URL_MAX_LENGTH, 
    "https://api.telegram.org/bot%s/sendMessage?chat_id=%s&text=%s",
    BOT_TOKEN, 
    CHAT_ID, 
    encodedMessage
  );
  
  if (len < 0 || len >= URL_MAX_LENGTH) {
    Serial.println("Loi: URL qua dai hoac loi dinh dang.");
    return;
  }

  WiFiClientSecure client;
  client.setInsecure(); 
  
  HTTPClient http;
  
  Serial.print("Dang gui Telegram: ");
  Serial.println(message);

  if (http.begin(client, urlBuffer)) {
    int httpCode = http.GET();
    if (httpCode == HTTP_CODE_OK) {
      Serial.println("Da gui Telegram thanh cong!");
    } else {
      Serial.printf("Gui Telegram that bai (Code: %d)\n", httpCode);
      Serial.println(http.errorToString(httpCode));
    }
    http.end();
  } else {
    Serial.println("Loi ket noi HTTP/HTTPS.");
  }
}

// Dung chuong bao dong
void stopAlarm() {
  if (alarmActive) {
    noTone(BUZZER_PIN);
    alarmActive = false;
    alarmNoteIndex = 0;
    Serial.println("Tat bao dong");
  }
}

// Kich hoat bao dong
void triggerAlarm() {
  if (!alarmActive) {
    alarmActive = true;
    alarmStartTime = millis();
    alarmNoteIndex = 0;
    Serial.println("Kich hoat bao dong khan cap");
  }
}

// Ket noi WiFi
bool connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return true;

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.printf("Dang ket noi toi WiFi: %s", WIFI_SSID);

  unsigned long startAttemptTime = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < 10000) {
    delay(500);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nKet noi WiFi thanh cong!");
    Serial.print("Dia chi IP: ");
    Serial.println(WiFi.localIP());
    return true;
  } else {
    Serial.println("\nKet noi WiFi that bai!");
    return false;
  }
}

// Do khoang cach HC-SR04
long getDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 50000); 
  if (duration == 0) return -1; 
  
  long distance = duration * 0.034 / 2;
  return distance;
}

// Chay chuong bao dong (Non-blocking)
void runAlarm() {
  if (!alarmActive) return;
  
  unsigned long currentTime = millis();
  
  if (currentTime - alarmStartTime >= ALARM_DURATION) {
    stopAlarm();
    return;
  }

  if (currentTime - lastAlarmToneTime >= (1000 / alarmDurations[alarmNoteIndex]) * 1.05) {
    int noteDuration = 1000 / alarmDurations[alarmNoteIndex]; 
    tone(BUZZER_PIN, alarmMelody[alarmNoteIndex], noteDuration);
    lastAlarmToneTime = currentTime;
    alarmNoteIndex = (alarmNoteIndex + 1) % ALARM_MELODY_LENGTH; 
  }
}

// ====================== Xu Ly Cam Bien ======================

void handleDistance(long distance) {
  if (distance < 0) return; 

  Serial.printf("Khoang cach: %ld cm\n", distance);

  bool criticalAlert = (distance <= DISTANCE_CRITICAL);
  if (!lastCriticalAlert && criticalAlert) {
    sendTelegramMessage("Canh bao khan cap: Phat hien vat can gan!");
    triggerAlarm();
  }
  lastCriticalAlert = criticalAlert;

  bool blockSensors = (distance > DISTANCE_BLOCK_MIN && distance <= DISTANCE_BLOCK_MAX);

  if (!blockSensors) {
    int gasValue = analogRead(MQ6_PIN);
    Serial.printf("Gia tri MQ6: %d\n", gasValue);
    bool gasAlert = (gasValue > GAS_THRESHOLD);
    if (!lastGasAlert && gasAlert) {
      sendTelegramMessage("Canh bao khan cap: Phat hien khi gas nguy hiem!");
      triggerAlarm();
    }
    lastGasAlert = gasAlert;

    int mq2Value = analogRead(MQ2_PIN);
    Serial.printf("Gia tri MQ2: %d\n", mq2Value);
    bool mq2Alert = (mq2Value > MQ2_THRESHOLD);
    if (!lastMQ2Alert && mq2Alert) {
      sendTelegramMessage("Canh bao khan cap: Nong do khoi cao!");
      triggerAlarm();
    }
    lastMQ2Alert = mq2Alert;

    bool flameState = digitalRead(FLAME_PIN);
    if (lastFlameState == HIGH && flameState == LOW) {
      sendTelegramMessage("Canh bao khan cap: Phat hien lua!");
      triggerAlarm();
    }
    lastFlameState = flameState;
    
  } else {
    Serial.println("Co nguoi hoac vat trong khu vuc an toan, tat canh bao khac");
  }
}

// ====================== Ham Arduino ======================

void setup() {
  Serial.begin(115200);
  pinMode(FLAME_PIN, INPUT_PULLUP); 
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  Serial.println("Kiem tra buzzer...");
  tone(BUZZER_PIN, NOTE_C8, 100); delay(150);
  tone(BUZZER_PIN, NOTE_C7, 100); delay(150);
  tone(BUZZER_PIN, NOTE_C8, 100); delay(150);
  noTone(BUZZER_PIN);

  connectWiFi();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Mat ket noi WiFi, thu lai...");
    connectWiFi();
    if (WiFi.status() != WL_CONNECTED) {
      delay(1000); 
      return; 
    }
  }

  unsigned long currentTime = millis();
  
  if (currentTime - lastSensorCheckTime >= SENSOR_CHECK_INTERVAL) {
    lastSensorCheckTime = currentTime;
    long distance = getDistance(); 
    handleDistance(distance); 
  }
  
  runAlarm();
}
