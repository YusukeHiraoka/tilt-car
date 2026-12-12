/*
  Step2: モーター単体テスト（UNO R4 WiFi + L298N）
  --------------------------------------------------
  BLE なしで、配線とモーターの回る向きを確認する。
  ★ 最初は車輪を浮かせて（箱の上に車体を載せて）試すこと。

  起動 3 秒後に自動で: 左前進 → 右前進 → 両方前進 → 両方後退 → 右旋回 → 左旋回 → 停止
  シリアルモニタ(115200bps)から 1 文字送っても動かせる:
    f=前進  b=後退  l=左旋回  r=右旋回  s=停止  +/-=速さを変える

  確認すること:
    - 「左前進」で左の車輪が前に回るか → 逆なら rc_car.ino の LEFT_REVERSED = true
    - 「右前進」で右の車輪が前に回るか → 逆なら RIGHT_REVERSED = true
    - 遅い速度で止まってしまう → rc_car.ino の MIN_PWM を上げる
*/
const uint8_t PIN_ENA = 5, PIN_IN1 = 4, PIN_IN2 = 7;    // 左
const uint8_t PIN_ENB = 6, PIN_IN3 = 8, PIN_IN4 = 12;   // 右

int pwm = 150;

void motor(uint8_t en, uint8_t a, uint8_t b, int dir, int p) {
  digitalWrite(a, dir > 0 ? HIGH : LOW);
  digitalWrite(b, dir < 0 ? HIGH : LOW);
  analogWrite(en, dir == 0 ? 0 : p);
}

void setLR(int l, int r) {
  motor(PIN_ENA, PIN_IN1, PIN_IN2, l, pwm);
  motor(PIN_ENB, PIN_IN3, PIN_IN4, r, pwm);
}

void step(const char* name, int l, int r, unsigned long ms) {
  Serial.print(name);
  Serial.print("  pwm=");
  Serial.println(pwm);
  setLR(l, r);
  delay(ms);
  setLR(0, 0);
  delay(500);
}

void setup() {
  Serial.begin(115200);
  uint8_t outs[] = {PIN_ENA, PIN_IN1, PIN_IN2, PIN_ENB, PIN_IN3, PIN_IN4};
  for (uint8_t p : outs) pinMode(p, OUTPUT);
  setLR(0, 0);
  delay(3000);

  step("左だけ前進", 1, 0, 1500);
  step("右だけ前進", 0, 1, 1500);
  step("両方前進", 1, 1, 1500);
  step("両方後退", -1, -1, 1500);
  step("右旋回(その場)", 1, -1, 1000);
  step("左旋回(その場)", -1, 1, 1000);
  Serial.println("自動テスト終了。f/b/l/r/s/+/- で操作できます");
}

void loop() {
  if (!Serial.available()) return;
  char c = Serial.read();
  switch (c) {
    case 'f': setLR(1, 1); Serial.println("前進"); break;
    case 'b': setLR(-1, -1); Serial.println("後退"); break;
    case 'l': setLR(-1, 1); Serial.println("左旋回"); break;
    case 'r': setLR(1, -1); Serial.println("右旋回"); break;
    case 's': setLR(0, 0); Serial.println("停止"); break;
    case '+': pwm = min(255, pwm + 20); Serial.print("pwm="); Serial.println(pwm); break;
    case '-': pwm = max(0, pwm - 20); Serial.print("pwm="); Serial.println(pwm); break;
  }
}
