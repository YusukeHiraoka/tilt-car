// スマホ傾き操作ラジコン — 操作画面（仕様書 最新版 5 章・6 章）
import {
  SERVICE_UUID, CAR_NAME, DRIVE_UUID, EVENT_UUID, CONFIG_UUID, encodeConfig, gateForward, brakeDistanceCm,
  tiltToDrive, mix, encodeDrive, decodeEvent, beepIntervalMs, warnLevel, DRIVE,
} from "./protocol.js";

const SEND_INTERVAL_MS = 50;   // 20 回/秒。車は 0.5 秒届かないと止まるので、変化がなくても送り続ける
const LOG_WINDOW_MS = 30000;
const canVibrate = typeof navigator.vibrate === "function"; // Android Chrome は true、iPhone は false

const $ = (id) => document.getElementById(id);
const ui = Object.fromEntries([
  "support", "conn", "btnConnect", "btnCalib", "btnDisconnect", "btnReconnect", "btnStop",
  "lostBanner", "nearBanner", "nearCm", "nearMsg", "autoBrake", "brakeState", "brakeCm", "btnSound", "sndState",
  "dot", "barL", "barR", "valL", "valR", "speed", "steer", "dist",
  "maxSpeed", "maxVal", "chart", "log", "btnCsv",
].map((id) => [id, $(id)]));

// ---------------- 状態 ----------------
let device = null, driveChar = null;
let writing = false;
let raw = { beta: 0, gamma: 0 };
let offset = { beta: 0, gamma: 0 };
let sensorOn = false;
let stopped = false;
let distance = null;     // cm。null = 不明
let configChar = null;   // 自動ブレーキの ON/OFF を送る口（古い車プログラムには無い）
let brakeOn = false;     // 車から「自動ブレーキ作動中」と通知されている
ui.autoBrake.checked = localStorage.getItem("autoBrake") !== "0";
let audio = null;
let current = { speed: 0, steer: 0 };
const logRows = [];      // {t, speed, steer, dist, event}

// ---------------- 対応チェック ----------------
if (!navigator.bluetooth) {
  setSupport("Web Bluetooth 非対応のブラウザです。iPhone は Bluefy、Android は Chrome で開いてください。");
  ui.btnConnect.disabled = true;
} else if (!window.isSecureContext) {
  setSupport("HTTPS で開いてください（GitHub Pages なら OK）。");
}
function setSupport(msg) {
  ui.support.textContent = msg;
  ui.support.classList.add("error");
}

function log(msg) {
  const t = new Date().toLocaleTimeString();
  ui.log.textContent = `[${t}] ${msg}\n` + ui.log.textContent.slice(0, 3000);
}

function setConn(text, cls) {
  ui.conn.textContent = text;
  ui.conn.className = `badge ${cls}`;
}

// ---------------- 接続ボタン（仕様書 5-3: BLE 接続とセンサー許可をまとめて行う）----------------
// iPhone では、センサー許可・音の再生開始・Bluetooth の機器選択は、どれも「ボタンを押した直後」にしか行えない。
// 1 回のタップで全部を試し、途中で拒まれた場合は「もう一度押して」と案内する（2 回目はセンサー許可を飛ばす）。
ui.btnConnect.addEventListener("click", async () => {
  // 1) 音（効果音用）。await の前に準備するのがポイント
  unlockAudio();

  // 2) 傾きセンサーの許可（初回だけ）
  if (!sensorOn) {
    try {
      if (typeof DeviceOrientationEvent?.requestPermission === "function") {
        const res = await DeviceOrientationEvent.requestPermission();
        if (res !== "granted") throw new Error("モーションセンサーが許可されませんでした");
      }
      window.addEventListener("deviceorientation", (e) => {
        raw = { beta: e.beta ?? 0, gamma: e.gamma ?? 0 };
      });
      sensorOn = true;
      ui.btnCalib.disabled = false;
      log("傾きセンサー: 有効");
    } catch (e) {
      log(`センサー許可エラー: ${e.message}`);
      return;
    }
  }

  // 3) Bluetooth: 機器を選ぶ → つなぐ
  try {
    setConn("接続中…", "wait");
    device = await navigator.bluetooth.requestDevice({
      filters: [{ namePrefix: CAR_NAME }],
      optionalServices: [SERVICE_UUID],
    });
    device.addEventListener("gattserverdisconnected", onDisconnected);
    await connectGatt();
  } catch (e) {
    setConn("未接続", "off");
    if (e.name === "NotFoundError") log("機器の選択がキャンセルされました");
    else log(`接続失敗: ${e.message}（もう一度「接続」を押してください）`);
  }
});

