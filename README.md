# AtomS3R Offline Voice

> `main` は顔・文字切替統合版です。旧単独ビルドは [顔版](https://github.com/afjk/atoms3r-offline-voice/tree/experiment/animated-face) と [文字版](https://github.com/afjk/atoms3r-offline-voice/tree/experiment/text-display) に保存しています。

M5Stack **AtomS3R AI Chatbot Kit (K147)** の完全オフライン日本語音声会話の実験実装です。AtomS3R + Atomic Voice Base (ES8311) の内蔵マイク・スピーカーを利用します。Wi-Fi・クラウドAPI・PCへの常時接続は不要です。

画面ボタンを短押しして離すと録音を開始し、発話終了を検出して認識・短い返答の生成・読み上げを行います。起動時は01 Soft companionの顔モードです。待機、聴取、思考、発話を表情で伝え、実際の音声に合わせて口が動きます。待機中の0.8秒長押しで、認識・返答テキストを段階表示するモードへ切り替えられます。

## 構成

| 役割 | 実装 |
|---|---|
| 音声認識 | chibi-ASR 6層 / 4bit（StackChan のESP32-S3向けかなCTC実装） |
| 返答生成 | StackChan 日本語対話モデル v5 約298万パラメータ、3bit相当に再量子化・zlib圧縮（推論時は8bitの演算形式に展開） |
| 音声合成 | Koyori-TTS Nano v2.0.0 |
| 発話終了 | libfvad / WebRTC VAD、可変長録音 |
| 画面 | 128×128 顔アニメーション／認識・返答の段階文字表示切替 |

ESP32-S3の8 MiBフラッシュ / 8 MiB PSRAM構成で動作します。モデルは端末内で実行し、通常動作では録音音声をファイル保存・送信しません。USBシリアルには認識・返答テキストと計測値が出力されます。

フラッシュ使用量（統合版ビルド、ブート等のメタデータとパーティションの余白は別）：

| 内容 | バイト |
|---|---:|
| アプリ（Koyori-TTSを含む） | 1,430,320 |
| chibi-ASR | 5,518,576 |
| 対話モデル（圧縮） | 1,256,196 |
| 合計 | 8,205,092（約7.83 MiB） |

## 操作
- 電源投入時は常に顔モード。
- 待機中、画面ボタンを短く押して離すと録音開始。
- 待機中、画面ボタンを約0.8秒長押しすると顔／文字が切り替わる。長押しの解除では録音を始めない。
- 文字モードでは認識確定時にYOUを表示し、AI返答は最初の音声再生キュー投入直前に表示する。
- 録音・推論・発話中の切替は受け付けない。待機してから操作する。
- 顔描画タスクがLCD転送を終了し停止したことを確認してから文字表示を行い、同時にLCDへ書き込まない。

ホスト上で操作判定を確認するには:
```sh
c++ -std=c++17 tests/button_gesture_test.cpp -o /tmp/atom-button-test
/tmp/atom-button-test
```
実機の統合回帰試験（起動直後、モデルとMACを確認済みの対象のみ。USB合成音声2回を再生）:
```sh
python3 tools/test_mode_toggle.py --port /dev/cu.usbmodem101 /path/to/ohayo-test.wav
```
USBからのボタン時系列注入は物理スイッチの実測とは異なります。

統合版の実機検証（2026-12-26）：起動時の顔モード、長押し時系列による顔→文字→顔の切替、両モードの合成音声入力からの読み上げを確認。文字モードでは認識表示→返答表示494ms、返答表示→最初の再生キュー2ms、顔の描画0回。顔モードではPCMの最初の有声音から口の描画完了まで25ms、最後の有声音から閉口まで51ms、画面タスク最大周期33ms、描画最大7.901ms。実機内部ログによる計測であり、外部カメラ・マイクでの同期計測ではありません。利用者から統合版の動作確認OKを受領。

## 実機検証（切替統合前の顔版・文字版）

同じUSB入力音声2件で認識→返答生成→音声再生を確認。短いテキスト4件の返答生成はモデル常駐後0.25〜0.55秒、音声入力から最初の再生キュー投入までは約1.8〜2.4秒（録音・発話終了判定と実際のスピーカー遅延は含まない）。マイク入力の終了判定と再生も確認したが、認識精度の包括評価は未実施。短い日本語会話に限る実験版で、誤認識・不自然な返答があります。旧版では会話履歴は保持していません。短期記憶版は下記のとおりです。

### 短期記憶（試験版）

RAMに直前の正常終了した1往復（利用者の認識テキスト、AIの返答）を保持します。明確な続きの質問や自己紹介の確認には直前のテキストを短いモデル入力に組み込みます。独立した質問には履歴を追加しません。発言自体を確認された場合は保存されたテキストを直接引用し、モデルによる捏造を避けます。曖昧な質問・内容の意味理解はモデル性能に依存し、広範な文脈理解は未検証です。96トークンのモデルコンテキストに対し、履歴入り入力は56トークンまでに制限し、超過・エラー時は従来の単発入力に戻します。音声や会話をFlashに保存せず、再起動で記憶を消去します。

2026-12-26、実機の無音USB入力により名前2種類、好み2種類、直前のAI発言の引用、無関係な質問への非混入、メモリ消去を確認。名前の確認はルールで回答せず、実際の対話モデルが「たろうだね」「はなだね。」と生成しました。名前確認のモデル処理は296–391ms。同じモデル・パーティションを使用し、新しいアプリは1,438,112B（従来比+7,792B）、8MiBフラッシュに収まります。実際のマイク音声・読み上げは今回未確認です。

\`python3 tools/test_recent_dialogue.py --port /dev/cu.usbmodem101\` で無音の実機試験ができます。

### 意味記憶と自発的な話題選択（試験版）

名前1件・興味6件を368バイトの構造体に記録し、既存のNVS領域の専用キーに保存します。他のNVSデータを消去しません。学習対象は認識した日本語かなの明示的な自己紹介、好き・嫌い・興味の表明です。質問・AI自身の発言をそのまま好みとして扱いません。繰り返しで重みを強め、訂正された話題を負にして候補から外し、名前の訂正も反映します。内容が無関係なら従来のモデル応答に戻ります。名前・好みの明示確認にはモデルに事実を自由生成させず、保存済みの値を用います。

物理ボタンからの会話が成功し、正の興味記憶がある場合、無操作25秒後に一回だけ、その話題を自分から切り出します（再発話まで最低60秒の間隔）。起動時や無音USB試験中は自発発話を予約しません。選択は重みと発話回数、直前の選択から決め、小型LLMで話題を含む発話を生成します。関連する語を生成できない場合はその話題について話を聞く短文を用います。自発発話は35/255の音量。記憶はデバイス内のみ、ネットワーク・音声の永続保存なし。USBの `SEM` で意味記憶を確認し、`CLM` で専用記憶を消去、`NXT` で無音の自発話題選択を試せます。`CLR` は従来どおり直前会話だけを消去。

2026-12-26 実機無音試験：起動時NVS空き683エントリ、名前と好みを学習、同一話題の重み増加、質問からの誤登録なし、選択した「ねこ」「いぬ」の両方でLLMが話題に沿う発話を生成。再起動後も名前・好み・発話回数を保持、嫌いへの訂正で候補除外、名前変更、短期記憶、記憶消去を確認。試験データは消去済み。実際の25秒タイマー発話・マイク・音響出力は今回未検証。モデルとパーティションを保持し、前処理コードをサイズ最適化したアプリ1,427,744Bで8MiBに収まることを確認。

### 表情と口パク
待機時には自然な瞬き・視線、聴取時には目を大きくして視線と青いドット、考え中は上を向く視線と黄色いドット、音声を再生するときには実際の音量に追従する口の形を表示します。画面に認識・返答内容のテキストは出しません。

口パクは音声合成の開始タイマーではなく、ESP-IDFのI2S TX DMA EOFコールバックが実際に送出完了したPCMを計測し、4サンプルに1つ間引いた二乗平均を別タスクで読み取る方式です。マイクRXチャンネルのコールバックは変更しません。I2S DMAのバッファを確保／書き換えず、短いクリティカルセクションで計測値だけを受け渡します。画面タスクは目標30fps、PSRAMの16bitスプライトでまとめて転送します。既存モデル、音声合成・認識、VAD、押して話す操作を維持。再生キューの末尾まで送出してから終了します。

実機検証（同じ合成音声入力1件）: 送出DMA442フレーム、有声音フレーム227、最初の有声音PCMから口の描画完了まで34ms、最後の有声音PCMから口の閉鎖まで60ms、画面タスク最大周期33ms、描画最大8.065ms。TTSは正常完了。USB合成音声投入から最初の再生キューまで1,871ms。これらはデバイス内部のDMA送出・描画完了ログの実測で、外部カメラやマイクによる物理画面／音響同期の実測ではありません。01デザインの実機動作は利用者による確認済みです。

回帰試験（対象AtomS3RのMACを確認してから、同じ合成音声「おはようございます」、16 kHz/16-bit mono PCM WAV、未同梱）:
```sh
pip install pyserial
python3 tools/test_face_timing.py --port /dev/cu.usbmodem101 /path/to/ohayo-test.wav
```
この試験は一度だけ音声再生します。統合版では上記の `tools/test_mode_toggle.py` を推奨します。旧文字表示版の単独試験は保存ブランチ `experiment/text-display` の `tools/test_display_timing.py` を使用してください。

## ビルド

ESP-IDF v5.5.5（ESP32-S3）、Python 3.12、NumPy、curl、unzip、patch が必要です。初回準備にはネット接続が必要で、モデルとKoyoriの依存物を取得します。モデル・元のファームウェアのバックアップ・録音・個人データはリポジトリに含めません。

```sh
python3 -m venv .venv
source .venv/bin/activate
pip install numpy==2.5.5
bash tools/prepare.sh
# ESP-IDF v5.5.5 の環境を有効化
source /path/to/esp-idf/export.sh
idf.py -C firmware -B "$PWD/firmware/build-face" build
python3 tools/check_flash.py --build-dir firmware/build-face
```

モデルのダウンロードと変換後のSHA-256を検証し、想定と異なる場合は停止します。変換器は元の6層4bit版、対話モデルはv0.8.1のW8を語彙・構造を変えずに行単位で再量子化しています。

## 実機への書き込み

**K147の8 MiB Flash + 8 MiB PSRAMのAtomS3R専用です。** 他機種やStackChan K151にはこのレイアウトで書き込まないでください。書き込み前に必ず対象機器のMACとフラッシュ容量を確認し、元のフラッシュ全体を別の場所にバックアップしてください。設定・個人情報が含まれる可能性があるためバックアップは公開しないでください。

```sh
# macOSの例: 実際のポートに置き換える
PORT=/dev/cu.usbmodem101
python -m esptool --chip esp32s3 --port "$PORT" flash_id
BACKUP="$HOME/atoms3r-private-backup-$(date +%Y%m%d-%H%M%S).bin"
test ! -e "$BACKUP"
python -m esptool --chip esp32s3 --port "$PORT" read_flash 0x0 0x800000 "$BACKUP"
wc -c "$BACKUP"
# 8,388,608バイトであることを確認してから:
python3 tools/check_flash.py --build-dir firmware/build-face
python -m esptool --chip esp32s3 --port "$PORT" -b 460800 write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 8MB \
  0x0 firmware/build-face/bootloader/bootloader.bin \
  0x8000 firmware/build-face/partition_table/partition-table.bin \
  0x10000 firmware/build-face/atom_chibi_talk.bin \
  0x170000 models/chibi6.bin \
  0x6b4000 models/model-q3.zlib
```

起動後、待機の笑顔になったら、画面を短押しして離し、日本語で話してください。0.8秒長押しで文字表示と切替できます。使用中はUSB給電または適切な外部電源が必要です。

## 出典とライセンス

元の実装を参考に、8 MiBのAtomS3R向けの構成、マイク・スピーカー・表示・ロード処理を変更しました。

- [StackChan Offline Talk / ikai (@ochisamu)](https://github.com/ochisamu/stackchan-offline-talk/tree/c91519d0edd33148662ea730d70fae8a38aa8e25)（元コードMIT、対話モデルCC BY-SA 4.0）
- [chibi-ASR / simulacra-inc](https://huggingface.co/simulacra-inc/chibi-asr/tree/bee9f64dd4298ae1edae0ddcab22ff058512387f) および [Chibi-ASR_for_M5CoreP4X / nnn112358](https://github.com/nnn112358/Chibi-ASR_for_M5CoreP4X)（Apache-2.0）。StackChanの6層移植を利用。
- [Koyori-TTS Nano / yossy79](https://github.com/yossy79/Koyori-TTS-Nano/tree/ae6da0502c52b38479ec8a2324d95fcfffc4cb04)（コードApache-2.0、モデル・音声は別規約）。音響モデルは変更せず、ESP-IDF用にFFT・メモリ配置を変更。音声: Koyori-TTS（Koyori）。
- [libfvad](https://github.com/dpirch/libfvad/tree/v1.0)（BSD 3-Clause、PATENTS）。
- M5GFX収録のefont（Electronic Font Open Laboratory、BSD系）。日本語かな等403文字に抽出し、元のCOPYRIGHTを同梱。

このリポジトリの新規独自コードはMIT。上流由来のコード・生成物は元のライセンスを維持します。対話モデルの再量子化派生版はCC BY-SA 4.0。FLEURS由来の表の条件、Koyoriのモデル利用・生成音声条件は [licenses/](licenses/) および各依存元を参照してください。モデル・ファームウェアを再配布する場合には、それぞれの規約と著作権表記を同梱してください。

参考にしたポスト: https://x.com/ochisamu/status/2135672511333572876
