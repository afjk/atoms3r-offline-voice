# AtomS3R Offline Voice

> このブランチは文字表示版です。表情・口パク版（01 Soft companion）は [experiment/animated-face](https://github.com/afjk/atoms3r-offline-voice/tree/experiment/animated-face) を使用してください。現時点では別ビルドで、実機上での切り替えには対応していません。

M5Stack **AtomS3R AI Chatbot Kit (K147)** の完全オフライン日本語音声会話の実験実装です。AtomS3R + Atomic Voice Base (ES8311) の内蔵マイク・スピーカーを利用します。Wi-Fi・クラウドAPI・PCへの常時接続は不要です。

画面を押して話すと、発話終了を検出して認識・短い返答の生成・読み上げを行い、画面に **YOU**（認識）と **AI**（返信）を表示します。長い文字列はページを切り替えて表示します。

## 構成

| 役割 | 実装 |
|---|---|
| 音声認識 | chibi-ASR 6層 / 4bit（StackChan のESP32-S3向けかなCTC実装） |
| 返答生成 | StackChan 日本語対話モデル v5 約298万パラメータ、3bit相当に再量子化・zlib圧縮（推論時は8bitの演算形式に展開） |
| 音声合成 | Koyori-TTS Nano v2.0.0 |
| 発話終了 | libfvad / WebRTC VAD、可変長録音 |
| 画面 | 12px efont 日本語サブセット |

ESP32-S3の8 MiBフラッシュ / 8 MiB PSRAM構成で動作します。モデルは端末内で実行し、通常動作では録音音声をファイル保存・送信しません。USBシリアルには認識・返答テキストと計測値が出力されます。

フラッシュ使用量（2026-12-26の実機ビルド、ブート等のメタデータとパーティションの余白は別）：

| 内容 | バイト |
|---|---:|
| アプリ（Koyori-TTSを含む） | 1,416,064 |
| chibi-ASR | 5,518,576 |
| 対話モデル（圧縮） | 1,256,196 |
| 合計 | 8,190,836（約7.81 MiB） |

## 実機検証

同じUSB入力音声2件で認識→返答生成→音声再生を確認。短いテキスト4件の返答生成はモデル常駐後0.25〜0.55秒、音声入力から最初の再生キュー投入までは約1.8〜2.4秒（録音・発話終了判定と実際のスピーカー遅延は含まない）。マイク入力の終了判定と再生も確認したが、認識精度の包括評価は未実施。短い日本語会話に限る実験版で、誤認識・不自然な返答があり、会話履歴は保持していません。

画面は段階ごとに更新します。音声認識の確定直後にYOU欄だけを表示し、返答生成・音声合成の準備中はAI欄を空のままにします。最初の再生キュー投入直前にAI欄を表示します。実機で合成音声を使い、認識表示から返答表示まで495 ms、返答表示から再生キュー投入まで1 ms未満（ミリ秒刻みのログで同時刻）を確認しました。LCD転送完了と再生キュー投入のログによる計測で、物理画面・スピーカー出力時刻の目視／録音評価ではありません。

段階表示の回帰試験: 対象機器を確認した上で、同じ合成音声（「おはようございます」、16 kHz/16-bit mono WAV、未同梱）を使って次を実行します。

```sh
pip install pyserial
python3 tools/test_display_timing.py --port /dev/cu.usbmodem101 /path/to/ohayo-test.wav
```

この試験は1回だけ音声再生を行います。

## ビルド

ESP-IDF v5.5.5（ESP32-S3）、Python 3.12、NumPy、curl、unzip、patch が必要です。初回準備にはネット接続が必要で、モデルとKoyoriの依存物を取得します。モデル・元のファームウェアのバックアップ・録音・個人データはリポジトリに含めません。

```sh
python3 -m venv .venv
source .venv/bin/activate
pip install numpy==2.5.5
bash tools/prepare.sh
# ESP-IDF v5.5.5 の環境を有効化
source /path/to/esp-idf/export.sh
idf.py -C firmware build
python3 tools/check_flash.py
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
python3 tools/check_flash.py
python -m esptool --chip esp32s3 --port "$PORT" -b 460800 write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 8MB \
  0x0 firmware/build/bootloader/bootloader.bin \
  0x8000 firmware/build/partition_table/partition-table.bin \
  0x10000 firmware/build/atom_chibi_talk.bin \
  0x170000 models/chibi6.bin \
  0x6b4000 models/model-q3.zlib
```

起動後、画面が「Press to talk」になったら、画面を押して日本語で話してください。使用中はUSB給電または適切な外部電源が必要です。

## 出典とライセンス

元の実装を参考に、8 MiBのAtomS3R向けの構成、マイク・スピーカー・表示・ロード処理を変更しました。

- [StackChan Offline Talk / ikai (@ochisamu)](https://github.com/ochisamu/stackchan-offline-talk/tree/c91519d0edd33148662ea730d70fae8a38aa8e25)（元コードMIT、対話モデルCC BY-SA 4.0）
- [chibi-ASR / simulacra-inc](https://huggingface.co/simulacra-inc/chibi-asr/tree/bee9f64dd4298ae1edae0ddcab22ff058512387f) および [Chibi-ASR_for_M5CoreP4X / nnn112358](https://github.com/nnn112358/Chibi-ASR_for_M5CoreP4X)（Apache-2.0）。StackChanの6層移植を利用。
- [Koyori-TTS Nano / yossy79](https://github.com/yossy79/Koyori-TTS-Nano/tree/ae6da0502c52b38479ec8a2324d95fcfffc4cb04)（コードApache-2.0、モデル・音声は別規約）。音響モデルは変更せず、ESP-IDF用にFFT・メモリ配置を変更。音声: Koyori-TTS（Koyori）。
- [libfvad](https://github.com/dpirch/libfvad/tree/v1.0)（BSD 3-Clause、PATENTS）。
- M5GFX収録のefont（Electronic Font Open Laboratory、BSD系）。日本語かな等403文字に抽出し、元のCOPYRIGHTを同梱。

このリポジトリの新規独自コードはMIT。上流由来のコード・生成物は元のライセンスを維持します。対話モデルの再量子化派生版はCC BY-SA 4.0。FLEURS由来の表の条件、Koyoriのモデル利用・生成音声条件は [licenses/](licenses/) および各依存元を参照してください。モデル・ファームウェアを再配布する場合には、それぞれの規約と著作権表記を同梱してください。

参考にしたポスト: https://x.com/ochisamu/status/2135672511333572876
