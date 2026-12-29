# v1.1.0候補の設計確認と回帰試験

2026-12-16。基準はGitHubのv1.0.0参照先 `4045d7e`。旧構成（bcdDevice 0110）で全出力が同名になるとの報告あり。Windowsでの名前の取得結果は下記参照。DIN波形は未測定。OUT 5と6の音源試験は下記参照。試験コードはPC内で完結します。

## 事前調査と構成

- Pico SDK 2.2.0の `lib/tinyusb` は0.18.0（`86ad6e56`）。以下のパスは同ライブラリの `src/` 基準です。SDK、TinyUSB、PIOプログラムは変更していません。CMakeのリンク対象にSDK標準の `pico_unique_id` を明示しました。
- `device/usbd.c` の `process_set_config()` はIADを読み、続くインターフェースをクラスに渡します。`class/midi/midi_device.c` の `midid_open()` はAudioControlとMIDIStreamingの組ごとに空きインスタンスを選び、指定されたEP数だけ開きます。`tud_midi_n_mounted()` は両方向のEPを要求するので、OUT専用では `tud_mounted()` と構成時のコールバックを使います。
- `midid_init()` が各RX FIFOを非上書きで構成します。`midid_xfer_cb()` はEPアドレスで振り分け、`tud_midi_n_packet_read()` は指定インスタンスの4バイトを読みます。両経路の `_prep_out_transaction()` はそのFIFOに64バイト以上の空きがあれば次の受信を準備できます。既に準備済みの受信は完了し得ます。
- `device/usbd.h` の `TUD_MIDI_DESCRIPTOR` は両方向を生成するため、EP部分だけ `TUD_MIDI_DESC_EP` を使います。各出力のEmbedded IN JackとExternal OUT Jackには順に1/2～11/12を割り当てます。[USB-MIDI 1.0](https://www.usb.org/sites/default/files/midi10.pdf) 表6-2のヘッダーとJackだけなら97バイトですが、MSのwTotalLengthは付録BとTinyUSBの例に合わせEP込み181バイトです。構成全体は9 + 8 + 9 + 9 + 9 + 181 = 225バイトです。規格適合性試験は未実施です。
- [MicrosoftのIAD要件](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/usb-interface-association-descriptor)に合わせデバイスクラス等をEF/02/01とし、IF 0とIF 1を関連付けます。VID/PIDはCAFE/4066を維持し、ポート名重複への対策版のbcdDeviceは0111、シリアル番号追加版は0112、1機能6出力版は0113です。Windows 11には[Audioクラスドライバー](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/supported-usb-classes)と[USB MIDIの標準サポート](https://learn.microsoft.com/en-us/windows-hardware/drivers/audio/usb-audio-class-system-driver--usbaudio-sys-/)があります。Windows 11 Home 26H2での列挙結果は下記参照。
- `midid_reset()` はTinyUSB側のFIFOを消去します。BUS_RESETではumountコールバックが呼ばれないため、タスク後の未構成状態でアプリのリングとPIO TX FIFOを消去します。同一タスク内で再構成された場合もmount時に旧キューを消去します。サスペンドだけでは消去しません。境界はソフトウェアが認識した時点で、割り込みから処理までの間に出たデータや送信中のバイトは取り消せません。

## Windows実機での名前重複解消（現行版 0113）

USB-MIDI 1.0の1つのMIDIStreaming IFに6本のBulk OUTを宣言し、各EPにEmbedded IN Jackを1つずつ関連付けました。各EP内のCNは0です。TinyUSB 0.18.0の `midid_open()` は1回でOUTアドレスを1つだけ保持するため、アプリ側の `usbd_app_driver_get_cb()` で構成を受け、内部用の1ポート分の記述子を6回渡します。ホストに返す構成は1つです。既存の組み込みMIDIドライバーが初期化・リセットを担当し、転送完了は `midid_xfer_cb()` に渡します。TinyUSB更新時にはアプリドライバーの優先順位、記述子の渡し方、EPの対応を再検証してください。

Windows 11 Home 26H2（26300.10251）でUF2を書き込み、REV_0113、USB機能MI_00、問題コード0を確認しました。Windows設定、ドライバー、MIDIサービスの設定は変更していません。32ビットWinMMのANSI版・Unicode版は同じ6種類の名前を返しました。MIDIサービスの名前テーブルにもグループ0～5の6エントリーがありました。

| グループ | WinMM名（実測） | 設計上のEP |
|---|---|---|
| 0 | Pico MIDI 6 OUT | 0x01 |
| 1 | MIDIOUT2 (Pico MIDI 6 OUT) | 0x02 |
| 2 | MIDIOUT3 (Pico MIDI 6 OUT) | 0x03 |
| 3 | MIDIOUT4 (Pico MIDI 6 OUT) | 0x04 |
| 4 | MIDIOUT5 (Pico MIDI 6 OUT) | 0x05 |
| 5 | MIDIOUT6 (Pico MIDI 6 OUT) | 0x06 |

6出力はMI_00を共有します。列挙確認時にはMIDIデータを送信していません。Windowsが実際に送るEP・CN、物理DIN、TMIDI Playerの選択保持、実時間の独立性は下記の実機確認手順で別途検証します。USBパスと出力番号が1対1になる記述は旧版の調査結果です。

## 同一環境でのクリーンビルド

READMEのCMake設定、`cmake --build build --clean-first -j4` で比較しました。両版でUF2を生成しました。

| 項目 | v1.0.0 | v1.1.0候補 | 差 |
|---|---:|---:|---:|
| Flash（BINバイト数） | 19,524 | 22,052 | +2,528 |
| 静的SRAM（バイト、配置の隙間込み） | 13,808 | 16,252 | +2,444 |
| USB DPRAM予約（バイト、算出） | 512 | 1,152 | +640 |
| 構成記述子（バイト） | 152 | 225 | +73 |
| コンパイルエラー / 警告 | 0 / 21 | 0 / 0 | 警告21件減 |

- Flashは `__flash_binary_end - 0x10000000` とBIN長、SRAMは `__bss_end__ - 0x20000000` で確認しました。スタック、動的ヒープの最大使用量は含みません。ELFの確認には `arm-none-eabi-nm build/pico_midi6.elf` と `arm-none-eabi-size -A build/pico_midi6.elf` を使えます。リング総枠は6,144バイトのままです。TinyUSBはOUT専用でも各インスタンスのTX用領域を確保します。
- SDKの `hardware/structs/usb_dpram.h` でEP領域先頭は0x180です。`portable/raspberrypi/rp2040/dcd_rp2040.c` の `hw_endpoint_alloc()` はBulk用に64バイト単位で2面を予約します。実際のOUT転送で同時に使う面数とは別です。固定384 + 128 × 6 = 1,152 / 4,096バイトです。IFは2 / 16（`tusb_option.h`）、EP番号は制御用0を含め7 / 16（`common/tusb_mcu.h`）です。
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

新版はTinyUSBのデバイススタック（SET_CONFIGURATION、クラス選択、EP割り当て、転送完了通知）、MIDIクラスとFIFO、実際のルーティング処理を使用します。USBコントローラー、構成イベント、PIOを模擬し、各ステップで各EPに最大64バイト供給、PIOは8バイト保持し最大1バイト排出します。旧版はUSB読み出しAPIも模擬します。ステップは実時間に対応しません。USBバス上のNAK、割り込み、Windowsのスケジューリング、波形、テンポ、発音は評価対象外です。

## USBシリアル番号の確認（bcdDevice 0112）

USB文字列9でPico SDKのボードIDを16桁のASCII十六進数からUTF-16LEに変換して返します。ホスト試験では先頭ゼロを含む模擬ID、別の模擬ID、他の文字列を読んだ後の再取得、未定義インデックスを検査しました。BINのiSerialNumberは9、ポート文字列は3～8のままです。

実機にUF2を書き込み、自動再起動後にWindows 11 Home 26H2で親デバイスの状態OK、REV_0112、インスタンスパス末尾の16桁の十六進シリアルを確認しました。32ビットWinMMでUSBパスはOUT 1～6の6本に分かれ、ID 1～6に順に対応しました。ANSI / UnicodeともにOUT 1はPico MIDI OUT 1、OUT 2～6はすべてPico MIDI OUT 6のままでした。シリアル番号追加だけでは重複は解消しませんでした。

同じPCの別端子へ挿し直した後のシリアルと設定保持は未確認です。Windowsに通知するIDは1台に1つです。6ポート別にIDが付く仕組みではありません。

## ポート表示の追加確認（シリアル番号追加前）

USB文字列3～8がUTF-16でPico MIDI OUT 1～6を返すこと、各Jack IDとEPからの参照を検査しました。

Windows 11 Home 26H2で、接続中のPicoを32ビットWindows PowerShellから読み取り確認しました。デバイスマネージャーはMIDI OUT 1～6、USBのバス報告名はPico MIDI OUT 1～6でした。MidiSrvは実行中、各機能のドライバーはusbaudioでした。WinMMのmidiOutGetDevCapsA/WはともにID 1がPico MIDI OUT 1、ID 2～6がすべてPico MIDI OUT 6でした。midiOutMessageのUSBパスは順にMI_00、02、04、06、08、0Aと別々でした。TMIDI Playerの画面と同じ重複がアプリ外でも再現しました。名前の重複の内部原因、TMIDI Playerでの実際の送信先と再起動時の選択保持は未確認です。

<a id="tmidi-names"></a>

### 旧版のTMIDI PlayerでOUT 2～6が同名になった原因の調査

2026-12-16、Windows 11 Home 26H2（26300.10251）の接続中の1台で確認しました。6個のUSB機能は同じコンテナーに属し、Windows側には異なる6個のMIDIソフトウェアデバイスが存在しました。このソフトウェアデバイスの段階で既に5件が同名でした。

PnPUtilのMIDIサービスインターフェース（`{e7cce071-3c03-423f-88d3-f1045d02552b}`）のプロパティ `{3f114a6a-11fa-4bd0-9d2c-6b7780cd80ad}[960]` を読み取りました。[Microsoftの名前テーブル実装](https://github.com/microsoft/MIDI/blob/30f7f00956e1da6ab847c5cd46a624685e07f829/src/in-box/Libs/MidiEndpointNamingLib/MidiEndpointNameTable.cpp#L49-L57)に合わせ、208バイトの各表の先頭8バイトに続く1エントリーを照合しました。カスタム名は全件空欄でした。

| DIN | WinMM ID（今回） | 従来互換名・実際のWinMM名 | 新方式の保存名 |
|---|---:|---|---|
| OUT 1 | 1 | Pico MIDI OUT 1 | MIDI OUT 1 |
| OUT 2 | 2 | Pico MIDI OUT 6 | MIDI OUT 2 Pico |
| OUT 3 | 3 | Pico MIDI OUT 6 | MIDI OUT 3 Pico |
| OUT 4 | 4 | Pico MIDI OUT 6 | MIDI OUT 4 Pico |
| OUT 5 | 5 | Pico MIDI OUT 6 | MIDI OUT 5 Pico |
| OUT 6 | 6 | Pico MIDI OUT 6 | MIDI OUT 6 |

[従来互換名の生成処理](https://github.com/microsoft/MIDI/blob/30f7f00956e1da6ab847c5cd46a624685e07f829/src/in-box/Libs/MidiEndpointNamingLib/MidiEndpointNameTable.cpp#L298-L325)はドライバーの登録名を優先します。[Microsoftの解説](https://microsoft.github.io/MIDI/kb/midi1-name-mapping/)には同じVID/PIDで名前が共有される例があります。このPCのMediaCategoriesでPicoの名前として見つかったのはPico MIDI OUT 6の1件だけでした。登録名の共有と整合しますが、OUT 1だけ別名が残った経緯や各機能が参照したGUIDまでは未確定です。公開ソースと搭載バイナリの完全一致は仮定していません。

## 物理OUT 5の不通調査（2026-12-16）

同じ曲、音源、ケーブルでOUT 6だけが鳴る症状を確認しました。以下は実機での比較です。診断用の変更は通常版UF2に含めていません。

| 条件 | 観察結果 |
|---|---|
| 送信先のみ一時交換、MIDIOUT5 → 物理OUT 6 | 発音 |
| 同じ交換版、MIDIOUT6 → 物理OUT 5 | 無音。GP4の立ち上がりを示すLEDの点灯は観察できず |
| 通常配列の診断版、TMIDI Player再生後 | LED 1回。5番のPIOへの書き込みを検出せず |
| 同じ診断版、全DINを外してWinMMで直接MIDIOUT5へ送信 | LED 4回。PIO出力、出力許可中のGP4への指示、GP4の入力読み返しでそれぞれHighとLowを検出 |
| 同じ診断版、同じケーブル・音源でWinMMから各1音 | 物理OUT 5は無音、物理OUT 6は発音。両方ともopen、Note On、Note Off、closeの戻り値は0 |

直接送信は各試験につきチャンネル1、ノート60、ベロシティ48、約200 msのNote On/Off 1組だけです。SysExや設定変更は送信していません。LEDは起動後の観察結果を保持するので、4回点滅だけでは後続の個々の送信、ビット幅、バイト内容やDIN信号を保証できません。

優先確認箇所はGP4（Pico物理6番）→ 74HCT04入力11番 → 出力10番 → 220Ω → OUT 5のDIN端子5番と、5V → 220Ω → 同端子4番です。OUT 6のGP5、入力13番、出力12番と比較します。送信波形の測定と故障箇所の特定は未実施です。

## 実機確認手順

**上記の確認済み項目以外は未実施です。音源をすべて外し、計測器だけを接続してください。** 試験用SysEx、初期化、設定書き込みを音源へ送らないでください。

1. READMEの手順で書き込み、OSビルド、ドライバー名・版、使用アプリ、UF2を記録します。USBViewで構成長225、1 IAD、IF 0～1、Bulk OUT 0x01～06（各64バイト）、MIDI INなしを確認します。デバイスマネージャーのエラーとMIDIアプリの6出力を確認します。
2. GP0～5をロジックアナライザーで反転UART、31,250 bps、8N1、LSB先頭で記録します。74HCT04後段は通常極性です。各出力へ別々のチャンネルとノート番号でNote On/Offを送り、アプリ名・番号、USB EP、GPIO、DINの対応を記録します。ビット幅32 µs、連続バイト間隔320 µsとフレーミングを確認します。
3. USBPcapとWiresharkで各EPのOUTデータを記録し、CN 0とCIN長で復元します。送信予定列・USB列・物理出力を比較します。各種短文、SysEx境界長、計測器専用の7ビット連番入り `F0 7D … F7` を4 KiB、64 KiBで単独・6系統同時に各10回試します。WinMMで任意CINは指定できないため、生バイトやSysEx内F8はUSB上で確認できた場合だけ判定します。
4. 送信処理をポート別に分け、OUT 1の長大転送中に他5出力へ定期Noteと120 BPMのF8（約20.833 ms間隔）を送ります。負荷先を順に交代し、無負荷時との間隔の中央値・p99・最大値、ホスト送信時刻、APIエラーを比較します。全ポートの進行、欠落・重複・混入・順序違反・フレーミングエラー各0件を確認します。NAKの直接観測にはUSBバスアナライザーが必要です。
5. 負荷中に給電を保ったUSBバスリセットを行い、別に抜き差しも試します。再列挙を確認し、旧列と異なる識別列を送り、旧キューが再開しないことを確認します。境界で意図的に破棄した未送信分と通常時の欠落を分けて記録します。
