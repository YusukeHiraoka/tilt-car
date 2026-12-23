/*
  Step3: センサー単体テスト（HC-SR04 超音波センサー）
  ------------------------------------------------------
  BLE・モーターなしで、超音波センサーの配線を確認する。シリアルモニタ 115200bps。
    HC-SR04 : VCC → 5V（L298N の +5V 端子でも可）、GND → GND、TRIG → D10、ECHO → D11

  表示例:  dist=  23cm
           dist=  12cm  ← 20cm 未満（スマホで警告音が鳴る距離）
  確認すること:
    - 手を近づけると距離が減るか。何もないとき "---" になるのは正常（4m 以上 or 反射なし）
    - 定規を当てて、10cm・20cm・30cm で表示がほぼ合うか
*/
const uint8_t PIN_TRIG = 10, PIN_ECHO = 11;
const int APPROACH_CM = 20;   // スマホ側の接近警告と同じ値（web/protocol.js の DRIVE.approachCm）

int readDistanceCm() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  unsigned long us = pulseIn(PIN_ECHO, HIGH, 25000UL);
  return us == 0 ? -1 : (int)(us / 58);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
}

void loop() {
  int d = readDistanceCm();
  Serial.print("dist=");
  if (d < 0) Serial.print("  ---");
  else { Serial.print(d < 100 ? (d < 10 ? "   " : "  ") : " "); Serial.print(d); Serial.print("cm"); }
  if (d >= 0 && d < APPROACH_CM) Serial.print("  ← 20cm 未満（スマホで警告音が鳴る距離）");
  Serial.println();
  delay(100);
}
