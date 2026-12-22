# ESP32-S3 MacPro CPU モニター

MacPro6,1（Linux）の CPU 使用率・温度・クロック・ファン回転数・メモリ使用量を USB シリアル（NDJSON, 115200 bps）経由で **ESP32-S3-LCD-0.85-SD**（0.85 インチ 128×128 IPS）にリアルタイム表示するモニターです。3D プリント可能な 2 パーツケース（FreeCAD）も含んでいます。

## 構成

- `firmware/`: ESP32-S3 用 **ESP-IDF**（PlatformIO `framework = espidf`、純 C ドライバ + `cJSON` + `nvs_flash`）ファームウェア
  - `firmware/sdkconfig.defaults`: Flash / PSRAM / USB Serial/JTAG などの ESP-IDF デフォルト設定
  - `firmware/src/config.h`: ピン配置、LCD オフセット・反転・色順・ST7789 フォールバックマクロ、ボタン判定時間
- `host/macpro_monitor.py`: ホスト側メトリクス収集・シリアル送信スクリプト（Python 3）
- `host/test_macpro_monitor.py`: ホスト側スクリプトのユニットテスト
- `host/esp-macpro-monitor.service`: systemd サービス定義（起動時自動実行）
- `case/`: 3D プリント用 2 パーツケース（FreeCAD スクリプト & CAD/メッシュデータ）

## ハードウェア & ピン配置

対象ボード: **Spotpear / HaNA17c ESP32-S3-LCD-0.85-SD**（`ESP32-S3FH4R2`, 4MB Flash, 2MB PSRAM）

| 機能 | GPIO | 備考 |
| --- | --- | --- |
| LCD MOSI | 39 | 4-wire SPI |
| LCD SCLK | 40 | 4-wire SPI |
| LCD CS | 41 | アクティブ Low |
| LCD DC | 42 | Data / Command |
| LCD RST | 38 | リセット |
| LCD BL | 14 | バックライト PWM（LEDC, アクティブ High） |
| BOOT ボタン | 0 | アクティブ Low（`INPUT_PULLUP`） |

LCD コントローラは **GC9107**（128×128 表示領域 / 内部 GRAM 128×160、初期オフセット `LCD_OFFSET_Y = 32`）を標準としています。`firmware/src/lcd.c` には `rot 0..3` の 90° 回転に応じた `MADCTL` / オフセット計算を実装済みです。ST7789 フォールバックも `firmware/src/config.h` に用意しています。

## ファームウェアのビルド & 書き込み

PlatformIO Core（`framework = espidf`, `espressif32 @ 6.11.0`）を使用します。`firmware/` には `CMakeLists.txt` / `src/CMakeLists.txt` / `sdkconfig.defaults` も含まれており、ESP-IDF ネイティブ構成です。

```bash
# ビルド
pio run -d firmware

# 書き込み（systemd サービス稼働中の場合はポート解放のため先に停止）
sudo systemctl stop esp-macpro-monitor.service
pio run -d firmware -t upload --upload-port /dev/ttyACM0
sudo systemctl start esp-macpro-monitor.service
```

書き込み後、USB Serial/JTAG（`/dev/serial/by-id/usb-Espressif_*`、通常 `/dev/ttyACM0`）として認識されます。

## BOOT ボタン操作（3 段階）

| 押し時間 | 動作 | NVS 保存 |
| --- | --- | --- |
| 短押し（`< 0.7 秒`、離した時） | 表示ビュー切替（View 0〜3 を巡回） | なし |
| 中押し（`0.7〜2.0 秒未満`、離した時） | バックライト輝度切替（`100%` → `60%` → `25%`） | 保存あり（`ui_cfg` / `bl_idx`） |
| 長押し（`2.0 秒以上`、到達時に即時発動） | 画面を 90° 回転（`0°` / `90°` / `180°` / `270°`） | 保存あり（`ui_cfg` / `rot`） |

- 表示ビュー: View 0（Overview）、View 1（CPU & Temp Chart）、View 2（Fan & Thermal Chart）、View 3（Memory & Cores）
- 起動直後および 5 秒以上有効なデータを受信できない場合は、待機画面（`WAITING USB`）を表示します。
- 輝度・回転角度は NVS から起動時に読み込まれ、初回描画前に適用されます。

## ホストスクリプトの使い方

必要パッケージ: Python 3、`pyserial`

```bash
# 1回だけ JSON を出力して動作確認（シリアルは開かない）
python3 host/macpro_monitor.py --once

# シリアル送信せず標準出力にループ出力
python3 host/macpro_monitor.py --stdout

# USB シリアルへ送信（自動検出・1秒間隔）
python3 host/macpro_monitor.py

# ポート・間隔・ログ詳細を指定
python3 host/macpro_monitor.py --port /dev/ttyACM0 --interval 1.0 --verbose
```

シリアル切断時は指数バックオフ（最大 10 秒）で自動再接続します。

### テスト実行

```bash
python3 -m unittest discover -s host -v
```

### 送信プロトコル（NDJSON）

`115200` bps、1 行 1 サンプルのコンパクト JSON です。