// 選んだ機器（device）につなぎ、データ口を準備する。再接続でも使う
async function connectGatt() {
  const server = await device.gatt.connect();
  const service = await server.getPrimaryService(SERVICE_UUID);
  driveChar = await service.getCharacteristic(DRIVE_UUID);
  const eventChar = await service.getCharacteristic(EVENT_UUID);
  eventChar.removeEventListener("characteristicvaluechanged", onEvent);
  eventChar.addEventListener("characteristicvaluechanged", onEvent);
  await eventChar.startNotifications();
  try {
    configChar = await service.getCharacteristic(CONFIG_UUID);
    await sendConfig();
  } catch {
    configChar = null;   // 古い車プログラム（自動ブレーキなし）
    log("この車プログラムは自動ブレーキに対応していません（rc_car を書き込み直してください）");
  }
  ui.autoBrake.disabled = !configChar;

  setConn("接続中", "on");
  ui.lostBanner.hidden = true;
  ui.btnDisconnect.disabled = false;
  ui.btnConnect.textContent = "別の車に接続";
  document.body.classList.remove("lost");
  addLog("connect");
  log(`接続: ${device.name}`);
  tone(880, 0.08);
}

ui.btnReconnect.addEventListener("click", async () => {
  if (!device) return;
  try {
    setConn("再接続中…", "wait");
    await connectGatt();
  } catch (e) {
    setConn("接続切れ", "lost");
    log(`再接続失敗: ${e.message}（車の電源と距離を確認）`);
  }
});

ui.btnDisconnect.addEventListener("click", () => device?.gatt?.connected && device.gatt.disconnect());

function onDisconnected() {
  driveChar = null;
  configChar = null;
  distance = null;
  setBrakeOn(false);
  setConn("接続切れ", "lost");
  document.body.classList.add("lost");
  ui.lostBanner.hidden = false;
  ui.nearBanner.hidden = true;
  ui.btnDisconnect.disabled = true;
  ui.dist.textContent = "--";
  addLog("disconnect");
  log("接続が切れました（車は自動で停止します）");
}

ui.btnCalib.addEventListener("click", () => {
  offset = { ...raw };
  log(`基準姿勢: beta=${offset.beta.toFixed(1)} gamma=${offset.gamma.toFixed(1)}`);
});

// ---------------- 車からの通知（event）----------------
function onEvent(e) {
  const ev = decodeEvent(e.target.value);
  if (!ev) return;
  if (ev.type === "distance") onDistance(ev.cm);   // 種類 1（衝突）はバンパー廃止により来ない
  else if (ev.type === "brake") onBrake(ev.on);
}

function onDistance(cm) {
  distance = cm;
  ui.dist.textContent = cm == null ? "--" : cm;
  const level = warnLevel(cm);
  // 速く走っていると 40cm より遠くで自動ブレーキがかかることがある。そのときも表示する
  ui.nearBanner.hidden = !level && !brakeOn;
  ui.nearBanner.classList.toggle("danger", level === "danger" || brakeOn);
  if (level || brakeOn) {
    ui.nearCm.textContent = cm ?? "--";
    ui.nearMsg.textContent = brakeOn ? "⛔ 自動ブレーキ" : level === "danger" ? "⚠ 危険！" : "注意！";
  }
}

// ---------------- 自動ブレーキ ----------------
async function sendConfig() {
  if (!configChar) return;
  await configChar.writeValue(encodeConfig({ autoBrake: ui.autoBrake.checked }));
}

ui.autoBrake.addEventListener("change", async () => {
  localStorage.setItem("autoBrake", ui.autoBrake.checked ? "1" : "0");
  try {
    await sendConfig();
    log(`自動ブレーキ: ${ui.autoBrake.checked ? "ON" : "OFF"}`);
  } catch (e) {
    log(`自動ブレーキの設定を送れませんでした: ${e.message}`);
  }
  if (!ui.autoBrake.checked) setBrakeOn(false);
});

function onBrake(on) {
  setBrakeOn(on);
  addLog(on ? "brake" : "brake-off");
  log(on ? "自動ブレーキ作動（前進を止めました。後退・旋回はできます）" : "自動ブレーキ解除");
  if (on) {
    tone(600, 0.12, "square", 0, 0.35);
    tone(450, 0.2, "square", 0.13, 0.35);
    if (canVibrate) navigator.vibrate([200, 80, 200]);
  }
}

function setBrakeOn(on) {
  brakeOn = on;
  ui.brakeState.hidden = !on;
  onDistance(distance);   // 黄色・赤の表示の文言を更新
}

