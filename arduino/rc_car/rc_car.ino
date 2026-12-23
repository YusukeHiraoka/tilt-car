/*
  スマホ傾き操作ラジコン — 車側プログラム（Arduino UNO R4 WiFi）
  ------------------------------------------------------------------
  仕様書（最新版 2026/12/8）に対応。

  BLE（仕様書 6 章）: 独自サービス 1 つに、キャラクタリスティック 3 つ
    drive   スマホ → 車  書き込み  2 バイト: 速度, 操舵（各 int8, -100〜100）。両方 0 で停止
    event   車 → スマホ  通知      3 バイト: 種類, 値(uint16 LE)
                                    種類 2 = 距離 cm（0xFFFF=測定不能）、種類 3 = 自動ブレーキ（1=作動, 0=解除）
                                    種類 1（衝突）はバンパー廃止により未使用
    config  スマホ → 車  書き込み  1 バイト: bit0 = 自動ブレーキを使う（初期値 1）
  安全装置:
    - 0.5 秒間指令が来ない / Bluetooth 切断 → 停止
    - 自動ブレーキ: 前方が「停止距離」未満で前進だけ止める（後退・旋回は可）。停止距離は速さに応じて
      10cm（ゆっくり）〜 25cm（全速）。停止距離 + 5cm 以上離れると解除
    - 止めるときはモーターにブレーキをかける（電気を切るだけだと惰性で進むため）
    - 超音波はタイムアウト付きで測り、異常値は捨てる（40cm 未満の警告音はスマホ側で鳴らす）
  表示: 基板の LED マトリクスに、接続待ち・笑顔（停止）・矢印（進む向き）・×（指令途絶）・！（自動ブレーキ）

  必要ライブラリ: ArduinoBLE（LED マトリクスの Arduino_LED_Matrix は UNO R4 のボードに最初から入っている）
  ピン割当（仕様書 7-4）:
    左モーター  ENA:D5  IN1:D4  IN2:D7
    右モーター  ENB:D6  IN3:D8  IN4:D12
    超音波      TRIG:D10  ECHO:D11
*/
#include <ArduinoBLE.h>
#include "Arduino_LED_Matrix.h"
#include "drive_logic.h"
#include "matrix_faces.h"

// ---------------- 設定（実機に合わせて調整）----------------
const uint8_t PIN_ENA = 5, PIN_IN1 = 4, PIN_IN2 = 7;    // 左
const uint8_t PIN_ENB = 6, PIN_IN3 = 8, PIN_IN4 = 12;   // 右
const uint8_t PIN_TRIG = 10, PIN_ECHO = 11;

const bool LEFT_REVERSED = false;   // 前進させたのに後ろに回る側を true にする
const bool RIGHT_REVERSED = false;
const int MIN_PWM = 90;             // これ未満だとモーターが唸るだけで回らない（02_motor_test で調べる）
const bool USE_ULTRASONIC = true;   // HC-SR04 を付けていなければ false

const unsigned long FAILSAFE_MS = 500;
const unsigned long DISTANCE_INTERVAL_MS = 60;    // 自動ブレーキが間に合うよう、短めの間隔で測る
const unsigned long ECHO_TIMEOUT_US = 25000;   // 約 4m。これ以上待たない（固まる互換品対策）
const int DISTANCE_FAIL_LIMIT = 5;             // 5 回続けて測れなければ「測定不能」を通知
const bool DEBUG_PRINT = true;                 // 1 秒ごとに状態をシリアルモニタへ表示（本番で邪魔なら false）

// 自動ブレーキの停止距離 = BRAKE_BASE_CM + BRAKE_EXTRA_AT_FULL_CM × 速度/100
//   （速度 30 で約 14cm、60 で 19cm、100 で 25cm）。まだぶつかるなら、どちらかを大きくする
//   変えたら web/protocol.js の brakeBaseCm / brakeExtraAtFullCm も同じ値にする（画面の表示用）
const int BRAKE_BASE_CM = 10;
const int BRAKE_EXTRA_AT_FULL_CM = 15;
const int BRAKE_RELEASE_MARGIN_CM = 5;   // 停止距離 + この値 以上離れたら解除
const unsigned long BRAKE_LOST_MS = 2000;   // この間ずっと測れなければ「前に何もない」とみなして解除
const bool MATRIX_USB_REAR = true;     // UNO の USB-C を後ろ向きに載せた場合 true。矢印が逆向きなら false

// ---------------- BLE ----------------
BLEService carService("7a1e0001-5c2b-4f3e-9d6a-1b2c3d4e5f60");
BLECharacteristic driveChar("7a1e0003-5c2b-4f3e-9d6a-1b2c3d4e5f60",
                            BLEWrite | BLEWriteWithoutResponse, 2, true);
BLECharacteristic eventChar("7a1e0004-5c2b-4f3e-9d6a-1b2c3d4e5f60",
                            BLERead | BLENotify, drive::EVENT_LEN, true);
BLECharacteristic configChar("7a1e0005-5c2b-4f3e-9d6a-1b2c3d4e5f60",
                             BLERead | BLEWrite, 1, true);

ArduinoLEDMatrix matrix;
void showFace(unsigned long now);   // 下で定義

