# GitHub での進め方

## 全体の流れ

```
Issue を作る ─> Projects で「Todo」から「In Progress」へ ─> ブランチで作業
     ─> Pull Request ─> CI（自動テスト）が通る ─> マージ ─> Issue が閉じて「Done」へ
                                                 └─> GitHub Pages が自動で更新される
```

## 1. リポジトリを作る（最初に 1 回だけ）

GitHub で **Public** の空のリポジトリ（例: `tilt-car`）を作ります。課題でソースコードを公開するため、Public にします。そのあと、Mac のターミナルで次を実行します。

```bash
cd tilt-ble-controller            # このフォルダ
git init -b main
git add .
git commit -m "初期構成: 操作画面・車プログラム・テスト手順"
git remote add origin https://github.com/<ユーザー名>/tilt-car.git
git push -u origin main
```

## 2. 初期設定（最初に 1 回だけ）

1. **GitHub Pages**：Settings → Pages → Source を **GitHub Actions** にします。数分後に `https://<ユーザー名>.github.io/tilt-car/` で操作画面が開けます。
2. **Issue・マイルストーン・Projects の一括作成**：次を実行します。

   ```bash
   brew install gh
   gh auth login
   gh auth refresh -s project
   FINAL_DUE=2026-12-XX bash scripts/setup-github.sh   # 最終ゼミの日付。未定なら FINAL_DUE= を省く
   ```

   仕様書（最新版）のスケジュールに合わせて、マイルストーン 3 つ（12/14、12/21、最終ゼミ）と Issue 18 個を作り、Project「スマホ傾き操作ラジコン」に登録します。
3. **Projects のビュー**：作成された Project を開き、次の 2 つのビューを用意します。
   - **Board**：Status 列（Todo / In Progress / Done）
   - **Roadmap**：マイルストーンごとに並べ、ゼミの日付を書き込む
4. **マイルストーンの期限**：①は 12/14、②は 12/21 に設定済みです。③は最終ゼミの日付が決まったら、Issues → Milestones で設定します。

## 3. 毎回の作業

```bash
git switch main && git pull
git switch -c feature/7-motor-test      # 「Issue 番号-内容」の名前でブランチを作る
# … 作業・実機テスト …
npm test
git add -A
git commit -m "モーター単体テストを追加 (#7)"
git push -u origin feature/7-motor-test
```

1. GitHub で Pull Request を作り、本文に `Closes #7` と書きます。マージすると Issue が自動で閉じます。
2. CI（Web テスト、C++ テスト、UNO R4 向けコンパイル）が緑になることを確認します。
3. 実機で確認した結果を Pull Request に書いてからマージします。

1 人で開発する場合は、main に直接 push しても構いません。ただし Pull Request を使うと、「何をいつ変えたか」がゼミで説明しやすくなります。

## 4. ゼミでの見せ方

- **初回ゼミ**：仕様書と、Projects の Roadmap（どの週に何をするか）を見せます。
- **最終ゼミ**：Projects の Board ですべて Done になっていること、README、操作画面の URL、デモ、対話履歴を見せます。

## 5. 守ること

- UUID や通信形式を変えるときは、`web/protocol.js`、`arduino/rc_car/rc_car.ino`、`docs/spec.md` を同じコミットで直します。
- 動いた版にはタグを付けておきます（`git tag v1.0 && git push origin v1.0`）。デモ前日に壊しても、その版に戻せます。