// ---------------- 効果音 ----------------
// iPhone では、音の準備（AudioContext の開始）は画面に触れた直後にしかできない。
// 接続ボタンだけでなく、画面のどこかに触れるたびに、止まっていれば再開する。
function unlockAudio() {
  try {
    // iOS 16.4 以降: 「再生」扱いにすると、消音スイッチがオンでも鳴る（対応していない環境では何もしない）
    if (navigator.audioSession) navigator.audioSession.type = "playback";
    audio ??= new (window.AudioContext || window.webkitAudioContext)();
    if (audio.state !== "running") {
      audio.resume();
      // 無音を一瞬鳴らす（古い iOS で音を出せる状態にする定番の方法）
      const buf = audio.createBuffer(1, 1, 22050);
      const src = audio.createBufferSource();
      src.buffer = buf;
      src.connect(audio.destination);
      src.start(0);
    }
  } catch { /* 音なしでも動作は続ける */ }
  setTimeout(showSoundState, 300);
}
function showSoundState() {
  const on = audio?.state === "running";
  ui.sndState.textContent = on ? "ON" : "OFF（画面に触れてください）";
  ui.sndState.classList.toggle("off", !on);
}
document.addEventListener("pointerdown", () => { if (audio?.state !== "running") unlockAudio(); });
document.addEventListener("visibilitychange", () => { if (!document.hidden) setTimeout(showSoundState, 300); });

ui.btnSound.addEventListener("click", () => {
  unlockAudio();
  // 注意 → 危険 → 連続 の順に鳴らして、警告音の聞こえ方を確かめる
  [0, 600, 1200].forEach((ms) => setTimeout(() => alarm("caution"), ms));
  [1700, 1950, 2200, 2450].forEach((ms) => setTimeout(() => alarm("danger"), ms));
  for (let ms = 2800; ms < 3600; ms += 60) setTimeout(() => alarm("danger"), ms);
  setTimeout(() => {
    if (audio?.state !== "running") {
      setNote("音を出せませんでした。iPhone の消音スイッチをオフにして、音量を上げてから、もう一度押してください。");
    } else {
      setNote("ピッピッと聞こえれば OK。聞こえない場合は、消音スイッチ（マナーモード）をオフにして音量を上げてください。");
    }
  }, 400);
});
function setNote(msg) {
  ui.support.textContent = msg;
  ui.support.classList.remove("error");
}

function tone(freq, sec, type = "square", at = 0, vol = 0.3) {
  if (!audio || audio.state !== "running") return;
  const t0 = audio.currentTime + at;
  const o = audio.createOscillator();
  const g = audio.createGain();
  o.frequency.value = freq;
  o.type = type;
  g.gain.setValueAtTime(vol, t0);
  g.gain.setValueAtTime(vol, t0 + sec * 0.7);          // 最後だけ素早く消す（プツッという音を防ぐ）
  g.gain.exponentialRampToValueAtTime(0.001, t0 + sec);
  o.connect(g).connect(audio.destination);
  o.start(t0);
  o.stop(t0 + sec);
}

// 警告音。注意 = 「ピッ」（中くらいの高さ）、危険 = 「ピピッ」（高い 2 音・鋭い音色）
function alarm(level) {
  if (level === "danger") {
    tone(2000, 0.045, "sawtooth", 0, 0.35);
    tone(1500, 0.045, "sawtooth", 0.05, 0.35);
  } else {
    tone(1050, 0.09, "square", 0, 0.3);
  }
}

// 接近警告: 40cm 未満で警告音と振動を繰り返す。近いほど間隔が短く、15cm 未満は音も表示も強くなる
(function nearLoop() {
  const iv = driveChar ? beepIntervalMs(distance) : null;
  if (iv) {
    const level = warnLevel(distance);
    alarm(level);
    if (canVibrate) navigator.vibrate(level === "danger" ? 60 : 30);   // 振動（対応端末のみ）
    // 音に合わせて黄色の表示も点滅させる（音が出ない環境でも、間隔の変化が目で分かる）
    ui.nearBanner.classList.remove("pulse");
    void ui.nearBanner.offsetWidth;
    ui.nearBanner.classList.add("pulse");
  }
  setTimeout(nearLoop, iv ?? 150);
})();

// ---------------- STOP ----------------
ui.btnStop.addEventListener("click", () => {
  stopped = !stopped;
  ui.btnStop.textContent = stopped ? "再開" : "STOP";
  ui.btnStop.classList.toggle("resume", stopped);
  addLog(stopped ? "stop" : "resume");
  log(stopped ? "STOP" : "再開");
});

ui.maxSpeed.addEventListener("input", () => (ui.maxVal.textContent = ui.maxSpeed.value));

// ---------------- メインループ（50ms ごと）----------------
setInterval(() => {
  // 未接続・STOP 中・センサー未許可なら 0（メーターも 0 になり、実際の車の状態と一致する）
  current = (stopped || !sensorOn || !driveChar)
    ? { speed: 0, steer: 0 }
    : tiltToDrive(raw.beta, raw.gamma, offset, Number(ui.maxSpeed.value));
  render();
  send(current);
}, SEND_INTERVAL_MS);

