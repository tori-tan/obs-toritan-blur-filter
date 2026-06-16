# ぼかし／モザイク フィルタ for OBS

OBS Studio 用の、単一フィルタ型 **ぼかし・モザイク リアルタイムエフェクト**。映像ソースにフィルタを 1 つ
追加するだけで、ぼかしや各種モザイク（四角・三角・六角・水晶・ドット）を適用できます。任意のマスク領域で
画面の一部だけにかけることもできます。GPU 処理でリアルタイム動作します。

- 作者: **@toritan**
- 対応: **Windows**（OBS 31.1.1 でビルド、OBS 30.0 以降で動作）
- 想定入力: フルHD（1920×1080）まで
- 英語版 README: [README_en.md](README_en.md)
- 仕様: [docs/SPECIFICATION.md](docs/SPECIFICATION.md)

## 機能

単一フィルタ「ぼかし／モザイク フィルタ」で、先頭の**エフェクト種別**から 1 つを選んで使います。

| 種別 | 内容 |
|------|------|
| ぼかし（ガウス） | 通常のガウスぼかし（大半径でも滑らか） |
| ぼかし（線） | 移動ぼかし。**角度**指定可 |
| モザイク（四角） | 通常の四角モザイク |
| モザイク（三角） | 正三角形タイル |
| モザイク（六角） | 六角形タイル |
| モザイク（水晶） | ランダムなステンドグラス風（Voronoi）。**ランダム度**調整可 |
| ドット | カラーハーフトーン風のドット化。**角度**・**背景色**指定可 |

- **基本**: 大きさ／縦横比（基準0の対称スライダ）／適応値（0=元絵〜1=加工後）。
- **色調補正**（加工後にかかる）: 明るさ／コントラスト／彩度／色相／ガンマ。
- **マスク**: 丸・四角のオブジェクト（最大 16、追加／削除）で対象領域を作成。全域反転、マスクの一括ぼかし、
  マスクの可視化に対応。マスク内だけにエフェクト＋色調補正がかかります。

## 使い方

1. ソースを右クリック →「**フィルタ**」
2. 「**エフェクトフィルタ**」の「**+**」→「**ぼかし／モザイク フィルタ**」を追加
3. **エフェクト種別**を選び、**大きさ**などを調整

### マスクで一部だけにかける

1. 「**マスク**」の「**マスクを有効化**」を ON
2. 全体にかけたくない場合は「**全域を未対象にする（反転）**」を ON にし、**マスクオブジェクト**で対象領域を足す
3. 各オブジェクトで**形状**（丸／四角）・**モード**（追加／削除）・位置（左上 XY）・幅・高さを指定
4. 「**マスクを表示**」で領域を白黒で確認（調整後は OFF に）
5. 「**マスクのぼかし**」で境界をぼかせます

## ビルド & 導入（Windows）

Visual Studio 17 2022 と CMake が必要です。リポジトリ直上の `build.bat` でも、以下の手動手順でもビルドできます。

```bat
cmake -S . -B build_x64 -G "Visual Studio 17 2022" -A x64 -DENABLE_FRONTEND_API=OFF -DENABLE_QT=OFF
cmake --build build_x64 --config RelWithDebInfo
cmake --install build_x64 --prefix release --config RelWithDebInfo
```

ビルドした DLL と `data/` を OBS のインストール先へ配置します（管理者 PowerShell）。

```powershell
$rel = "release\obs-toritan-blur-filter"
Copy-Item "$rel\bin\64bit\obs-toritan-blur-filter.dll" "C:\Program Files\obs-studio\obs-plugins\64bit\" -Force
New-Item -ItemType Directory -Force "C:\Program Files\obs-studio\data\obs-plugins\obs-toritan-blur-filter" | Out-Null
Copy-Item "$rel\data\*" "C:\Program Files\obs-studio\data\obs-plugins\obs-toritan-blur-filter\" -Recurse -Force
```

> **注意**:
> - OBS（Windows）はプラグインを OBS インストール先から読み込みます（`%APPDATA%\obs-studio\plugins\` は走査されません）。
> - `data/effects/blur.effect` は **DLL とは別のデータファイル**です。更新時は DLL と一緒に必ずコピーしてください。
> - OBS は**フィルタ生成時にしかエフェクトを読み込みません**。差し替え後は **OBS を再起動**するか、フィルタを付け直してください。
> - DLL のコピーは OBS 起動中だと失敗します（ファイルロック）。**OBS を終了してから**コピーしてください。

## 構成

```
src/plugin-main.c        モジュールエントリ（フィルタ登録）
src/blur-filter.c/.h     obs_source_info：ライフサイクル / 描画パイプライン / UI / マスク
src/blur-params.c/.h     パラメータ定義テーブル（既定値・UI を駆動）
data/effects/blur.effect シェーダ（種別別 + マスク + 合成 + 色調補正の各 technique）
data/locale/*.ini        UI 文言（ja-JP / en-US）
```

描画は GPU 処理です（加工 → マスク生成／ぼかし → 色調補正 → 元画像と合成）。詳細は仕様書 §5・§7 を参照。

## ライセンス

GPL-2.0-or-later（`LICENSE` 参照）。

## 免責

個人が趣味で制作したものです。**無保証・サポート対応なし**（issue/要望に応じられないことがあります）。自己責任でご利用ください。
