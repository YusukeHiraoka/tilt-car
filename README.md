# スマホ傾き操作ラジコン（Tilt Car）

スマホを傾けるだけで走るラジコンカーです。スマホのブラウザ（iPhone は **Bluefy**）が「リモコン」、**Arduino UNO R4 WiFi** を載せた車が「本体」で、Bluetooth LE で直接つながります。前方の障害物に 40cm より近づくと、スマホがピッピッと鳴って知らせます（近いほど速く鳴り、15cm 未満は「危険」として音と表示が強くなる。Android では振動も）。近づきすぎると**自動ブレーキ**で前進が止まります（速く走っているほど遠くで止める）。車の基板の LED マトリクスには、進む向きの矢印や笑顔が表示されます。

> ゼミ課題「Web × Arduino システム開発」の制作物です。仕様は [docs/spec.md](docs/spec.md) を見てください。

```
 GitHub Pages ──HTTPS──> iPhone (Bluefy)                         UNO R4 WiFi 搭載の車
                          傾きセンサー ─┐                         ┌─> L298N ─> 左右モーター
                          操作画面     ─┼── Bluetooth LE ─────────┤
                          画面・振動・音 <┘  drive 2バイト (20回/秒) → └─< 超音波センサー HC-SR04
                                            ← event 3バイト (距離の通知)
```

## フォルダ構成

| パス | 内容 |
|---|---|
| `web/index.html`, `car.js` | **ラジコン操作画面**（Bluefy で開く） |
| `web/tilt-test.html` | Step1 の傾き送信テスト画面 |
| `web/protocol.js` | UUID・通信形式・傾き→速度の計算（Arduino と共通の取り決め） |
| `arduino/01_ble_tilt_test/` | Step1：BLE 受信テスト（モーター不要） |
| `arduino/02_motor_test/` | Step2：L298N とモーターの単体テスト（BLE 不要） |
| `arduino/03_sensor_test/` | Step3：超音波センサーの単体テスト |
| `arduino/rc_car/` | **本番の車プログラム**（`drive_logic.h` は PC でもテストできる計算部分） |
| `test/` | 自動テスト（`npm test`） |
| `scripts/setup-github.sh` | Issue・マイルストーン・Projects を一括作成 |
| `docs/` | 仕様・配線・テスト手順・GitHub の進め方・AI 対話履歴 |

## はじめかた

1. 部品をそろえて配線する → [docs/hardware.md](docs/hardware.md)
2. 段階ごとに動作確認する（Step1 → 2 → 3 → 本番）→ [docs/testing.md](docs/testing.md)
3. GitHub での進め方 → [docs/github-workflow.md](docs/github-workflow.md)

操作画面の公開 URL：`https://<ユーザー名>.github.io/<リポジトリ名>/`（GitHub Pages を有効にした後）

### 操作のしかた

1. Bluefy（Android は Chrome）で操作画面を開き、**接続** を押す。
2. センサーの使用を「許可」し、一覧から `TiltCar` を選ぶ。
3. 持ちやすい角度で **今の姿勢を 0 にする** を押す。
4. 画面の上側を向こうへ倒すと前進、手前に倒すと後退、左右に倒すと曲がる。
5. 赤い **STOP** ボタンで、いつでも止められる。接続が切れたら、**再接続** ボタンを押す。

## 使用技術

- 車：Arduino UNO R4 WiFi、C++（Arduino IDE）、ArduinoBLE ライブラリ
- 画面：HTML / CSS / JavaScript（Web Bluetooth API、DeviceOrientation API、Vibration API、Web Audio API）
- 配信：GitHub Pages（HTTPS）
- 管理：GitHub Issues / Projects / Actions（自動テスト）

## 生成 AI の利用

開発には生成 AI（Claude）を使いました。対話履歴は [docs/ai-log.md](docs/ai-log.md) にまとめています。
