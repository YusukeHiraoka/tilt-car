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
  EVENT_COLLISION = 1,   // 未使用（バンパースイッチ廃止）。番号は互換のため予約
  EVENT_DISTANCE = 2,    // 値: 距離 cm（NO_DISTANCE = 測定できない／遠い）
  EVENT_BRAKE = 3,       // 値: 1 = 自動ブレーキ作動、0 = 解除
};
const uint16_t NO_DISTANCE = 0xFFFF;
const int EVENT_LEN = 3;

inline void encodeEvent(uint8_t type, uint16_t value, uint8_t out[EVENT_LEN]) {
  out[0] = type;
  out[1] = (uint8_t)(value & 0xFF);
  out[2] = (uint8_t)(value >> 8);
}

// 超音波の測定値が使えるか（タイムアウト=0、範囲外は異常値として捨てる）
inline bool validDistance(long cm) { return cm >= 2 && cm <= 400; }

// ---- 自動ブレーキ ----
// 前方が onCm 未満になったら作動し、offCm 以上に離れるまで解除しない（境目でガタガタしないように差をつける）。
// 長い間（lostMs）測れないときは「前に何もない（遠い）」とみなして解除する。
struct Brake {
  bool on = false;
  unsigned long lastValidMs = 0;
};

// cm: 今回測れた距離（測れなかったときは -1）。状態が変わったら true を返す
inline bool updateBrake(Brake& b, long cm, unsigned long now, int onCm, int offCm, unsigned long lostMs) {
  bool prev = b.on;
  if (cm >= 0) {
    b.lastValidMs = now;
    if (!b.on && cm < onCm) b.on = true;
    else if (b.on && cm >= offCm) b.on = false;
  } else if (b.on && now - b.lastValidMs >= lostMs) {
    b.on = false;
  }
  return b.on != prev;
}

// 速さに応じた停止距離（cm）。速く走るほど止まるまでに進むので、早めにブレーキをかける。
//   前進の速度 0〜100 に対して baseCm 〜 baseCm + extraAtFullCm（後退・停止中は baseCm）
inline int brakeDistanceCm(int speed, int baseCm, int extraAtFullCm) {
  int s = clampInt(speed, 0, 100);
  return baseCm + extraAtFullCm * s / 100;
}

// 自動ブレーキ中は前進だけ止める（後退・その場旋回はできるので、壁から離れられる）
inline int gateForward(int speed, bool brake) { return (brake && speed > 0) ? 0 : speed; }

// ---- LED マトリクスの表示 ----
enum Face : uint8_t { FACE_WAIT, FACE_SMILE, FACE_FWD, FACE_BACK, FACE_LEFT, FACE_RIGHT, FACE_LOST, FACE_BRAKE };

// speed は自動ブレーキを反映したあとの値
inline Face chooseFace(bool connected, bool failsafe, bool brake, int speed, int steer) {
  if (!connected) return FACE_WAIT;          // 接続待ち
  if (failsafe) return FACE_LOST;            // 指令が届かず停止中
  int as = speed < 0 ? -speed : speed;
  int at = steer < 0 ? -steer : steer;
  if (as == 0 && at == 0) return brake ? FACE_BRAKE : FACE_SMILE;
  if (at > as) return steer > 0 ? FACE_RIGHT : FACE_LEFT;
  return speed > 0 ? FACE_FWD : FACE_BACK;
}

}  // namespace drive
