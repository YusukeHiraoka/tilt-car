import { test } from "node:test";
import assert from "node:assert/strict";
import {
  clamp, toTilt, encodeTilt, decodeTilt,
  angleToPower, tiltToDrive, mix, encodeDrive, decodeDrive, decodeEvent, beepIntervalMs, warnLevel, encodeConfig, gateForward, brakeDistanceCm, NO_DISTANCE,
} from "../web/protocol.js";

const enc = (s) => new TextEncoder().encode(s);

// ---- Step1 傾きテスト ----
test("clamp は ±90 に制限し、NaN は 0", () => {
  assert.equal(clamp(120), 90);
  assert.equal(clamp(-200), -90);
  assert.equal(clamp(NaN), 0);
});

test("toTilt はオフセットを引いて丸める", () => {
  assert.deepEqual(toTilt(30.4, -10.6, { pitch: 10, roll: 0 }), { pitch: 20, roll: -11 });
});

test("tilt: encode → decode", () => {
  for (const t of [{ pitch: 0, roll: 0 }, { pitch: -90, roll: 90 }, { pitch: 45, roll: -7 }]) {
    assert.deepEqual(decodeTilt(encodeTilt(t)), t);
  }
  assert.equal(decodeTilt(enc("abc")), null);
});

// ---- ラジコン（仕様書 4-1）----
test("不感帯 ±5° 以内は 0", () => {
  assert.equal(angleToPower(0), 0);
  assert.equal(angleToPower(5), 0);
  assert.equal(angleToPower(-4.9), 0);
});

test("±30° で最大 100、それ以上も 100", () => {
  assert.equal(angleToPower(30), 100);
  assert.equal(angleToPower(-45), -100);
  assert.equal(angleToPower(17.5), 50); // 不感帯の外側で比例
});

test("前に倒す(beta 減)と前進、右に倒す(gamma 増)と右", () => {
  const d = tiltToDrive(-30, 30);
  assert.equal(d.speed, 100);
  assert.equal(d.steer, 100);
  assert.deepEqual(tiltToDrive(40, 0, { beta: 40, gamma: 0 }), { speed: 0, steer: 0 }); // キャリブレーション
});

test("最高速度スライダーで上限がかかる", () => {
  assert.deepEqual(tiltToDrive(-60, 0, undefined, 60), { speed: 60, steer: 0 });
});

test("mix: 左 = 速度 + 操舵、右 = 速度 − 操舵、±100 に制限", () => {
  assert.deepEqual(mix(50, 20), { left: 70, right: 30 });
  assert.deepEqual(mix(100, 50), { left: 100, right: 50 });
  assert.deepEqual(mix(0, -40), { left: -40, right: 40 });
});

test("drive: 2 バイトの符号付き整数（仕様書 6 章）", () => {
  for (const d of [{ speed: 0, steer: 0 }, { speed: -100, steer: 100 }, { speed: 37, steer: -5 }]) {
    const b = encodeDrive(d);
    assert.equal(b.length, 2);
    assert.deepEqual(decodeDrive(b), d);
  }
  assert.deepEqual([...encodeDrive({ speed: -1, steer: 250 })], [0xff, 100]); // -1 は 0xFF、範囲外は 100
  assert.deepEqual([...encodeDrive({ speed: -0.4, steer: NaN })], [0, 0]);
});

test("event: 1 バイト目が種類、続く 2 バイトが値（リトルエンディアン）", () => {
  const view = (bytes) => new DataView(new Uint8Array(bytes).buffer);
  assert.deepEqual(decodeEvent(view([2, 23, 0])), { type: "distance", cm: 23 });
  assert.deepEqual(decodeEvent(view([2, 0x2c, 0x01])), { type: "distance", cm: 300 });
  assert.deepEqual(decodeEvent(view([2, 0xff, 0xff])), { type: "distance", cm: null });
  assert.deepEqual(decodeEvent(view([1, 3, 0])), { type: "collision", left: true, right: true });
  assert.deepEqual(decodeEvent(view([1, 2, 0])), { type: "collision", left: false, right: true });
  assert.deepEqual(decodeEvent(view([3, 1, 0])), { type: "brake", on: true });
  assert.deepEqual(decodeEvent(view([3, 0, 0])), { type: "brake", on: false });
  assert.equal(decodeEvent(view([9, 0, 0])), null);
  assert.equal(decodeEvent(view([1, 0])), null);
});

test("自動ブレーキ: config は 1 バイト、ブレーキ中は前進だけ 0", () => {
  assert.deepEqual([...encodeConfig({ autoBrake: true })], [1]);
  assert.deepEqual([...encodeConfig({ autoBrake: false })], [0]);
  assert.equal(gateForward(50, true), 0);
  assert.equal(gateForward(-50, true), -50);
  assert.equal(gateForward(50, false), 50);
});

test("自動ブレーキの停止距離: 速いほど遠くで止める（Arduino と同じ計算）", () => {
  assert.equal(brakeDistanceCm(0), 15);
  assert.equal(brakeDistanceCm(-60), 15);
  assert.equal(brakeDistanceCm(60), 36);
  assert.equal(brakeDistanceCm(100), 50);
});

test("接近警告: 40cm 以上・測定不能は鳴らさない、近いほど短い間隔", () => {
  assert.equal(beepIntervalMs(40), null);
  assert.equal(beepIntervalMs(-1), null);
  assert.equal(beepIntervalMs(null), null);
  assert.ok(beepIntervalMs(10) < beepIntervalMs(30));
  assert.equal(beepIntervalMs(3), 60);
  assert.ok(beepIntervalMs(39) >= 650);
});

test("警告の段階: 40cm 未満で注意、15cm 未満で危険", () => {
  assert.equal(warnLevel(40), null);
  assert.equal(warnLevel(null), null);
  assert.equal(warnLevel(39), "caution");
  assert.equal(warnLevel(15), "caution");
  assert.equal(warnLevel(14), "danger");
});
