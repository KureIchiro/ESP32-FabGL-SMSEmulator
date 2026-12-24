# SEGA MarkIII Emulator for ESP32: technical notes

## How it runs

- The Z80 runs from IRAM with the program counter kept as a memory pointer. Memory is found through a table of 1 KB pages, which is rewritten only when a bank changes.
- MODE4: every VRAM write also updates a copy of the patterns with 4 bits per dot, so a line is put together two dots at a time with a colour table. Sprites come from a list per line, eight dots at a time. SG-1000 titles are drawn at line 192, once per frame.
- The picture goes straight into the VGA frame buffer (core 0); core 1 makes the sound and reads the keyboard.

## Sound

- PSG and the FM Sound Unit (YM2413). Output rate 32768 Hz (`SOUND_RATE` near the top of `MarkIII.ino`; 16384 = the FabGL default used before).
- The FM sound source (YM2413) is computed once per output sample without band limiting, so its high frequencies (especially the rhythm section) differ from the real chip. Titles that play samples through the PSG also sound less faithful for the same reason.
- `[F8]` PSG→SCC adds SCC-style waveforms played with the PSG's pitch and volume (as in the MSX emulators).

## Saves

- SRAM: `/SMS/ROM/SAVE/<rom name>_0.sav` (slot 0, loaded when the game starts and saved 2 seconds after the game writes to SRAM); slots 1 / 2 are manual copies. Loading while a game runs replaces the cartridge RAM at once; some games also use it as work memory, so load from the title screen and then use the game's own load menu.
- States: the whole machine (CPU, RAM, VDP, sound) in PSRAM; `/SMS/ROM/SAVE/<rom name>_st.sav` on the SD card.
- Button layout: `/SMS/PAD.CFG`.

## Joystick (external controller)

Atari-type (D-Sub 9-pin) controllers through the joystick converter published with the MSX1 emulator of this collection.

- RS-232C, 115200 bps, on `IO39`, every 16.67 ms (about 59.94 Hz). MarkIII joystick ports 1 and 2.
- Two bytes, 1P (port A) then 2P (port B):

| Bit | Function | Description |
| :---: | :--- | :--- |
| **b7** | Port ID | `0` = Port A (1P) / `1` = Port B (2P) |
| **b6** | Button 3 | `0`: ON / `1`: OFF (**Active Low**). PAUSE button |
| **b5** | Button 2 | `0`: ON / `1`: OFF |
| **b4** | Button 1 | `0`: ON / `1`: OFF |
| **b3** | Right | `0`: ON / `1`: OFF |
| **b2** | Left | `0`: ON / `1`: OFF |
| **b1** | Down | `0`: ON / `1`: OFF |
| **b0** | Up | `0`: ON / `1`: OFF |

---

# セガ・マークIII エミュレータ for ESP32: 技術的な説明

## 動かし方

- Z80 は、プログラムカウンタをメモリのポインタで持ち、IRAM で実行します。メモリは 1KB ごとの表で引き、表はバンクの切り替えがあったときだけ書き換えます。
- MODE4: VRAM に書くたびに、1 ドット 4 ビットに並べ直したパターンの写しも更新しておき、1 ラインは色の表を引いて 2 ドットずつ組み立てます。スプライトはラインごとの表から、8 ドットずつ重ねます。SG-1000 のソフトは、フレームごとに 192 ライン目で画面全体を描きます。
- 画面は VGA のフレームバッファに直接描きます（コア0）。コア1 は音とキーボードを受け持ちます。

## 音

- PSG と FMサウンドユニット（YM2413）。出力は 32768Hz（`MarkIII.ino` の先頭近くの `SOUND_RATE`。16384 にすると以前の FabGL の標準と同じ）。
- FM音源（YM2413）は出力の 1 サンプルごとに 1 回、帯域制限なしで作るため、高い音（特にリズムセクション）は実機と違います。PSGでサンプリング再生を行っているタイトルも、同様の理由で再現度が低くなります。
- `[F8]` の PSG→SCC は、PSG の音程・音量で SCC 風の波形を重ねて鳴らします（MSX 版と同じ）。

## セーブ

- SRAM: `/SMS/ROM/SAVE/<ROM名>_0.sav`（スロット0。ゲームを始めるときに読み込み、ゲームがSRAMを書き換えた 2 秒後に保存）。スロット1・2 は手動の控えです。遊んでいる途中で読み込むとカートリッジのRAMがすぐに入れ替わります。このRAMを作業用にも使うゲームがあるので、タイトル画面で読み込んでからゲームのロードを使うのが安全です。
- ステート: 本体の状態（CPU・RAM・VDP・音源）をまるごと PSRAM に。SDカードでは `/SMS/ROM/SAVE/<ROM名>_st.sav`。
- ボタンの配置: `/SMS/PAD.CFG`。

## ジョイスティック（外部コントローラー）

アタリ仕様（D-Sub 9ピン）のコントローラーを、このシリーズの MSX1 エミュレータで公開しているジョイスティックコンバータでつなぎます。

- RS-232C、115200 bps、`IO39`、16.67ms ごと（約59.94Hz）。マークIII のジョイスティックポート1・2。
- 2 バイト。1P（ポートA）→ 2P（ポートB）の順:

| Bit | 機能 | 内容 |
| :---: | :--- | :--- |
| **b7** | ポート判別ID | `0` = Port A (1P) ／ `1` = Port B (2P) |
| **b6** | ボタン3 | `0`: ON ／ `1`: OFF (**Active Low**)。PAUSEボタン |
| **b5** | ボタン2 | `0`: ON ／ `1`: OFF |
| **b4** | ボタン1 | `0`: ON ／ `1`: OFF |
| **b3** | 右 (Right) | `0`: ON ／ `1`: OFF |
| **b2** | 左 (Left) | `0`: ON ／ `1`: OFF |
| **b1** | 下 (Down) | `0`: ON ／ `1`: OFF |
| **b0** | 上 (Up) | `0`: ON ／ `1`: OFF |
