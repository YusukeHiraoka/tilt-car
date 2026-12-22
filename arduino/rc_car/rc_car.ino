/*
  スマホ傾き操作ラジコン — 車側プログラム（Arduino UNO R4 WiFi）
  ------------------------------------------------------------------
  仕様書（最新版 2026/12/8）に対応。

  BLE（仕様書 6 章）: 独自サービス 1 つに、キャラクタリスティック 2 つ
    drive  スマホ → 車  書き込み  2 バイト: 速度, 操舵（各 int8, -100〜100）。両方 0 で停止
    event  車 → スマホ  通知      3 バイト: 種類(1=衝突, 2=距離), 値(uint16 LE)
                                   衝突の値 = 1:左 2:右 3:両方 / 距離の値 = cm（0xFFFF=測定不能）
  安全装置:
    - 0.5 秒間指令が来ない / Bluetooth 切断 → 停止
    - バンパーが押される → 停止し、1 秒間は再検知しない＆前進禁止（後退は可）
    - 超音波はタイムアウト付きで測り、異常値は捨てる

  必要ライブラリ: ArduinoBLE
  ピン割当（仕様書 7-4）:
    左モーター  ENA:D5  IN1:D4  IN2:D7
    右モーター  ENB:D6  IN3:D8  IN4:D12
    バンパー    左:D2   右:D3   （INPUT_PULLUP。COM→GND、NO→ピン。押すと LOW）
    超音波      TRIG:D10  ECHO:D11
*/
#include <ArduinoBLE.h>
#include "drive_logic.h"

// ---------------- 設定（実機に合わせて調整）----------------
const uint8_t PIN_ENA = 5, PIN_IN1 = 4, PIN_IN2 = 7;    // 左
const uint8_t PIN_ENB = 6, PIN_IN3 = 8, PIN_IN4 = 12;   // 右
const uint8_t PIN_BUMPER_L = 2, PIN_BUMPER_R = 3;
const uint8_t PIN_TRIG = 10, PIN_ECHO = 11;

const bool LEFT_REVERSED = false;   // 前進させたのに後ろに回る側を true にする
const bool RIGHT_REVERSED = false;
const int MIN_PWM = 90;             // これ未満だとモーターが唸るだけで回らない（02_motor_test で調べる）
const bool USE_ULTRASONIC = true;   // HC-SR04 を付けていなければ false

const unsigned long FAILSAFE_MS = 500;
const unsigned long COLLISION_LOCK_MS = 1000;
const unsigned long DISTANCE_INTERVAL_MS = 100;
const unsigned long ECHO_TIMEOUT_US = 25000;   // 約 4m。これ以上待たない（固まる互換品対策）
const int DISTANCE_FAIL_LIMIT = 5;             // 5 回続けて測れなければ「測定不能」を通知
const bool DEBUG_PRINT = true;                 // 1 秒ごとに状態をシリアルモニタへ表示（本番で邪魔なら false）

// ---------------- BLE ----------------
BLEService carService("7a1e0001-5c2b-4f3e-9d6a-1b2c3d4e5f60");
BLECharacteristic driveChar("7a1e0003-5c2b-4f3e-9d6a-1b2c3d4e5f60",
                            BLEWrite | BLEWriteWithoutResponse, 2, true);
BLECharacteristic eventChar("7a1e0004-5c2b-4f3e-9d6a-1b2c3d4e5f60",
                            BLERead | BLENotify, drive::EVENT_LEN, true);

// ---------------- 状態 ----------------
int cmdSpeed = 0, cmdSteer = 0;
unsigned long lastCmdMs = 0;
unsigned long collisionAtMs = 0;
bool collisionLock = false;
bool connected = false;
unsigned long lastDistanceMs = 0;
long lastSentDistance = -1;
int distanceFails = 0;
unsigned long rxCount = 0;        // 受信した drive 指令の数（1 秒ごとにリセット）
unsigned long lastStatusMs = 0;
long lastDistanceCm = -1;         // 表示用（-1 = 測定不能）

// ---------------- モーター ----------------
void driveOne(uint8_t en, uint8_t inA, uint8_t inB, int value, bool reversed) {
  if (reversed) value = -value;
  if (value > 0) {
    digitalWrite(inA, HIGH); digitalWrite(inB, LOW);
  } else if (value < 0) {
    digitalWrite(inA, LOW); digitalWrite(inB, HIGH);
  } else {
    digitalWrite(inA, LOW); digitalWrite(inB, LOW);
  }
  analogWrite(en, drive::toPwm(value, MIN_PWM));
}

void setMotors(int speed, int steer) {
  drive::Wheels w = drive::mix(speed, steer);
  driveOne(PIN_ENA, PIN_IN1, PIN_IN2, w.left, LEFT_REVERSED);
  driveOne(PIN_ENB, PIN_IN3, PIN_IN4, w.right, RIGHT_REVERSED);
}

void stopMotors() {
  cmdSpeed = 0; cmdSteer = 0;
  setMotors(0, 0);
}

// ---------------- 通知 ----------------
void sendEvent(uint8_t type, uint16_t value) {
  if (!connected) return;
  uint8_t buf[drive::EVENT_LEN];
  drive::encodeEvent(type, value, buf);
  eventChar.writeValue(buf, drive::EVENT_LEN);
}

// ---------------- 超音波 ----------------
long readDistanceCm() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  unsigned long us = pulseIn(PIN_ECHO, HIGH, ECHO_TIMEOUT_US);
  return (long)(us / 58);   // タイムアウト時は 0（validDistance で捨てる）
}

