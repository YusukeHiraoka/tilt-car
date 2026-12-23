// 通信の取り決めと計算（Web 側）。Arduino 側の UUID・形式と必ず揃えること。

export const SERVICE_UUID = "7a1e0001-5c2b-4f3e-9d6a-1b2c3d4e5f60";

// --- Step1 傾きテスト用（arduino/01_ble_tilt_test）---
export const TILT_CHAR_UUID = "7a1e0002-5c2b-4f3e-9d6a-1b2c3d4e5f60";
export const DEVICE_NAME_PREFIX = "TiltBot";

// --- ラジコン本番用（arduino/rc_car）。仕様書 6 章 ---
export const CAR_NAME = "TiltCar";
export const DRIVE_UUID = "7a1e0003-5c2b-4f3e-9d6a-1b2c3d4e5f60"; // drive: 書き込み 2 バイト [速度, 操舵] (int8)
export const EVENT_UUID = "7a1e0004-5c2b-4f3e-9d6a-1b2c3d4e5f60"; // event: 通知 3 バイト [種類, 値(uint16 LE)]
export const CONFIG_UUID = "7a1e0005-5c2b-4f3e-9d6a-1b2c3d4e5f60"; // config: 書き込み 1 バイト（bit0 = 自動ブレーキ）
export const EVENT = { COLLISION: 1, DISTANCE: 2, BRAKE: 3 };   // COLLISION はバンパー廃止により未使用（番号は予約）
export const NO_DISTANCE = 0xffff;

// 仕様書 5-1, 5-2
export const DRIVE = {
  deadzoneDeg: 5,    // ±5° 以内は停止
  maxTiltDeg: 30,    // ±30° で最大
  approachCm: 40,    // 40cm 未満で接近警告（注意）
  dangerCm: 15,      // 15cm 未満は「危険」（音と表示が強くなる）
  brakeBaseCm: 15,   // 自動ブレーキの停止距離（rc_car.ino の BRAKE_BASE_CM と同じ値にする）
  brakeExtraAtFullCm: 35,   // 全速のときに足す距離（BRAKE_EXTRA_AT_FULL_CM と同じ値にする）
};

export const LIMIT = 90;

export function clamp(v, min = -LIMIT, max = LIMIT) {
  if (!Number.isFinite(v)) return 0;
  return Math.min(max, Math.max(min, v));
}

// ---------- Step1: 傾きテスト ----------
export function toTilt(beta, gamma, offset = { pitch: 0, roll: 0 }) {
  return {
    pitch: Math.round(clamp((beta ?? 0) - offset.pitch)),
    roll: Math.round(clamp((gamma ?? 0) - offset.roll)),
  };
}

export function encodeTilt({ pitch, roll }) {
  return new TextEncoder().encode(`${Math.round(clamp(pitch))},${Math.round(clamp(roll))}`);
}

export function decodeTilt(bytes) {
  const m = /^(-?\d{1,3}),(-?\d{1,3})$/.exec(new TextDecoder().decode(bytes).trim());
  if (!m) return null;
  return { pitch: clamp(Number(m[1])), roll: clamp(Number(m[2])) };
}

// ---------- ラジコン ----------

// 角度(°) → -100〜100。不感帯を引いてから、maxTilt で 100 になるよう比例させる
export function angleToPower(deg, { deadzoneDeg, maxTiltDeg } = DRIVE) {
  if (!Number.isFinite(deg)) return 0;
  const a = Math.abs(deg);
  if (a <= deadzoneDeg) return 0;
  const p = ((a - deadzoneDeg) / (maxTiltDeg - deadzoneDeg)) * 100;
  return Math.round(Math.sign(deg) * Math.min(100, p));
}

// 縦持ち。画面の上側を向こうへ倒す（beta が減る）と前進、右に倒す（gamma が増える）と右へ。
// offset は「今の姿勢を 0 にする」で記録した beta / gamma
export function tiltToDrive(beta, gamma, offset = { beta: 0, gamma: 0 }, maxSpeed = 100) {
  const scale = clamp(maxSpeed, 0, 100) / 100;
  const speed = Math.round(-angleToPower((beta ?? 0) - offset.beta) * scale);
  const steer = Math.round(angleToPower((gamma ?? 0) - offset.gamma) * scale);
  return { speed: speed || 0, steer: steer || 0 }; // -0 を 0 に
}

// Arduino の drive::mix と同じ（画面の速度メーター用）
export function mix(speed, steer) {
  const c = (v) => clamp(v, -100, 100);
  return { left: c(speed + steer), right: c(speed - steer) };
}

// drive: 2 バイト（符号付き 8 ビット × 2）
export function encodeDrive({ speed, steer }) {
  const c = (v) => Math.round(clamp(v, -100, 100)) || 0;
  return new Uint8Array(new Int8Array([c(speed), c(steer)]).buffer);
}

export function decodeDrive(bytes) {
  if (bytes.length !== 2) return null;
  const v = new Int8Array(bytes.buffer, bytes.byteOffset, 2);
  return { speed: clamp(v[0], -100, 100), steer: clamp(v[1], -100, 100) };
}

// event: DataView（characteristicvaluechanged の value）→ イベント
//   { type: "collision", left, right } | { type: "distance", cm }（cm=null は測定不能）| { type: "brake", on } | null
export function decodeEvent(view) {
  if (!view || view.byteLength < 3) return null;
  const type = view.getUint8(0);
  const value = view.getUint16(1, true);
  if (type === EVENT.COLLISION) return { type: "collision", left: !!(value & 1), right: !!(value & 2) };
  if (type === EVENT.DISTANCE) return { type: "distance", cm: value === NO_DISTANCE ? null : value };
  if (type === EVENT.BRAKE) return { type: "brake", on: value !== 0 };
  return null;
}

// config: 1 バイト。bit0 = 自動ブレーキを使う
export function encodeConfig({ autoBrake }) {
  return new Uint8Array([autoBrake ? 1 : 0]);
}

// 速さに応じた自動ブレーキの停止距離（Arduino の drive::brakeDistanceCm と同じ。画面の表示用）
export function brakeDistanceCm(speed, { brakeBaseCm, brakeExtraAtFullCm } = DRIVE) {
  const s = Math.min(100, Math.max(0, Math.round(speed) || 0));
  return brakeBaseCm + Math.trunc((brakeExtraAtFullCm * s) / 100);
}

// 自動ブレーキ中は前進だけ止める（Arduino の drive::gateForward と同じ。画面のメーター用）
export function gateForward(speed, brake) {
  return brake && speed > 0 ? 0 : speed;
}

// 距離 → 警告の段階。null = 警告なし / "caution" = 注意 / "danger" = 危険
export function warnLevel(cm, { approachCm, dangerCm } = DRIVE) {
  if (cm == null || !Number.isFinite(cm) || cm < 0 || cm >= approachCm) return null;
  return cm < dangerCm ? "danger" : "caution";
}

// 距離 → 接近警告（音・振動）の間隔(ms)。近いほど短い。警告不要なら null
//   40cm 近くで 700ms、15cm で約 260ms、5cm 以下で 60ms（ほぼ連続音）
export function beepIntervalMs(cm, approachCm = DRIVE.approachCm) {
  if (cm == null || !Number.isFinite(cm) || cm < 0 || cm >= approachCm) return null;
  const near = 5;
  const t = Math.max(0, cm - near) / (approachCm - near);
  return Math.round(60 + t * 640);
}
