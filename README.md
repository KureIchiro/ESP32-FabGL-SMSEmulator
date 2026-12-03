# SEGA MarkIII / Master System Emulator for ESP32

[ [English](#english) | [日本語](#日本語) ]

---

<a id="english"></a>
# English

An emulator for the SEGA MarkIII / Master System using ESP32 and the **FabGL** library (VGA output, PS/2 keyboard, external controllers on the serial port). 60 FPS, PSG and the FM Sound Unit (YM2413).
Technical notes (sound, controller protocol) are in `TECHNICAL.md`.

[![ESP32 + FabGL + TTGO VGA32 + SMS = El Viento!](https://img.youtube.com/vi/4cUE6SEUGLs/0.jpg)](https://www.youtube.com/watch?v=4cUE6SEUGLs&t=27s)

> ⚠️ **Notice Regarding Development & Licenses**
>
> Most of the main source code is built and modified based on AI-generated code. Therefore, the developer does not completely grasp all internal logic and cannot answer detailed questions regarding source code specifications. Thank you for your understanding.
> Please refer to the header comments at the beginning of the source code for license details and agree to them before use.

## 🤝 Credits & Acknowledgments

Deep gratitude to the authors who published these excellent foundations as open-source.

- **Graphics/Audio Engine**: Uses [FabGL](https://github.com/fdivitto/FabGL) by Fabrizio Di Vittorio.
- **Z80 CPU Core**: z80core, written for this collection (MIT License, Copyright Kure Ichiro; `z80core.c` / `z80core.h`).
- **VDP Section**: Modified based on the TMS9918A core originally by David Latham and maintained by Marat Fayzullin.
- **OPLL (YM2413) Sound Core**: Modified based on the work by Mitsutaka Okazaki.

### 📜 Core Licenses
Each core within this software complies with the policies of FabGL, Marat Fayzullin (**fMSX License**; the VDP section), and Mitsutaka Okazaki (**MIT License / Free License**). The Z80 core (z80core) is under the **MIT License**.

## 🛠️ Build Settings

- **Board Manager**: ESP32 by Espressif Systems (**v2.0.5 Recommended**). **Library**: FabGL v1.0.9. **Board**: `ESP32 Dev Module`.
- **PSRAM** (ON = `"Enabled"`, OFF = `"Disabled"`): With PSRAM ON, a software workaround for the chip errata is built in, and the speed drops by about 20%. With PSRAM OFF, the sketch enables PSRAM by itself without the workaround; this needs an ESP32 of chip revision 3 or later, so on other revisions a PSRAM OFF build does not start. This project already reaches 60 FPS with PSRAM ON, so there is no clear benefit in turning it OFF.
- **Partition Scheme**: `"Default 4MB with SPIFFS"` or similar.
- **SD card pins** (near the top of the `.ino`): enable the block for your board (TTGO VGA32 = default, ORANGE ESPer, Switch Science FabGL board). On the FabGL board, add jumpers 16 → 35 and 17 → 2.
- **EmuLauncher** (optional): copy `emu_switch.h` and `partitions.csv` from the `EmuLauncher` folder into this sketch folder (see `EmuLauncher/README.md`).

## 📂 SD Card

```text
/SMS/ROM/        game ROMs (.sms / .sg, sub-folders allowed)
/SMS/ROM/SAVE/   SRAM and state saves (created automatically)
```

## 🕹️ Controls

- **ROM selector**: Up/Down = select, Enter (or Z / X, controller button 1 / 2) = start / open folder, ".." = up. The top row swaps buttons 1 and 2. TAB (controller button 3) = machine to start next (EmuLauncher only).
- **Keyboard as controller 1**: cursor keys = directions, **Z** = button 1, **X** = button 2.
- **Controllers**: Atari-type joysticks through the joystick converter of this collection (serial on `IO39`), ports 1 and 2. Button 3 = PAUSE; buttons 1 + 2 + 3 together = reset.
- **`[F12]`**: Pause / Resume (the PAUSE button). **`[Shift] + [F12]`**: reset (back to the ROM selector).
- **SRAM**: saved automatically (slot 0, like the battery). `[Shift] + [F10]` / `[Shift] + [F9]` = save a copy to slot 1 / 2, `[F10]` / `[F9]` = load it; `[F11]` / `[Shift] + [F11]` = load / save slot 0.
- **States**: `[Shift] + [F6]` / `[F6]` = save / load (PSRAM, lost at power-off). `[Shift] + [F5]` / `[F5]` = write the PSRAM state to the SD card / read it back (then press `[F6]`).
- **`[F8]`**: PSG→SCC on / off. **`[Shift] + [F8]`**: horizontal sprite limit off / on (less flicker in some games).

## Disclaimer

IN NO EVENT SHALL FABRIZIO DI VITTORIO, MARAT FAYZULLIN, DAVID LATHAM, MITSUTAKA OKAZAKI, OR THE DEVELOPER BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, OR CONSEQUENTIAL DAMAGES ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE. USE AT YOUR OWN RISK.

---

<a id="日本語"></a>
# 日本語

ESP32と**FabGL**ライブラリを使用した、セガ・マークIII（Master System）のエミュレータです（VGA出力、PS/2キーボード、シリアル接続の外部コントローラー）。60FPS、PSG と FMサウンドユニット（YM2413）に対応しています。
技術的な説明（音、コントローラーの通信）は `TECHNICAL.md` にあります。

[![ESP32 + FabGL + TTGO VGA32 + SMS = El Viento!](https://img.youtube.com/vi/4cUE6SEUGLs/0.jpg)](https://www.youtube.com/watch?v=4cUE6SEUGLs&t=27s)

> ⚠️ **開発・ライセンスに関するご注意**
>
> メインソースコードの大部分はAI生成コードをベースに構築・改変しているため、開発者もすべてのロジックを完全に把握しているわけではありません。そのため、ソースコードの詳細な仕様や内部ロジックに関する質問にはお答えできかねます。あらかじめご了承ください。
> ライセンスの詳細な条件はソースコード冒頭のヘッダコメントを参照し、同意の上でご利用ください。

## 🤝 クレジットと謝辞

素晴らしい開発基盤をオープンソースとして公開されている諸氏に、深く感謝の意を表します。

- **グラフィック/オーディオエンジン**: Fabrizio Di Vittorio氏による [FabGL](https://github.com/fdivitto/FabGL) を使用。
- **Z80 CPUコア**: このシリーズのために書いた z80core（MIT ライセンス、Copyright Kure Ichiro。`z80core.c`・`z80core.h`）。
- **VDPセクション**: David Latham氏のTMS9918Aコアをベースに、Marat Fayzullin氏が調整した実装を改変。
- **OPLL (YM2413) 音源コア**: Mitsutaka Okazaki氏によるコードをベースに改変。

### 📜 各コアのライセンスについて
本ソフトウェア内の各コアのライセンスは、FabGL、Marat Fayzullin氏 (**fMSX License**。VDP セクション), および Mitsutaka Okazaki氏 (**MITライセンス / フリーライセンス**) の各ポリシーに従います。Z80 コア（z80core）は **MIT ライセンス**です。

## 🛠️ ビルド設定

- **ボードマネージャ**: ESP32 by Espressif Systems (**v2.0.5 推奨**)。**ライブラリ**: FabGL v1.0.9。**ボード**: `ESP32 Dev Module`。
- **PSRAM**（ON = `"Enabled"`、OFF = `"Disabled"`）: PSRAMをONにするとソフトでのエラッタ対策が入り、20%程度速度が低下します。PSRAMをOFFにするとソフトでPSRAMを有効にし、エラッタ対策は入りません。但し、ESP32のリビジョンが3以降でないと不具合が発生するため、それ以外のリビジョンでは起動しなくしてあります。本プロジェクトではPSRAMをONにしても60FPSを達成している為、OFFにするメリットは明確にはありません。
- **Partition Scheme**: `"Default 4MB with SPIFFS"` またはそれに準ずるもの。
- **SD カードのピン**（`.ino` の先頭近く）: 使うボード（TTGO VGA32 = 既定、ORANGE ESPer、スイッチサイエンスの FabGL 開発ボード）のブロックを有効にしてください。FabGL 開発ボードでは 16 → 35、17 → 2 にジャンパしてください。
- **EmuLauncher**（使うときだけ）: `EmuLauncher` のフォルダの `emu_switch.h` と `partitions.csv` を、このスケッチのフォルダにコピーします（`EmuLauncher/README.md`）。

## 📂 SDカード

```text
/SMS/ROM/        ゲームROM（.sms / .sg。中にフォルダを作ってもよい）
/SMS/ROM/SAVE/   SRAM とステートセーブ（自動で作られます）
```

## 🕹️ 操作

- **ROMの選択**: ↑↓ = 選択、Enter（または Z / X、コントローラのボタン1 / 2）= 起動 / フォルダに入る、「..」= 上へ。いちばん上の行でボタン1・2 を入れ替えます。TAB（コントローラのボタン3）= 次に起動する機種（EmuLauncher を使うときだけ）。
- **キーボードでコントローラ1**: カーソルキー = 方向、**Z** = ボタン1、**X** = ボタン2。
- **コントローラ**: このシリーズのジョイスティックコンバータ経由のアタリ仕様ジョイスティック（シリアル、`IO39`）、ポート1・2。ボタン3 = PAUSE、ボタン1・2・3 同時 = リセット。
- **`[F12]`**: 一時停止 / 再開（PAUSEボタン）。**`[Shift] + [F12]`**: リセット（ROMの選択に戻る）。
- **SRAM**: 自動で保存します（スロット0。電池の代わり）。`[Shift] + [F10]` / `[Shift] + [F9]` = スロット1 / 2 に控えを保存、`[F10]` / `[F9]` = 読み込み。`[F11]` / `[Shift] + [F11]` = スロット0 を読み込み / 保存。
- **ステート**: `[Shift] + [F6]` / `[F6]` = 保存 / 読み込み（PSRAM。電源を切ると消えます）。`[Shift] + [F5]` / `[F5]` = PSRAM のステートを SD カードへ書き出す / 読み戻す（そのあと `[F6]`）。
- **`[F8]`**: PSG→SCC の入/切。**`[Shift] + [F8]`**: スプライトの横の枚数制限を外す / 戻す（ちらつきが減るゲームがあります）。

## 免責事項

本ソフトウェアの使用によって生じたいかなる損害（直接的・間接的を問わず）についても、Fabrizio Di Vittorio氏、Marat Fayzullin氏、David Latham氏、Mitsutaka Okazaki氏、および開発者本人は一切の責任を負いません。すべて利用者の自己責任において使用してください。
