// Arduino 側の計算ロジック (arduino/rc_car/drive_logic.h) を PC でテストする
//   npm run test:cpp
#include <cassert>
#include <cstdio>
#include "drive_logic.h"

using namespace drive;

int main() {
  // mix（仕様書 5-1）
  Wheels w = mix(50, 20);   assert(w.left == 70 && w.right == 30);
  w = mix(100, 50);         assert(w.left == 100 && w.right == 50);
  w = mix(-100, -100);      assert(w.left == -100 && w.right == 0);
  w = mix(300, 0);          assert(w.left == 100 && w.right == 100);

  // toPwm
  assert(toPwm(0, 90) == 0);
  assert(toPwm(100, 90) == 255);
  assert(toPwm(-100, 90) == 255);
  assert(toPwm(1, 90) >= 90);
  assert(toPwm(50, 90) == 90 + 165 * 50 / 100);

  // decodeDrive（2 バイト、符号付き）
  int sp = 0, st = 0;
  uint8_t d1[2] = {12, (uint8_t)(int8_t)-35};
  assert(decodeDrive(d1, 2, sp, st) && sp == 12 && st == -35);
  uint8_t d2[2] = {(uint8_t)(int8_t)-100, 100};
  assert(decodeDrive(d2, 2, sp, st) && sp == -100 && st == 100);
  uint8_t d3[2] = {127, (uint8_t)(int8_t)-128};             // 範囲外は丸める
  assert(decodeDrive(d3, 2, sp, st) && sp == 100 && st == -100);
  assert(!decodeDrive(d1, 1, sp, st));
  assert(!decodeDrive(d1, 3, sp, st));
  assert(!decodeDrive(nullptr, 2, sp, st));

  // encodeEvent（3 バイト、リトルエンディアン）
  uint8_t e[EVENT_LEN];
  encodeEvent(EVENT_DISTANCE, 23, e);       assert(e[0] == 2 && e[1] == 23 && e[2] == 0);
  encodeEvent(EVENT_DISTANCE, 300, e);      assert(e[1] == 0x2C && e[2] == 0x01);
  encodeEvent(EVENT_COLLISION, 3, e);       assert(e[0] == 1 && e[1] == 3 && e[2] == 0);
  encodeEvent(EVENT_DISTANCE, NO_DISTANCE, e); assert(e[1] == 0xFF && e[2] == 0xFF);

  // gateSpeed（衝突ロック中は前進禁止、後退は可）
  assert(gateSpeed(50, true) == 0);
  assert(gateSpeed(-50, true) == -50);
  assert(gateSpeed(50, false) == 50);

  // validDistance
  assert(!validDistance(0) && !validDistance(1) && validDistance(2) && validDistance(400) && !validDistance(401));

  std::puts("drive_logic: all tests passed");
  return 0;
}
