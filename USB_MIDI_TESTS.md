# v1.1.0候補の設計確認と回帰試験

2026-12-16。基準はGitHubのv1.0.0参照先 `4045d7e`。ハードウェア、Windows 11、音源での試験は未実施。試験コードはPC内で完結します。

## 事前調査と構成

- Pico SDK 2.2.0の `lib/tinyusb` は0.18.0（`86ad6e56`）。以下のパスは同ライブラリの `src/` 基準です。SDK、TinyUSB、CMake、PIOプログラムは変更していません。
- `device/usbd.c` の `process_set_config()` はIADを読み、続くインターフェースをクラスに渡します。`class/midi/midi_device.c` の `midid_open()` はAudioControlとMIDIStreamingの組ごとに空きインスタンスを選び、指定されたEP数だけ開きます。`tud_midi_n_mounted()` は両方向のEPを要求するので、OUT専用では `tud_mounted()` と構成時のコールバックを使います。
- `midid_init()` が各RX FIFOを非上書きで構成します。`midid_xfer_cb()` はEPアドレスで振り分け、`tud_midi_n_packet_read()` は指定インスタンスの4バイトを読みます。両経路の `_prep_out_transaction()` はそのFIFOに64バイト以上の空きがあれば次の受信を準備できます。既に準備済みの受信は完了し得ます。
- `device/usbd.h` の `TUD_MIDI_DESCRIPTOR` は両方向を生成するため、EP部分だけ `TUD_MIDI_DESC_EP` を使います。各機能内のEmbedded IN Jack 1をExternal OUT Jack 2に接続します。[USB-MIDI 1.0](https://www.usb.org/sites/default/files/midi10.pdf) 表6-2のヘッダーとJackだけなら22バイトですが、MSのwTotalLengthは付録BとTinyUSBの例に合わせEP込み36バイトです。構成全体は9 + 6 × 71 = 435バイトです。規格適合性試験は未実施です。
- [MicrosoftのIAD要件](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/usb-interface-association-descriptor)に合わせデバイスクラス等をEF/02/01とし、連続する2 IFずつを関連付けます。VID/PIDはCAFE/4066を維持し、bcdDeviceは0110に更新しました。Windows 11には[Audioクラスドライバー](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/supported-usb-classes)と[USB MIDIの標準サポート](https://learn.microsoft.com/en-us/windows-hardware/drivers/audio/usb-audio-class-system-driver--usbaudio-sys-/)があります。この組み合わせの6出力列挙は要実測です。
- `midid_reset()` はTinyUSB側のFIFOを消去します。BUS_RESETではumountコールバックが呼ばれないため、タスク後の未構成状態でアプリのリングとPIO TX FIFOを消去します。同一タスク内で再構成された場合もmount時に旧キューを消去します。サスペンドだけでは消去しません。境界はソフトウェアが認識した時点で、割り込みから処理までの間に出たデータや送信中のバイトは取り消せません。

## 同一環境でのクリーンビルド

READMEのCMake設定、`cmake --build build --clean-first -j4` で比較しました。両版でUF2を生成しました。

| 項目 | v1.0.0 | v1.1.0候補 | 差 |
|---|---:|---:|---:|
| Flash（BINバイト数） | 19,524 | 21,288 | +1,764 |
| 静的SRAM（バイト、配置の隙間込み） | 13,808 | 16,252 | +2,444 |
| USB DPRAM予約（バイト、算出） | 512 | 1,152 | +640 |
| 構成記述子（バイト） | 152 | 435 | +283 |
| コンパイルエラー / 警告 | 0 / 21 | 0 / 0 | 警告21件減 |

- Flashは `__flash_binary_end - 0x10000000` とBIN長、SRAMは `__bss_end__ - 0x20000000` で確認しました。スタック、動的ヒープの最大使用量は含みません。ELFの確認には `arm-none-eabi-nm build/pico_midi6.elf` と `arm-none-eabi-size -A build/pico_midi6.elf` を使えます。リング総枠は6,144バイトのままです。TinyUSBはOUT専用でも各インスタンスのTX用領域を確保します。
- SDKの `hardware/structs/usb_dpram.h` でEP領域先頭は0x180です。`portable/raspberrypi/rp2040/dcd_rp2040.c` の `hw_endpoint_alloc()` はBulk用に64バイト単位で2面を予約します。実際のOUT転送で同時に使う面数とは別です。固定384 + 128 × 6 = 1,152 / 4,096バイトです。IFは12 / 16（`tusb_option.h`）、EP番号は制御用0を含め7 / 16（`common/tusb_mcu.h`）です。
- 旧版の警告はすべてSDK指定のCFG_TUSB_OSの再定義です。従来のOPT_OS_NONEを明示的に維持しました。

## ホスト模擬試験

READMEのビルド後に `./tests/run.sh` と `python3 tests/compare_old.py` を実行します。前者は現在のソースと直近のビルド成果物を別々に検査します。ソース変更後は再ビルドしてください。

| 対象 | 実行結果 |
|---|---|
| 新版の変換・負荷 | 293,435イベント入力、期待した872,209バイトとポート別に全数一致。欠落、重複、混入、順序違反、上書きによる不一致各0件 |
| 全CIN・宛先 | 6系統の全CIN、予約値、無効CN、非ゼロのパディング、Running Status、Real-Time混在、System Common、GS RESET、XG SYSTEM ON、GM SYSTEM ONが一致 |
| SysEx・折り返し | 3～10、46～50、191～193、1,022～1,025、4,096、65,536バイトを全ポート同時に投入。終端3種とF8挿入を照合 |
| 集中負荷 | 各出力を順に凍結。64 KiB転送でリング空き0、PIO満杯、該当EP再準備停止を確認。他5系統のNote On、F8、Note Offを各128回、毎回8模擬ステップ以内に排出。解除後に全列一致 |
| セッション境界（上記集計外） | 満杯中のバスリセット、切断、即時再構成の3経路で旧FIFOとリングを消去。再接続後に各ポートの新しいProgram Changeだけを確認 |
| 成果物 | ELFのシンボル位置からBIN内のデバイス・構成記述子、IAD、IF、Jack、EP、長さを照合。UF2のブロック、アドレス、ファミリーID、全BINペイロード一致 |

**旧版との比較**　OUT 1に4 KiBのSysExを先行させ、OUT 1の模擬PIOを停止します。旧版のmain.cから抽出したループは共有列の344イベント目で待機し、200周でOUT 2のNoteは0バイトでした。新版は100周後にOUT 2へNoteを投入し、続く100周内に全3バイトが出ました。旧版は共有入力列、新版は独立したEPへ個別に供給しています。ホストが別EPへ投入できる条件での進行性の比較です。

新版はTinyUSBのMIDIクラスとFIFO、実際のルーティング処理を使用します。USBコントローラー、構成イベント、PIOを模擬し、各ステップで各EPに最大64バイト供給、PIOは8バイト保持し最大1バイト排出します。旧版はUSB読み出しAPIも模擬します。ステップは実時間に対応しません。USBバス上のNAK、割り込み、Windowsのスケジューリング、波形、テンポ、発音は評価対象外です。

## 実機確認手順

**Windows 11で未実施です。音源をすべて外し、計測器だけを接続してください。** 試験用SysEx、初期化、設定書き込みを音源へ送らないでください。

1. READMEの手順で書き込み、OSビルド、ドライバー名・版、使用アプリ、UF2を記録します。USBViewで構成長435、6 IAD、IF 0～11、Bulk OUT 0x01～06（各64バイト）、MIDI INなしを確認します。デバイスマネージャーのエラーとMIDIアプリの6出力を確認します。
2. GP0～5をロジックアナライザーで反転UART、31,250 bps、8N1、LSB先頭で記録します。74HCT04後段は通常極性です。各出力へ別々のチャンネルとノート番号でNote On/Offを送り、アプリ名・番号、USB EP、GPIO、DINの対応を記録します。ビット幅32 µs、連続バイト間隔320 µsとフレーミングを確認します。
3. USBPcapとWiresharkで各EPのOUTデータを記録し、CN 0とCIN長で復元します。送信予定列・USB列・物理出力を比較します。各種短文、SysEx境界長、計測器専用の7ビット連番入り `F0 7D … F7` を4 KiB、64 KiBで単独・6系統同時に各10回試します。WinMMで任意CINは指定できないため、生バイトやSysEx内F8はUSB上で確認できた場合だけ判定します。
4. 送信処理をポート別に分け、OUT 1の長大転送中に他5出力へ定期Noteと120 BPMのF8（約20.833 ms間隔）を送ります。負荷先を順に交代し、無負荷時との間隔の中央値・p99・最大値、ホスト送信時刻、APIエラーを比較します。全ポートの進行、欠落・重複・混入・順序違反・フレーミングエラー各0件を確認します。NAKの直接観測にはUSBバスアナライザーが必要です。
5. 負荷中に給電を保ったUSBバスリセットを行い、別に抜き差しも試します。再列挙を確認し、旧列と異なる識別列を送り、旧キューが再開しないことを確認します。境界で意図的に破棄した未送信分と通常時の欠落を分けて記録します。
