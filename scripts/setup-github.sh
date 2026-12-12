#!/usr/bin/env bash
# GitHub のラベル・マイルストーン・Issue・Projects を一括作成する
#
# 事前準備（Mac のターミナルで 1 回だけ）:
#   brew install gh
#   gh auth login
#   gh auth refresh -s project        # Projects を操作する権限を追加
#
# 使い方（リポジトリのフォルダで）:
#   bash scripts/setup-github.sh                    # プロジェクトも新しく作る
#   PROJECT_NUM=1 bash scripts/setup-github.sh      # ブラウザで作ったプロジェクト #1 を使う
#
# 2 回実行すると Issue が重複するので注意。
set -euo pipefail

REPO=$(gh repo view --json nameWithOwner -q .nameWithOwner)
OWNER=${REPO%/*}
echo "対象リポジトリ: $REPO"

# ---------- ラベル ----------
label() { gh label create "$1" --color "$2" --description "$3" --force >/dev/null; }
label web      1d76db "スマホ画面（HTML/JS）"
label arduino  0e8a16 "車側プログラム"
label hardware fbca04 "部品・配線・組み立て"
label docs     c5def5 "README・仕様書・対話履歴"
label must     b60205 "最低ライン（傾きで走る・ぶつかると止まる）"
label extra    d4c5f9 "発展機能"

# ---------- マイルストーン（仕様書 最新版 10 章）----------
# 最終ゼミの日付が決まったら FINAL_DUE を書き換える（未確定なら空のまま）
FINAL_DUE="${FINAL_DUE:-}"   # 例: FINAL_DUE=2026-12-25 bash scripts/setup-github.sh
ms() { # title description due(YYYY-MM-DD or empty)
  local args=(-f title="$1" -f description="$2")
  [ -n "$3" ] && args+=(-f due_on="$3T23:59:59Z")
  gh api "repos/$REPO/milestones" "${args[@]}" >/dev/null 2>&1 || true
}
M1="① 12/8〜12/14 組み立て・接続確認"
M2="② 12/15〜12/21 操作画面・走行・衝突"
M3="③ 12/22〜最終ゼミ 発展・デモ準備"
ms "$M1" "部品の受け取りと車体の組み立て、モーターの動作確認、Bluefy と UNO R4 の BLE 接続確認、GitHub リポジトリと Projects の作成" 2026-12-14
ms "$M2" "操作画面、傾きでの走行、衝突検知と画面通知、超音波センサーでの接近表示" 2026-12-21
ms "$M3" "振動・走行ログなどの発展機能、走行テストと調整、デモ準備、README と対話履歴の整理" "$FINAL_DUE"

# ---------- Projects ----------
# すでにブラウザでプロジェクトを作った場合は、その番号を PROJECT_NUM に指定する。
#   プロジェクトの URL が https://github.com/users/<ID>/projects/1 なら 1
#   例: PROJECT_NUM=1 bash scripts/setup-github.sh
# 指定しなければ「スマホ傾き操作ラジコン」という名前で新しく作る。
if [ -z "${PROJECT_NUM:-}" ]; then
  PROJECT_NUM=$(gh project create --owner "$OWNER" --title "スマホ傾き操作ラジコン" --format json -q .number)
  echo "Project #$PROJECT_NUM を作成しました"
else
  echo "既存の Project #$PROJECT_NUM を使います"
fi
gh project link "$PROJECT_NUM" --owner "$OWNER" --repo "$REPO" >/dev/null 2>&1 || true

# ---------- Issue ----------
issue() { # title milestone labels body
  local url
  url=$(gh issue create --title "$1" --milestone "$2" --label "$3" --body "$4")
  gh project item-add "$PROJECT_NUM" --owner "$OWNER" --url "$url" >/dev/null
  echo "  + $1"
}

# --- ① 12/8〜12/14 ---
issue "仕様書（最新版）を発表し、docs/spec.md と揃える" "$M1" docs \
"- [ ] 初回ゼミで仕様を説明
- [ ] 仕様書と docs/spec.md の数値（不感帯・UUID・ピン）が一致しているか確認"

issue "部品を受け取り、足りない物を買う" "$M1" hardware \
"docs/hardware.md の部品表どおり。
- [ ] 二層式 2WD 車体キット
- [ ] L298N
- [ ] SS-5GL-FT ×2 ＋ 110 型リード線 ×4
- [ ] WAGO 221
- [ ] HC-SR04
- [ ] ジャンパーワイヤ、単3アルカリ ×4"

issue "Bluefy の動作確認（傾きセンサー＋BLE）【最優先】" "$M1" "web,arduino,must" \
"仕様書 9 章の最大リスク。docs/testing.md の Step1。
- [ ] arduino/01_ble_tilt_test を書き込む
- [ ] Bluefy で tilt-test.html を開き、シリアルモニタに pitch/roll が出る
- [ ] [rx/sec] の値を記録（約 20 のはず）"

issue "GitHub Pages を有効にする" "$M1" web \
"Settings → Pages → Source: GitHub Actions。公開 URL を README に書く。"

issue "車体を組み立てる" "$M1" hardware \
"- [ ] シャーシ・モーター・キャスター
- [ ] 下段: L298N と電池ボックス、上段: UNO R4・モバイルバッテリー・HC-SR04
- [ ] 写真を docs/ に追加"

issue "L298N の配線とモーター単体テスト" "$M1" "hardware,arduino,must" \
"docs/testing.md の Step2（arduino/02_motor_test）。
- [ ] ENA/ENB と 5V のジャンパーを外す、UNO 5V → L298N 5V、GND 共通
- [ ] 車輪を浮かせて左右・前後の向きを確認
- [ ] 回らなくなる PWM を調べて rc_car の MIN_PWM に反映"

issue "生成AIとの対話履歴を記録し始める" "$M1" docs \
"docs/ai-log.md に共有リンクを追記していく。"

# --- ② 12/15〜12/21 ---
issue "バンパーと超音波センサーの単体テスト" "$M2" "hardware,arduino" \
"docs/testing.md の Step3（arduino/03_sensor_test）。
- [ ] スイッチを 10 回押して 10 回検知
- [ ] 距離が正しく出る"

issue "rc_car を書き込み、操作画面から接続する" "$M2" "web,arduino,must" \
"- [ ] 「接続」1 回でセンサー許可と BLE 接続ができる
- [ ] 傾けるとモーターが回る（まず車輪を浮かせて）"

issue "傾きで走らせ、操作感を調整する" "$M2" "web,must" \
"- [ ] 前進・旋回・後退
- [ ] 不感帯・最大角・最高速度を実走で調整"

issue "衝突検知と画面通知" "$M2" "web,arduino,must" \
"- [ ] ぶつかると車が止まり、画面が赤く点滅し、回数が増える
- [ ] 10 回ぶつけて検知率を記録"

issue "超音波センサーでの接近表示" "$M2" "web,arduino" \
"20cm 未満で「前方 ○cm 注意！」と警告音。"

issue "安全装置の確認（切断・指令途絶・STOP）" "$M2" "arduino,must" \
"- [ ] Bluefy を閉じる → 0.5 秒以内に停止
- [ ] 遠ざかって切断 → 停止、「接続切れ」と再接続ボタン
- [ ] STOP ボタン → 停止"

# --- ③ 12/22〜最終ゼミ ---
issue "振動（Android で確認）" "$M3" "web,extra" \
"衝突で強く、接近で弱く振動。Android（Chrome）を借りて確認。iPhone は画面と音で代替。"

issue "走行ログのグラフと CSV" "$M3" "web,extra" \
"操作画面の「走行ログ」。ゼミで見せるグラフを用意。"

issue "遅延の測定" "$M3" "web,arduino,extra" \
"スロー撮影で、傾け始めから車輪が回るまでの時間を測る。"

issue "走行テストとデモのリハーサル（動画も撮る）" "$M3" must \
"本番と同じ場所・iPhone・Bluefy・電池で通しテスト。予備電池を用意。"

issue "README・配線図・対話履歴を仕上げる" "$M3" docs \
"- [ ] README に公開 URL・動画
- [ ] docs/ai-log.md の共有リンク整理"

echo "完了: https://github.com/$REPO/issues"
