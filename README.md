# Pico MIDI 6 OUT v2
Raspberry Pi Pico（RP2040）/ Pico SDK 2.2.0 / TinyUSB 0.18.0 / USB-MIDI 1.0。USBバスパワーのDIN MIDI OUT専用試作機。v1.1.0候補はビルド・ホスト模擬試験済み。Windows 11と実機は未検証です。

## 配線
| OUT | GPIO | Pico物理ピン | HCT04入力 | HCT04出力 |
|---|---|---|---|---|
|1|GP0|1|1|2|
|2|GP1|2|3|4|
|3|GP2|4|5|6|
|4|GP3|5|9|8|
|5|GP4|6|11|10|
|6|GP5|7|13|12|

HCT04 pin14=USB VBUS 5V (Pico pin40), pin7=GND。0.1uFをIC電源直近に。各入力は10kΩでGNDへ。各出力→220Ω→DIN5、5V→220Ω→DIN4、DIN2→GND（送信側）。DIN番号は端子のデータシートを確認。USB以外の電源を併用しない前提。

## v1.0.0からの変更点

従来は1本のBulk OUTで6本の仮想ケーブルを受け、1系統が詰まると共有pendingの後ろにある全ポートのイベントが待たされました。今回、次の経路を6組用意しました。

```text
PC → Bulk OUT → TinyUSB MIDI RX FIFO → リング → PIO TX → GPIO → 74HCT04 → DIN OUT
       64 B            256 B          1,023 B    8語
```

| DIN OUT | TinyUSB番号 | AudioControl / MIDIStreaming IF | Bulk OUT | GPIO | PIO / SM |
|---|---|---|---|---|---|
|1|0|0 / 1|0x01|GP0|0 / 0|
|2|1|2 / 3|0x02|GP1|0 / 1|
|3|2|4 / 5|0x03|GP2|0 / 2|
|4|3|6 / 7|0x04|GP3|0 / 3|
|5|4|8 / 9|0x05|GP4|1 / 0|
|6|5|10 / 11|0x06|GP5|1 / 1|

各ペアをIADでまとめ、各EPでCable Number 0だけを使用します。EP0は制御用です。ホスト向けのMIDI INはありません。PIOのSMは従来どおり各バンクの空き順に確保します。

1周ごとに開始ポートを交代し、各ポートで最大8イベント受信、最大8バイト送信します。リングは従来の1,024枠（有効1,023バイト）です。空きが3バイト未満ならそのポートのイベントをFIFOに残します。FIFOの空きが64バイト未満になるとTinyUSBがそのEPの次の受信準備を保留し、ホストの再試行を待ちます。

### 対応メッセージ

Note On/Off、Control Change、Program Change、Pitch Bend、Polyphonic Key Pressure、Channel Pressure、System Common、Real-Time、SysEx（GS RESET、XG SYSTEM ON、GM SYSTEM ONを含む）に対応します。CIN 0～Fの有効長は順に `0 0 2 3 3 1 2 3 3 3 3 3 2 2 3 1`。CIN FではRunning Statusを含む生バイト列の順序を保ちます。ステータスやF7の補完、Clockの追い越し、パディングの出力は行いません。

## WSL Ubuntu ビルド
```sh
sudo apt update
sudo apt install -y python3 git cmake build-essential gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib
git clone --branch 2.2.0 --recurse-submodules https://github.com/raspberrypi/pico-sdk.git ~/pico-sdk
export PICO_SDK_PATH=$HOME/pico-sdk
cmake -S . -B build -DPICO_BOARD=pico
cmake --build build -j4
```
### 書き込みとWindows 11での使用

1. 音源を外し、BOOTSELを押しながらUSB接続します。WindowsのRPI-RP2へ `build/pico_midi6.uf2` をコピーし、自動再起動を待ちます。
2. デバイスマネージャーで標準ドライバーの認識状態を確認し、MIDIアプリを開き直して出力を6つ確認します。表示名・番号・順序は以前と変わる可能性があります。
3. 最初は1出力だけを計測器に接続し、各ポートの識別列とDINの対応を記録します。DAWの出力を再割り当てしてください。詳細は[Windows 11実機確認手順](USB_MIDI_TESTS.md#実機確認手順)を参照してください。

## 確認

ビルド後に次を実行します。USB機器への送信はありません。旧版比較にはv1.0.0のコミット履歴が必要です。

```sh
./tests/run.sh
python3 tests/compare_old.py
```

[試験結果・メモリ使用量・実機確認手順](USB_MIDI_TESTS.md)に判定範囲を記載しました。[旧版レビュー](USB_MIDI_REVIEW.md)の単一EPの記述はv1.0.0のものです。

### 既知の制約

- PIOは1ビット8クロック、31,250 bps、8N1。1出力は最大3,125バイト/秒で、64 KiBに最低約20.97秒かかります。同じ出力の後続Note OffやF8は待ちます。USBバス、CPU、ホストの送信処理は共有され、別ポートの遅延やジッターにも保証はありません。
- USBリセット・切断を検出したら未送信キューを破棄します。送信中の1バイトは完了し得ます。F7やNote Offが失われる可能性があるため、演奏中の抜き差しは避けてください。自動的な音源初期化は行いません。
- 正しい4バイト単位のイベントが前提です。予約CINと非ゼロのCable Numberは無視します。不正なUSB転送長やCINと内容の矛盾は修復しません。
- USB VID/PIDは試作用で製品配布には使用しないでください。GPIOは上表の試作割り当てを維持しています。

## v2 修正

pio_gpio_init() の後に gpio_set_outover() を実行する。単独テスト版v2と同じ順序。アイドル時GPIO Low、HCT04出力Highを実機で確認してください。
