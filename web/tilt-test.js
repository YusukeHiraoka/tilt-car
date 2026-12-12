import {
  SERVICE_UUID, TILT_CHAR_UUID, DEVICE_NAME_PREFIX, toTilt, encodeTilt,
} from "./protocol.js";

const SEND_INTERVAL_MS = 50; // 20Hz。速すぎると BLE が詰まるのでこの程度が無難

const $ = (id) => document.getElementById(id);
const ui = {
  support: $("support"), bleState: $("bleState"), sensorState: $("sensorState"),
  sentCount: $("sentCount"), pitch: $("pitch"), roll: $("roll"), dot: $("dot"), log: $("log"),
  btnConnect: $("btnConnect"), btnSensor: $("btnSensor"), btnCalib: $("btnCalib"),
  btnDisconnect: $("btnDisconnect"), manual: $("manual"), manPitch: $("manPitch"), manRoll: $("manRoll"),
};

let device = null;
let tiltChar = null;
let writing = false;          // 書き込み中は次を送らない（キュー詰まり防止）
let sent = 0;
let lastRaw = { beta: 0, gamma: 0 };
let offset = { pitch: 0, roll: 0 };
let current = { pitch: 0, roll: 0 };
let lastSentText = "";

function log(msg) {
  const t = new Date().toLocaleTimeString();
  ui.log.textContent = `[${t}] ${msg}\n` + ui.log.textContent.slice(0, 4000);
}

// ---------- 対応チェック ----------
if (!navigator.bluetooth) {
  ui.support.textContent = "このブラウザは Web Bluetooth 非対応です。iPhone では Bluefy、Android/PC では Chrome で開いてください。";
  ui.support.classList.add("error");
  ui.btnConnect.disabled = true;
} else if (!window.isSecureContext) {
  ui.support.textContent = "HTTPS で開いてください（GitHub Pages なら OK）。";
  ui.support.classList.add("error");
}

// ---------- BLE ----------
ui.btnConnect.addEventListener("click", async () => {
  try {
    log("デバイスを探しています…");
    device = await navigator.bluetooth.requestDevice({
      filters: [{ namePrefix: DEVICE_NAME_PREFIX }],
      optionalServices: [SERVICE_UUID],
    });
    device.addEventListener("gattserverdisconnected", onDisconnected);
    ui.bleState.textContent = "接続中…";
    const server = await device.gatt.connect();
    const service = await server.getPrimaryService(SERVICE_UUID);
    tiltChar = await service.getCharacteristic(TILT_CHAR_UUID);
    ui.bleState.textContent = `接続済み (${device.name})`;
    ui.btnDisconnect.disabled = false;
    log(`接続しました: ${device.name}`);
  } catch (e) {
    ui.bleState.textContent = "未接続";
    log(`接続失敗: ${e.message}`);
  }
});

ui.btnDisconnect.addEventListener("click", () => device?.gatt?.connected && device.gatt.disconnect());

function onDisconnected() {
  tiltChar = null;
  ui.bleState.textContent = "切断";
  ui.btnDisconnect.disabled = true;
  log("切断されました");
}

async function sendTilt(tilt) {
  if (!tiltChar || writing) return;
  const bytes = encodeTilt(tilt);
  const text = new TextDecoder().decode(bytes);
  if (text === lastSentText) return; // 変化がなければ送らない
  writing = true;
  try {
    // 応答なし書き込みの方が速い。未対応環境では通常の書き込みにフォールバック
    if (tiltChar.writeValueWithoutResponse) await tiltChar.writeValueWithoutResponse(bytes);
    else await tiltChar.writeValue(bytes);
    lastSentText = text;
    ui.sentCount.textContent = ++sent;
  } catch (e) {
    log(`送信エラー: ${e.message}`);
  } finally {
    writing = false;
  }
}

// ---------- 傾きセンサー ----------
ui.btnSensor.addEventListener("click", async () => {
  try {
    // iOS 13 以降はユーザー操作の中で許可を求める必要がある
    if (typeof DeviceOrientationEvent?.requestPermission === "function") {
      const res = await DeviceOrientationEvent.requestPermission();
      if (res !== "granted") throw new Error("モーションセンサーの使用が許可されませんでした");
    }
    window.addEventListener("deviceorientation", (e) => {
      lastRaw = { beta: e.beta ?? 0, gamma: e.gamma ?? 0 };
    });
    ui.sensorState.textContent = "動作中";
    ui.btnCalib.disabled = false;
    log("傾きセンサー開始");
  } catch (e) {
    log(`センサー開始失敗: ${e.message}`);
  }
});

ui.btnCalib.addEventListener("click", () => {
  offset = { pitch: lastRaw.beta, roll: lastRaw.gamma };
  log(`キャリブレーション: pitch=${offset.pitch.toFixed(1)} roll=${offset.roll.toFixed(1)}`);
});

// ---------- 定期送信ループ ----------
setInterval(() => {
  current = ui.manual.checked
    ? { pitch: Number(ui.manPitch.value), roll: Number(ui.manRoll.value) }
    : toTilt(lastRaw.beta, lastRaw.gamma, offset);

  ui.pitch.textContent = current.pitch;
  ui.roll.textContent = current.roll;
  const r = 106; // パッド半径 - 点の半径
  ui.dot.style.transform = `translate(${(current.roll / 90) * r}px, ${(current.pitch / 90) * r}px)`;

  sendTilt(current);
}, SEND_INTERVAL_MS);
