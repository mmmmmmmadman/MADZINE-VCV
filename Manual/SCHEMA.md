# Manual YAML Schema

單一真相來源。每個模組一個 `modules_yaml/{slug}.yaml`，取代原本的 TSV + JSON 雙軌。

## 檔案位置

```
Manual/
  modules_yaml/
    WeiiiDocumenta.yaml      # slug 為檔名
    ...
  generate.py                # YAML → src/ManualHelpData.hpp
  verify.py / verify_cpp.py  # 驗證 yaml 與程式參數名一致
```

## Schema

```yaml
slug: WeiiiDocumenta            # 與 plugin.json slug 一致
name: weiii documenta           # 顯示名稱
hp: 12                          # HP 寬度（數字）
wide: false                     # 是否寬卡
alt: "weiii documenta - 12HP sampler"  # <img alt>

description:                    # 短描述（卡片 + 模組簡介）
  en: "Recording sampler..."
  zh: "錄音 Sampler..."
  ja: "ノーインプット..."

features:                       # 卡片 feature list
  en:
    - "Stereo recording sampler with 60s buffer"
    - "Real-time transient slicing"
  zh: [...]
  ja: [...]

manual:                         # 長說明（原供 HTML 說明書；現為官網手動同步的來源）
  en:
    - heading: "Overview"
      html: |
        <p>Recording sampler with chaotic...</p>
    - heading: "Recording and Slicing"
      list:
        - "<b>REC</b>: Toggle recording..."
        - "<b>Transient Detection</b>: Triggers..."
  zh: [...]
  ja: [...]

controls:                       # 參數/輸入/輸出（hover tooltip 用）
  - name: "Slice Scan"          # 與 configParam 的 name 完全一致
    type: param                 # param | input | output
    desc:
      en: "Scan position through recorded slices (0-100%). CV modulatable."
      zh: "Slice 掃描位置（0-100%）。可 CV 調變。"
      ja: "スライススキャン位置（0-100%）。CVモジュレート可能。"
  - name: "Audio L"
    type: input
    desc: {...}
```

## Generator 輸出

### 1. `src/ManualHelpData.hpp`（VCV tooltip）

從 `description` + `controls` 生成。格式不變，與現有消費端 `Manual.cpp` 相容。

generate.py 目前只產生上面這一個檔。

### VCV 內附 HTML 說明書（已停用）

原 `Manual/madzine_modules_compact_v{N}.html` 已不再產生。

### `madzine-website/modules.html`（官網，手動維護）

不由 generate.py 產生。yaml 改動需手動同步到官網三語 i18n 鍵，改完以 `node --check` 驗證 script。

## 配色（OKLCH）

```
主色     oklch(0.65 0.06 295)   低彩度紫
背景 1   oklch(0.22 0.005 265)
背景 2   oklch(0.20 0.005 265)
邊框     oklch(0.30 0.008 265)
文字主   oklch(0.93 0.01 80)
文字副   oklch(0.83 0.015 80)
```

禁止 `#ff6b9d` / `#FFC800` 等直接鮮豔色。

## 三語規則

- `zh` 為主（繁體中文，使用者維護）
- `en` / `ja` 由 Claude Code 從 zh 翻譯
- 空欄位 fallback 到 zh
- 專有名詞保留英文：Euclidean、Clock、CV、Envelope、Pattern
- 數學公式用自然語言描述，不嵌 `<code>` 公式

## 工作流程

```bash
# 編輯 YAML
vim Manual/modules_yaml/WeiiiDocumenta.yaml

# 生成 src/ManualHelpData.hpp
python3 Manual/generate.py

# 驗證
python3 Manual/verify.py

# 編譯 + 安裝
RACK_DIR=/Users/madzine/MADZINE/Documents/Tools/Rack-SDK make -j8 install
```

## Migration（已完成，僅留紀錄）

一次性：`migrate_to_yaml.py`（已執行完畢，程式已於 2026-12-09 刪除，需要時從 git 歷史取回）
- 讀 `src/ManualHelpData.hpp`（controls 來源）
- 讀 `Manual/modules/*.json`（manual HTML 來源）
- 合併輸出到 yaml（現位於 `Manual/modules_yaml/`）
- 舊 TSV/JSON 改到 `Manual/_archive/`

## 優先順序

1. Phase C：schema + generator + migration + OKLCH template
2. Phase B：按空白嚴重度分批 agent 審計補齊 YAML 內容
