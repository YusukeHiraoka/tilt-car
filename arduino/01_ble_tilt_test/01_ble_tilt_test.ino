/*
  Step1: BLE 傾き受信テスト（Arduino UNO R4 WiFi）
  ---------------------------------------------------
  目的: 「iPhone(Bluefy) → BLE → UNO R4」が本当に動くかを最初に確かめる。
        モーターもセンサーも不要。USB でつないでシリアルモニタ(115200bps)を見るだけ。

  使い方:
    1. ライブラリマネージャで "ArduinoBLE" をインストール
    2. 書き込み → シリアルモニタに "Advertising as TiltBot" と出る
    3. Bluefy で GitHub Pages の tilt-test.html を開き、接続 → センサー開始
    4. iPhone を傾けると "pitch=12 roll=-35" のように表示される

  データ形式: ASCII 文字列 "pitch,roll"（各 -90〜90 の整数）  例: "12,-35"
*/
#include <ArduinoBLE.h>

BLEService tiltService("7a1e0001-5c2b-4f3e-9d6a-1b2c3d4e5f60");
BLECharacteristic tiltChar("7a1e0002-5c2b-4f3e-9d6a-1b2c3d4e5f60",
                           BLEWrite | BLEWriteWithoutResponse, 20);

unsigned long rxCount = 0;
unsigned long lastReportMs = 0;
bool bleOk = false;
bool isConnected = false;

void onTiltWritten(BLEDevice, BLECharacteristic c) {
  char buf[21];
  int len = c.valueLength();
  if (len <= 0 || len > 20) return;
  memcpy(buf, c.value(), len);
  buf[len] = '\0';

  char* comma = strchr(buf, ',');
  if (!comma) {
    Serial.print("parse error: ");
    Serial.println(buf);
    return;
  }
  *comma = '\0';
  int pitch = constrain(atoi(buf), -90, 90);
  int roll = constrain(atoi(comma + 1), -90, 90);
  rxCount++;

  Serial.print("pitch=");
  Serial.print(pitch);
  Serial.print(" roll=");
  Serial.println(roll);
}

void onConnect(BLEDevice central) {
  Serial.print("connected: ");
  Serial.println(central.address());
  digitalWrite(LED_BUILTIN, HIGH);
  isConnected = true;
}

void onDisconnect(BLEDevice central) {
  Serial.print("disconnected: ");
  Serial.println(central.address());
  digitalWrite(LED_BUILTIN, LOW);
  isConnected = false;
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) {}

  pinMode(LED_BUILTIN, OUTPUT);

  if (!BLE.begin()) {
    bleOk = false;
    return;   // loop() で 2 秒ごとにエラーを表示し続ける
  }
  bleOk = true;
  BLE.setLocalName("TiltBot");
  BLE.setDeviceName("TiltBot");
  BLE.setAdvertisedService(tiltService);
  tiltService.addCharacteristic(tiltChar);
  BLE.addService(tiltService);

  tiltChar.setEventHandler(BLEWritten, onTiltWritten);
  BLE.setEventHandler(BLEConnected, onConnect);
  BLE.setEventHandler(BLEDisconnected, onDisconnect);

  BLE.advertise();
  Serial.println("Advertising as TiltBot ...");
}

void loop() {
  // UNO R4 WiFi は起動直後の表示を取りこぼしやすいので、状態を 2 秒ごとに表示し続ける
  if (!bleOk) {
    Serial.println("BLE start failed! -> UNO R4 WiFi の無線ファームウェア更新が必要かもしれません");
    digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));   // LED 点滅 = BLE 起動失敗
    delay(2000);
    return;
  }

  BLE.poll();

  static unsigned long lastWaitMsgMs = 0;
  if (!isConnected && millis() - lastWaitMsgMs >= 2000) {
    Serial.println("Advertising as TiltBot ... (接続待ち)");
    lastWaitMsgMs = millis();
  }

  // 1 秒ごとに受信回数を表示（遅延・取りこぼしの目安。仕様書の「遅延を数字で示す」に使える）
  if (millis() - lastReportMs >= 1000) {
    if (rxCount > 0) {
      Serial.print("[rx/sec] ");
      Serial.println(rxCount);
    }
    rxCount = 0;
    lastReportMs = millis();
  }
}
