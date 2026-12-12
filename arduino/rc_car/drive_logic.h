// drive_logic.h
// ハードに依存しない計算部分。PC 上の g++ でもテストできるように Arduino.h を使わない。
// 通信形式は仕様書 6 章「Bluetooth通信の設計」に対応。
#pragma once
#include <stdint.h>

namespace drive {

inline int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

struct Wheels {
  int left;   // -100〜100
  int right;  // -100〜100
};

// 仕様書 5-1: 左 = 前後 + 左右、右 = 前後 − 左右（どちらも -100〜100 に制限）
inline Wheels mix(int speed, int steer) {
  speed = clampInt(speed, -100, 100);
  steer = clampInt(steer, -100, 100);
  return { clampInt(speed + steer, -100, 100), clampInt(speed - steer, -100, 100) };
}

// -100〜100 を PWM の大きさ 0〜255 に変換する。
// TT モーターは小さい PWM では回らないので、0 以外は minPwm 以上にする。
inline int toPwm(int value, int minPwm) {
  int a = value < 0 ? -value : value;
  if (a == 0) return 0;
  a = clampInt(a, 0, 100);
  return minPwm + (255 - minPwm) * a / 100;
}

// ---- drive（スマホ → 車、書き込み）----
// 2 バイト: [0]=速度, [1]=操舵。どちらも符号付き 8 ビット (-100〜100)
inline bool decodeDrive(const uint8_t* data, int len, int& speed, int& steer) {
  if (data == nullptr || len != 2) return false;
  speed = clampInt((int8_t)data[0], -100, 100);
  steer = clampInt((int8_t)data[1], -100, 100);
  return true;
}

// ---- event（車 → スマホ、通知）----
// 3 バイト: [0]=種類, [1..2]=値（符号なし 16 ビット、リトルエンディアン）
enum EventType : uint8_t {
  EVENT_COLLISION = 1,   // 値: どのスイッチか（1=左, 2=右, 3=両方）
  EVENT_DISTANCE = 2,    // 値: 距離 cm（NO_DISTANCE = 測定できない／遠い）
};
const uint16_t NO_DISTANCE = 0xFFFF;
const int EVENT_LEN = 3;

inline void encodeEvent(uint8_t type, uint16_t value, uint8_t out[EVENT_LEN]) {
  out[0] = type;
  out[1] = (uint8_t)(value & 0xFF);
  out[2] = (uint8_t)(value >> 8);
}

// 衝突直後のロック中は前進を禁止（後退は許可して、ぶつかった物から離れられる）
inline int gateSpeed(int speed, bool collisionLock) {
  if (collisionLock && speed > 0) return 0;
  return speed;
}

// 超音波の測定値が使えるか（タイムアウト=0、範囲外は異常値として捨てる）
inline bool validDistance(long cm) { return cm >= 2 && cm <= 400; }

}  // namespace drive
