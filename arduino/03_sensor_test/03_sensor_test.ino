/*
  Step3: センサー単体テスト（バンパースイッチ + HC-SR04）
  ------------------------------------------------------
  BLE・モーターなしで、センサーの配線を確認する。シリアルモニタ 115200bps。
    バンパー: COM → GND、NO → D2(左) / D3(右)。押すと LOW になる
    HC-SR04 : VCC → 5V、GND → GND、TRIG → D10、ECHO → D11

  表示例:  dist= 23cm  L=-  R=-
           dist= 23cm  L=HIT R=-   ← 左スイッチを押したとき
  確認すること:
    - スイッチを 10 回押して 10 回 HIT が出るか（仕様書の「10 回ぶつけて検知率を測る」の練習）
    - 手を近づけると距離が減るか。何もないとき "---" になるのは正常（4m 以上 or 反射なし）
*/
const uint8_t PIN_BUMPER_L = 2, PIN_BUMPER_R = 3;
const uint8_t PIN_TRIG = 10, PIN_ECHO = 11;

int countL = 0, countR = 0;
bool prevL = false, prevR = false;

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
  pinMode(PIN_BUMPER_L, INPUT_PULLUP);
  pinMode(PIN_BUMPER_R, INPUT_PULLUP);
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
}

void loop() {
  bool l = digitalRead(PIN_BUMPER_L) == LOW;
  bool r = digitalRead(PIN_BUMPER_R) == LOW;
  if (l && !prevL) countL++;
  if (r && !prevR) countR++;
  prevL = l;
  prevR = r;

  int d = readDistanceCm();
  Serial.print("dist=");
  if (d < 0) Serial.print("  ---");
  else { Serial.print(d < 100 ? (d < 10 ? "   " : "  ") : " "); Serial.print(d); Serial.print("cm"); }
  Serial.print("  L="); Serial.print(l ? "HIT" : "-  ");
  Serial.print(" R="); Serial.print(r ? "HIT" : "-  ");
  Serial.print("  回数 L:"); Serial.print(countL);
  Serial.print(" R:"); Serial.println(countR);
  delay(100);
}
