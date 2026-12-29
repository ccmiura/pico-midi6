# Pico MIDI 6 OUT v2
Raspberry Pi Pico（RP2040）/ Pico SDK 2.2.0 / TinyUSB 0.18.0 / USB-MIDI 1.0。USBバスパワーのDIN MIDI OUT専用試作機。v1.1.0候補はビルド・ホスト模擬試験済み。Windows 11でUSB列挙とWinMM名を確認しました。実際のDIN出力は未検証です。

## 配線
| OUT | GPIO | Pico物理ピン | HCT04入力 | HCT04出力 |
|---|---|---|---|---|
|1|GP0|1|1|2|
|2|GP1|2|3|4|
|3|GP2|4|5|6|
|4|GP3|5|9|8|
|5|GP4|6|11|10|
|6|GP5|7|13|12|

### OLED (追加)

SSD1306搭載の128×64 I2C OLEDは3.3V、GND、GP8/SDA、GP9/SCLに接続します。I2C0を100kHz、アドレス0x3Cで使用します。ピン・速度・アドレスは `oled.h` で変更できます。OLEDのVCC-GND間にはモジュール付近に100nFを配置してください。

GPIOの内部プルアップは弱いため、それだけでI2C通信が確実とは限りません。OLEDモジュールにSDA/SCLのプルアップ抵抗が実装されているか確認してください。未実装の場合は、配線容量とバス条件に合う外付けプルアップ抵抗を追加してください。400kHzで試す場合は、`OLED_I2C_BAUDRATE`を変更し、実機で波形と通信安定性を確認してください。

既存の基板資料にはOLEDモジュールの型番・消費電流がないため、3.3V駆動可否と電源余裕はモジュールの仕様書および実測で確認してください。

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
|2|1|0 / 1|0x02|GP1|0 / 1|
|3|2|0 / 1|0x03|GP2|0 / 2|
|4|3|0 / 1|0x04|GP3|0 / 3|
|5|4|0 / 1|0x05|GP4|1 / 0|
|6|5|0 / 1|0x06|GP5|1 / 1|

AudioControl IF 0とMIDIStreaming IF 1を1個のIADでまとめ、PCには6出力を持つ1台の機器として通知します。MIDIStreaming IF 1には独立した6本のBulk OUTがあり、各EPでCable Number 0だけを使用します。EP0は制御用です。ホスト向けのMIDI INはありません。PIOのSMは従来どおり各バンクの空き順に確保します。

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

### USB端子を移すとき

bcdDevice `0x0112` から、Picoのフラッシュ固有IDを16桁のUSBシリアル番号として通知します。同じPicoを別のUSB端子に接続したときの識別に使います。更新直後は新しい機器として認識される可能性があるので、DAWの割り当てを確認してください。Windows 11 Home 26H2で書き込み後にシリアル番号と6つの出力を確認しました。端子変更後の設定保持は未確認です。

### Windowsでの出力の見分け方

bcdDevice `0x0113` をWindows 11 Home 26H2に接続し、Windowsの設定変更や追加ツールのインストールなしで、32ビットWinMMから次の6つの異なる名前を取得しました。デバイスマネージャーでは1つのオーディオ機能として列挙されます。

| 出力（設計上） | WinMMの表示名 |
|---|---|
| OUT 1 | `Pico MIDI 6 OUT` |
| OUT 2 | `MIDIOUT2 (Pico MIDI 6 OUT)` |
| OUT 3 | `MIDIOUT3 (Pico MIDI 6 OUT)` |
| OUT 4 | `MIDIOUT4 (Pico MIDI 6 OUT)` |
| OUT 5 | `MIDIOUT5 (Pico MIDI 6 OUT)` |
| OUT 6 | `MIDIOUT6 (Pico MIDI 6 OUT)` |

最初の出力には番号の接頭辞が付きません。製品名中の「6」は総出力数です。TMIDI Playerを起動し直し、MIDI設定でポートA～Fに割り当てる出力を選び直してください。表示名や順番は環境に依存します。今回の確認対象はWinMMの列挙までで、アプリの画面とDIN実出力の対応は未確認です。

Windows PowerShellでWinMMの表示名を調べるには、リポジトリ直下から次のどちらかを実行します。MIDIデータは送信しません。6出力ともUSBの機能番号は `MI_00` です。この番号からDIN番号を判定することはできません。

```powershell
.\tools\list_midi_out.ps1 | Format-Table WinMM, PicoUSB, ANSI, Unicode -AutoSize
py -3 .\tools\list_midi_out.py
```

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

OLED描画は `oled.c` に分離しています。6ポートそれぞれの期限を管理し、PIO TX FIFOへの書き込み時に150ms延長します。画面変更ページだけをI2C送信し、1回の更新を最大8列データに分けます。I2Cは通常100kHzで、転送タイムアウトは2msです。稼働中はI2C成功で連続失敗数をリセットし、3回連続失敗した場合にだけOLEDを無効化します。