void updateDistance() {
  long d = readDistanceCm();
  if (drive::validDistance(d)) {
    distanceFails = 0;
    lastDistanceCm = d;
    if (d != lastSentDistance) {
      sendEvent(drive::EVENT_DISTANCE, (uint16_t)d);
      lastSentDistance = d;
    }
  } else if (++distanceFails == DISTANCE_FAIL_LIMIT) {
    lastDistanceCm = -1;
    sendEvent(drive::EVENT_DISTANCE, drive::NO_DISTANCE);
    lastSentDistance = -1;
  }
}

// ---------------- BLE イベント ----------------
void onDriveWritten(BLEDevice, BLECharacteristic c) {
  int sp, st;
  if (drive::decodeDrive(c.value(), c.valueLength(), sp, st)) {
    cmdSpeed = sp;
    cmdSteer = st;
    lastCmdMs = millis();
    rxCount++;
  }
}

void onConnect(BLEDevice central) {
  connected = true;
  lastSentDistance = -1;
  rxCount = 0;
  digitalWrite(LED_BUILTIN, HIGH);
  Serial.print("connected: ");
  Serial.println(central.address());
}

void onDisconnect(BLEDevice central) {
  connected = false;
  stopMotors();
  digitalWrite(LED_BUILTIN, LOW);
  Serial.print("disconnected -> stop: ");
  Serial.println(central.address());
  BLE.advertise();   // 再接続を受け付ける
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 2000) {}

  uint8_t outs[] = {PIN_ENA, PIN_IN1, PIN_IN2, PIN_ENB, PIN_IN3, PIN_IN4, PIN_TRIG, LED_BUILTIN};
  for (uint8_t p : outs) pinMode(p, OUTPUT);
  pinMode(PIN_BUMPER_L, INPUT_PULLUP);
  pinMode(PIN_BUMPER_R, INPUT_PULLUP);
  pinMode(PIN_ECHO, INPUT);
  stopMotors();

  if (!BLE.begin()) {
    // UNO R4 は起動直後の表示を取りこぼすので、2 秒ごとに繰り返し表示＋LED 点滅
    while (true) {
      Serial.println("BLE start failed! (Firmware Updater で無線ファームを更新)");
      for (int i = 0; i < 4; i++) {
        digitalWrite(LED_BUILTIN, i % 2 ? LOW : HIGH);
        delay(500);
      }
    }
  }
  BLE.setLocalName("TiltCar");
  BLE.setDeviceName("TiltCar");
  BLE.setAdvertisedService(carService);
  carService.addCharacteristic(driveChar);
  carService.addCharacteristic(eventChar);
  BLE.addService(carService);

  driveChar.setEventHandler(BLEWritten, onDriveWritten);
  BLE.setEventHandler(BLEConnected, onConnect);
  BLE.setEventHandler(BLEDisconnected, onDisconnect);
  BLE.advertise();
  Serial.println("Advertising as TiltCar ...");
}

// 状態表示: 未接続なら 2 秒ごとに「接続待ち」、接続中なら 1 秒ごとに受信数と指令・モーター出力
void printStatus(unsigned long now) {
  if (!DEBUG_PRINT) return;
  if (!connected) {
    if (now - lastStatusMs < 2000) return;
    lastStatusMs = now;
    Serial.println("Advertising as TiltCar ... (接続待ち)");
    return;
  }
  if (now - lastStatusMs < 1000) return;
  lastStatusMs = now;
  bool failsafe = now - lastCmdMs >= FAILSAFE_MS;
  int sp = failsafe ? 0 : drive::gateSpeed(cmdSpeed, collisionLock);
  int st = failsafe ? 0 : cmdSteer;
  drive::Wheels w = drive::mix(sp, st);
  Serial.print("[rx/sec] "); Serial.print(rxCount);
  Serial.print("  speed="); Serial.print(cmdSpeed);
  Serial.print(" steer="); Serial.print(cmdSteer);
  Serial.print("  -> L="); Serial.print(w.left);
  Serial.print(" R="); Serial.print(w.right);
  Serial.print("  dist=");
  if (!USE_ULTRASONIC) Serial.print("off");
  else if (lastDistanceCm < 0) Serial.print("---");
  else { Serial.print(lastDistanceCm); Serial.print("cm"); }
  if (failsafe) Serial.print("  [FAILSAFE 停止中]");
  if (collisionLock) Serial.print("  [衝突ロック]");
  Serial.println();
  rxCount = 0;
}

void loop() {
  BLE.poll();
  unsigned long now = millis();

  // 1) バンパー（押されると LOW）。ロック中は再検知しない（チャタリング対策）
  bool hitL = digitalRead(PIN_BUMPER_L) == LOW;
  bool hitR = digitalRead(PIN_BUMPER_R) == LOW;
  if ((hitL || hitR) && !collisionLock) {
    collisionLock = true;
    collisionAtMs = now;
    stopMotors();
    uint16_t side = (hitL ? 1 : 0) | (hitR ? 2 : 0);
    sendEvent(drive::EVENT_COLLISION, side);
    Serial.print("COLLISION side=");
    Serial.println(side);
  }
  if (collisionLock && now - collisionAtMs >= COLLISION_LOCK_MS && !hitL && !hitR) {
    collisionLock = false;
  }

  // 2) フェイルセーフ（0.5 秒指令なし or 未接続 → 停止）
  if (connected && now - lastCmdMs < FAILSAFE_MS) {
    setMotors(drive::gateSpeed(cmdSpeed, collisionLock), cmdSteer);
  } else {
    stopMotors();
  }

  // 3) 距離
  if (USE_ULTRASONIC && now - lastDistanceMs >= DISTANCE_INTERVAL_MS) {
    lastDistanceMs = now;
    updateDistance();
  }

  // 4) 状態表示
  printStatus(now);
}