```json
{"t":54.0,"tc":[51.0,52.0,53.0,54.0,52.0,51.0],"tg":43.3,"ta":26.8,"f":900,"fmin":900,"fmax":1900,"cpu":18.5,"mhz":3499,"mmin":1200,"mmax":3900,"mu":3.8,"mt":31.3,"mp":12.2,"su":0.0,"st":16.0,"up":12345}
```

MacPro6,1 固有の読み取り仕様:
- `coretemp` は `/sys/class/hwmon/hwmon*/name == "coretemp"` から動的に検出します。
- `applesmc` は `hwmon*` ではなく `/sys/devices/platform/applesmc.768/` 直下から直接読み取ります。
- GPU 温度（`TG0D`/`TG1D`）は `0 < ℃ <= 120` の最大値、環境温度（`TA0P`）は `0 < ℃ <= 80` を採用し、`-127` / `-53` / `-44` / `0` などの異常値を除外します。
- ファン上限・下限（`fmin`/`fmax`）は `/etc/mbpfan.conf` が読めればその設定値を優先し、なければ `applesmc` の `fan1_min` / `fan1_max` を使用します。

## systemd サービスの導入（起動時自動実行）

```bash
sudo cp host/esp-macpro-monitor.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now esp-macpro-monitor.service

# 状態・ログ確認
systemctl is-enabled esp-macpro-monitor.service
systemctl status esp-macpro-monitor.service
journalctl -u esp-macpro-monitor.service -f
```

## 3D プリントケース（`case/` — Rev 3b）

FreeCAD Python スクリプト（`case/generate_case.py`）で生成した、サポート不要の 2 パーツ・4 面摩擦嵌合ケースです。

### 主な仕様

- 外形寸法: `21.35 (W) × 25.94 (H) × 13.00 (D)` mm
- 肉厚: 前面 `1.0 mm` / 背面 `1.0 mm` / 4 側面 `1.5 mm`
- 内部キャビティ: 深さ **`11.00 mm`**（公差込み基準）、下部 FPC 逃がしのため `-Y` 方向へ `+1.50 mm` 拡張（`Y_TOP_INNER = +10.72 mm` 基準）
- 基板背面サポートレール（BackShell 側）: 左右から内向き `2.5 mm`、前面内壁から `7.0 mm`（`Z = 8.0 mm`）で基板背面を支持（中央 `13.35 mm` は完全オープン）
- 嵌合方式: 4 側面ハーフウォール摩擦嵌合（`OVERLAP_D = 3.0 mm`、`FRICTION_CLR = 0.00 mm` ゼロクリアランス、先端リードイン面取り付き）
- USB-C 開口: FrontShell 上側に背面まで抜ける直線挿入スロット（`W = 10.40 mm`、`Z = 2.5..12.0 mm`）＋ BackShell 側の埋め栓（組み立て時は `Z = 2.5..6.5 mm`）
- 側面ボタン: 左 `BOOT` / 右 `RST` に U 字スリットのたわみボタン（`Y = +7.22..+9.22 mm`, `Z = 2.8..6.2 mm`）＋ 内側 `0.65 mm` 挿入逃げ溝（`Z = 2.8..12.0 mm`）

### 同梱ファイル（Git 追跡対象）

- `case/generate_case.py`: パラメータ定義・生成スクリプト
- `case/esp32_s3_085_case.FCStd`: FreeCAD アセンブリファイル（`FrontShell`, `BackShell`, 非表示の `ESP32_Module_Ref`）
- `case/esp32_s3_085_front.step` / `case/esp32_s3_085_back.step`: STEP データ
- `case/esp32_s3_085_front.stl` / `case/esp32_s3_085_back.stl`: プリント用 STL データ
- `case/esp32_s3_085_back.3mf`: 背面パーツ 3MF データ

### プリント向き & 嵌合の微調整

- **FrontShell**: 前面（`Z = 0`）を下にしてベッドに接地（サポート不要）
- **BackShell**: 背面（`Z = 13`）を下にしてベッドに接地（サポート不要）
- 嵌合の強さは `case/generate_case.py` 先頭の `FRICTION_CLR`（現在 `0.00 mm`）で **BackShell 側のみ** 調整できます。さらに硬く圧入したい場合は `-0.05` などを指定して再生成してください。

## トラブルシューティング

### LCD の色味・反転・表示ズレ・画面が真っ黒な場合

`firmware/src/config.h` のマクロを調整し、`pio run -d firmware -t upload` で再ビルド・再書き込みしてください。

- `LCD_INVERT`: 色が反転している場合に `0` / `1` を切り替え
- `LCD_RGB_ORDER`: 赤と青が逆転している場合に `0` / `1` を切り替え
- `LCD_OFFSET_X` / `LCD_OFFSET_Y`: 表示位置ズレの調整（GC9107 の標準は `0` / `32`）
- `USE_ST7789_FALLBACK`: GC9107 で表示されない場合に `1` へ変更

### USB シリアルポートを開けない（Permission denied）

ユーザーを `dialout` グループに追加し、再ログインしてください。

```bash
sudo usermod -aG dialout "$USER"
```

接続先の確認:

```bash
ls -la /dev/serial/by-id/usb-Espressif_*
```