// ---------------- 状態 ----------------
int cmdSpeed = 0, cmdSteer = 0;
unsigned long lastCmdMs = 0;
bool connected = false;
unsigned long lastDistanceMs = 0;
long lastSentDistance = -1;
int distanceFails = 0;
unsigned long rxCount = 0;        // 受信した drive 指令の数（1 秒ごとにリセット）
unsigned long lastStatusMs = 0;
long lastDistanceCm = -1;         // 表示用（-1 = 測定不能）
bool autoBrakeEnabled = true;     // スマホの「自動ブレーキ」スイッチ
drive::Brake brake;
int shownFace = -1;               // LED マトリクスに今出している絵柄（点滅中の消灯は 100 を足して区別）

// ---------------- モーター ----------------
void driveOne(uint8_t en, uint8_t inA, uint8_t inB, int value, bool reversed) {
  if (reversed) value = -value;
  if (value > 0) {
    digitalWrite(inA, HIGH); digitalWrite(inB, LOW);
  } else if (value < 0) {
    digitalWrite(inA, LOW); digitalWrite(inB, HIGH);
  } else {
    // 停止: IN を両方 LOW にしたまま EN を全開にすると、モーターにブレーキがかかる（L298N の「急停止」）。
    // EN を 0 にするだけだと電気が切れるだけで、車は惰性で進んでしまう
    digitalWrite(inA, LOW); digitalWrite(inB, LOW);
    analogWrite(en, 255);
    return;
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

void setBrake(bool on) {
  sendEvent(drive::EVENT_BRAKE, on ? 1 : 0);
  Serial.println(on ? "AUTO BRAKE: 作動（前進を止めた）" : "AUTO BRAKE: 解除");
}

void updateDistance(unsigned long now) {
  long d = readDistanceCm();
  bool valid = drive::validDistance(d);
  // 今スマホが求めている前進の速さで、停止距離を決める（ブレーキ中もスマホの指令で計算する）
  bool failsafe = now - lastCmdMs >= FAILSAFE_MS;
  int onCm = drive::brakeDistanceCm(failsafe ? 0 : cmdSpeed, BRAKE_BASE_CM, BRAKE_EXTRA_AT_FULL_CM);
  if (autoBrakeEnabled && drive::updateBrake(brake, valid ? d : -1, now, onCm, onCm + BRAKE_RELEASE_MARGIN_CM, BRAKE_LOST_MS)) {
    setBrake(brake.on);
  }
  if (valid) {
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

void onConfigWritten(BLEDevice, BLECharacteristic c) {
  if (c.valueLength() < 1) return;
  autoBrakeEnabled = (c.value()[0] & 1) != 0;
  Serial.println(autoBrakeEnabled ? "config: 自動ブレーキ ON" : "config: 自動ブレーキ OFF");
  if (!autoBrakeEnabled && brake.on) {
    brake.on = false;
    setBrake(false);
  }
}

void onConnect(BLEDevice central) {
  connected = true;
  lastSentDistance = -1;
  rxCount = 0;
  if (brake.on) sendEvent(drive::EVENT_BRAKE, 1);   // つないだ時点でブレーキ中なら知らせる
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
  pinMode(PIN_ECHO, INPUT);
  stopMotors();
  matrix.begin();
  showFace(millis());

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
  carService.addCharacteristic(configChar);
  BLE.addService(carService);
  uint8_t cfg = autoBrakeEnabled ? 1 : 0;
  configChar.writeValue(&cfg, 1);

  driveChar.setEventHandler(BLEWritten, onDriveWritten);
  configChar.setEventHandler(BLEWritten, onConfigWritten);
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
  int sp = failsafe ? 0 : drive::gateForward(cmdSpeed, brake.on);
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
  if (brake.on) Serial.print("  [自動ブレーキ]");
  if (!autoBrakeEnabled) Serial.print("  (自動ブレーキ OFF)");
  Serial.println();
  rxCount = 0;
}

// LED マトリクス: 状態が変わったとき（と点滅の切り替わり）だけ描き直す
void showFace(unsigned long now) {
  bool failsafe = now - lastCmdMs >= FAILSAFE_MS;
  int sp = failsafe ? 0 : drive::gateForward(cmdSpeed, brake.on);
  int st = failsafe ? 0 : cmdSteer;
  drive::Face f = drive::chooseFace(connected, failsafe, brake.on, sp, st);
  bool blinkOff = false;
  if (f == drive::FACE_WAIT) blinkOff = (now / 500) % 2;        // 接続待ちはゆっくり点滅
  if (f == drive::FACE_BRAKE) blinkOff = (now / 150) % 2;       // 自動ブレーキは速く点滅
  int key = f + (blinkOff ? 100 : 0);
  if (key == shownFace) return;
  shownFace = key;
  uint8_t frame[8][12];
  faces::drawFace(f, blinkOff, MATRIX_USB_REAR, frame);
  matrix.renderBitmap(frame, 8, 12);
}

void loop() {
  BLE.poll();
  unsigned long now = millis();

  // 1) フェイルセーフ（0.5 秒指令なし or 未接続 → 停止）。自動ブレーキ中は前進だけ止める
  if (connected && now - lastCmdMs < FAILSAFE_MS) {
    setMotors(drive::gateForward(cmdSpeed, brake.on), cmdSteer);
  } else {
    stopMotors();
  }

  // 2) 距離（自動ブレーキの判定もここ）
  if (USE_ULTRASONIC && now - lastDistanceMs >= DISTANCE_INTERVAL_MS) {
    lastDistanceMs = now;
    updateDistance(now);
  }

  // 3) LED マトリクスと状態表示
  showFace(now);
  printStatus(now);
}