async function send(cmd) {
  if (!driveChar || writing) return;   // 前の送信が終わるまで待つ（BLE の詰まり防止）
  writing = true;
  const bytes = encodeDrive(cmd);
  try {
    if (driveChar.writeValueWithoutResponse) await driveChar.writeValueWithoutResponse(bytes);
    else await driveChar.writeValue(bytes);
  } catch (e) {
    log(`送信エラー: ${e.message}`);
  } finally {
    writing = false;
  }
}

function render() {
  // 水準器: 中央の白い円（不感帯）の外に出ると動き出す
  const dx = Math.max(-1, Math.min(1, (raw.gamma - offset.gamma) / DRIVE.maxTiltDeg));
  const dy = Math.max(-1, Math.min(1, (raw.beta - offset.beta) / DRIVE.maxTiltDeg));
  ui.dot.style.transform = `translate(${dx * 64}px, ${dy * 64}px)`;

  // 自動ブレーキ中は、車と同じように前進を 0 にして表示する
  const sp = gateForward(current.speed, brakeOn);
  const w = mix(sp, current.steer);
  setBar(ui.barL, ui.valL, w.left);
  setBar(ui.barR, ui.valR, w.right);
  ui.speed.textContent = sp;
  ui.brakeCm.textContent = brakeDistanceCm(current.speed);
  ui.steer.textContent = current.steer;
}

function setBar(bar, label, v) {
  bar.style.width = `${Math.abs(v) / 2}%`;
  bar.style.left = v >= 0 ? "50%" : `${50 - Math.abs(v) / 2}%`;
  bar.classList.toggle("rev", v < 0);
  label.textContent = v;
}

// ---------------- 走行ログ（仕様書 5-4、発展）----------------
function addLog(event = "") {
  logRows.push({ t: Date.now(), speed: current.speed, steer: current.steer, dist: distance, event });
  if (logRows.length > 20000) logRows.splice(0, 5000);
}
setInterval(() => driveChar && addLog(), 200);
setInterval(drawChart, 250);

function drawChart() {
  const c = ui.chart, ctx = c.getContext("2d");
  const W = c.width, H = c.height, now = Date.now();
  ctx.clearRect(0, 0, W, H);
  ctx.strokeStyle = "#ccd"; ctx.lineWidth = 1;
  ctx.beginPath(); ctx.moveTo(0, H / 2); ctx.lineTo(W, H / 2); ctx.stroke();
  const rows = logRows.filter((r) => now - r.t <= LOG_WINDOW_MS);
  const x = (t) => W - ((now - t) / LOG_WINDOW_MS) * W;
  const line = (color, yOf) => {
    ctx.strokeStyle = color; ctx.lineWidth = 2; ctx.beginPath();
    let first = true;
    for (const r of rows) {
      const y = yOf(r);
      if (y == null) { first = true; continue; }
      if (first) ctx.moveTo(x(r.t), y); else ctx.lineTo(x(r.t), y);
      first = false;
    }
    ctx.stroke();
  };
  line("#2457d6", (r) => H / 2 - (r.speed / 100) * (H / 2 - 4));
  line("#f08c00", (r) => (r.dist == null ? null : H - (Math.min(r.dist, 100) / 100) * (H - 4)));
  // 接近警告の距離に点線（これより下＝警告音が鳴る）
  const yWarn = H - (DRIVE.approachCm / 100) * (H - 4);
  ctx.strokeStyle = "#f08c00"; ctx.lineWidth = 1; ctx.setLineDash([4, 4]);
  ctx.beginPath(); ctx.moveTo(0, yWarn); ctx.lineTo(W, yWarn); ctx.stroke();
  ctx.setLineDash([]);
  // 自動ブレーキが作動した時刻に赤い縦線
  ctx.strokeStyle = "#d00"; ctx.lineWidth = 2;
  for (const r of rows) {
    if (r.event !== "brake") continue;
    ctx.beginPath(); ctx.moveTo(x(r.t), 0); ctx.lineTo(x(r.t), H); ctx.stroke();
  }
}

ui.btnCsv.addEventListener("click", () => {
  const csv = "time,speed,steer,distance_cm,event\n" +
    logRows.map((r) => `${new Date(r.t).toISOString()},${r.speed},${r.steer},${r.dist ?? ""},${r.event}`).join("\n");
  const a = document.createElement("a");
  a.href = URL.createObjectURL(new Blob([csv], { type: "text/csv" }));
  a.download = `tiltcar-log-${Date.now()}.csv`;
  a.click();
  log(`CSV を保存（${logRows.length} 行）`);
});
