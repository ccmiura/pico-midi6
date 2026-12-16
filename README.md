# Pico MIDI 6 OUT v2
RP2040 / Pico SDK 2.x / TinyUSB / USB MIDI 1.0. 試作版。実機・コンパイル未検証。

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

## WSL Ubuntu ビルド
```sh
sudo apt update
sudo apt install -y git cmake build-essential gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib
 git clone --branch 2.2.0 --recurse-submodules https://github.com/raspberrypi/pico-sdk.git ~/pico-sdk
export PICO_SDK_PATH=$HOME/pico-sdk
cmake -S . -B build -DPICO_BOARD=pico
cmake --build build -j4
```
BOOTSELを押しながらUSB接続し、WindowsのRPI-RP2へ build/pico_midi6.uf2 をコピー。

## 確認
最初は1出力のみ接続。アイドル時GPIO Low、HCT04出力High。PCのMIDIアプリで6ポートの列挙と各ポートの独立動作を確認。Windowsの表示名はドライバ依存。Note On/Off、Program Change、SysEx、複数ポート同時送信を確認。
PIOは1ビット8クロック、8N1。各ポート1023バイトのリングバッファ。満杯時はUSB読み取りを止めるため、他ポートも一時的に待つ可能性がある。USB VID/PIDは試作用で製品配布には使用しない。USB MIDI入力（機器→PC）は実装しない。GPIOは仮割り当て。

## v2 修正
pio_gpio_init() の後に gpio_set_outover() を実行する。単独テスト版v2と同じ順序。6出力版の実機動作・ビルドは未検証。
