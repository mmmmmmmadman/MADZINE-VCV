# 現況（2026-12-10，最新；以下各段若與本段衝突以本段為準）

- VCV Library 送審中的版本：2.8.0，SHA 979caf7a5c929ad0153f9c540fa80fef65e75a72。使用者裁示：之後的修改先不重新送審。
- 送審後的修改（已編譯安裝、已 commit + push，未在 Rack 實機聽過）：
  - Quanti2er 上下行預設 Arabic Hijaz 移除（下行降 25 音分查無文獻）。剩 Turkish Rast、Miyako-bushi 兩組。舊存檔自帶數值，不受影響。
  - Makam Segah 第四音改 22 commas（F −1.89；Özkan, TDV 36: 305 的 Segâh beşlisi S T K T）。
  - Yo 第二音改 10/9（D −17.60；上原《俗楽旋律考》p.107）。
  - Ryukyu 改用鶏冠井・森下 2021 首里節歌唱實測（E −20.51、F −4.28、G −3.11、B −30.13；D 無實測用 0）。用歌唱而非三線、D 用 0 是 Claude 的決定，已告知使用者，使用者未表示意見。
  - Pelog 改 Kunst normalised pelog 0 120 270 540 670 785 950（A♭ −15、B♭ −50）。
  - Uni Rhythm 說明書補：GROOVE 第 3 聲只用內建合成，MIX 100% 無聲。
  - 論文 2.0 已同步上列全部，參考文獻到 [77]，附錄 C.4 列第 6 輪核對範圍。
- 官網 modules.html 已同步（上下行 2 種、Uni Rhythm MIX 補充），已 commit + push。
- 強規則（使用者 2026-12-10）：沒有文獻背景的功能要拿掉。In Scale 與都節上行 9/5 有出處（上原），不動。
- GitHub issue #6–#10：使用者裁示不回覆、不關閉。
- Ellen Ripley / Ovomorph 殘響維持原版，禁再提議改。
- 仍查無：Hijaz 下行降 25 音分；琉球音階的比例；Kunst 原書頁碼與整頁影像未核對。

---

# Quanti2er 微分音修正：交接（2026-12-08）（舊，待辦已由上段取代）

工作目錄：/Users/madzine/MADZINE/Documents/VCV_MM/MADZINE-VCV（非 git repo 根？以 git -C 實測為準）
官網：/Users/madzine/MADZINE/Documents/madzine-website（git repo，最近 commit e3f57be）

## 已完成（已編譯並安裝進 Rack，未 commit）
- 程式：src/Microtuning/MicrotunePresets.hpp、src/Quantizer.cpp
  - 全部預設以 C 為主音；16 組音階遮罩修正（Blues、Arabic (Hijaz)、Japanese (In)、Whole Tone）
  - 上下行預設自動切遮罩；換音階／開關音符／拖曳或雙擊滑桿會離開上下行模式並補值（上行超 ±50 用下行，下行也超出則保持原值）；隨機化只關模式
  - 第 3 輪：土耳其 Rast 第七音 48/44 commas（B 鍵 −13.21／下行 −103.77）；土耳其 Segah G +1.89；波斯 Segah 以 E-koron 為 C（D E G A B 鍵 −50，配 Major）
- 論文 src/Microtuning/Microtuning_Research_Paper.md：2.0 版，參考文獻 [1]–[70]，附錄 C 查無依據清單
- 研究資料 ethnic-quantizer-research-data.md：各處校正附註記
- 舊版三語論文 src/Microtuning/docs/Microtuning_Paper_{TW,JP,EN}.txt：開頭加註已由 2.0 取代，明確錯誤已改
- 說明書 Manual/modules_yaml/Quantizer.yaml（三語）；src/ManualHelpData.hpp 由 Manual/generate.py 產生（CLAUDE.md 舊指令已過時）
- 官網 modules.html：Quanti2er 區段、微分音快速參考卡、三語 i18n 已改；備份 /private/tmp/claude-501/-Users-madzine/cd528d32-1b42-42fd-9693-cd23257bfb14/scratchpad/modules.html.bak（暫存，可能已消失）

## 待辦
1. 官網上線：同檔另有先前未上線的 Load WAV 說明（非本次改動），使用者尚未決定是否一起公開。決定後 git -C 官網 commit + push。
2. VCV 專案 commit（使用者未下令）。
3. 論文仍缺：[64] DergiPark 論文作者／篇名、[62] hmt 作者網址、[58] Garzoli 頁碼、[32] Powers 卷頁、[38][39] 頁碼、[49] 迄頁；TDV Segâh／Hicaz 兩頁未實際開頁核對。
4. 仍查無出處：Hijaz 下行降 25 音分、Pelog 數值（第四音 540 與研究資料 550–570 不符）、都節上行用小七度。

---

# UniRhythm 兩模組照 UR AU 移植 + theKICK + Launchpad：交接（2026-12-08）

強規則：照 UR AU 直接做、UR 沒有就拿掉，不逐項問（memory feedback_honki_drum_follow_ur_default.md）。不啟動 Rack、不截圖。commit / push 只在使用者下令；commit 只加自己的檔，禁 add -A / stash / checkout。

## 已完成（已編譯安裝，未 commit）
- Launchpad 右鍵 Load WAV（src/Launchpad.cpp）。
- UniversalRhythm.cpp、UniRhythm.cpp 照 AU：爵士移除（9 風格，舊 index 6→0、7/8/9→6/7/8）；HUMANIZE、ARTICULATION、FILL 輸入孔不上面板（enum 保留）；LENGTH = 一小節切 1–16（舊值 >16 當 16）；GHOST 旋鈕在原 HUMAN 位置 x=210，ACCENT 在 x=375、SPREAD 移到 x=418；新檔 src/URPhraseEngine.hpp（AU 樂句引擎照抄）、src/URVcvPlayback.hpp。原檔備份在 /private/tmp/claude-501/-Users-madzine/f6de534f-acb9-4430-9b22-732753f7f84a/scratchpad/（UniversalRhythm.orig.cpp、UniRhythm.orig.cpp，暫存可能消失）。
- theKICK.cpp：SWEEP→Pitch Env Amt（聲音不變）；BEND→Pitch Env Decay 毫秒、越大越長；舊 BEND 存檔載入前換算 15/b ms；面板標籤兩行「PITCH ENV / AMT」「PITCH ENV / DECAY」；yaml 三語已改。

## 進行中（本 session 背景 agent，若中斷需重做）
1. （已完成、已安裝）theKICK Pitch Env Decay 範圍 3.75 ms–5 s、旋鈕正中 = 80 ms、預設 17.05 ms、CV 每 V = 行程 0.1；存旋鈕位置，版本鍵 2。
2. （已完成、已安裝）theKICK Pitch Env Amt 改模組合成器做法：0–10 V 包絡 × 衰減器 0–100%，1 V/Oct 指數推音高（使用者裁示全改指數），頻率上限 0.45 × 處理取樣率，預設 ≈27%，版本鍵 3 換算舊 Hz 存檔；yaml 三語含 ACCENT 實際作用已更正。
3. （已完成）UniRhythm 兩模組說明書 yaml + 官網四處改寫。
4. （已完成、已安裝）UniRhythm 的 groove 力度樣板照 AU 拿掉；說明書與官網句子已刪。
5. （已完成、已安裝）theKICK Pitch Env Amt 改正負 -100%–+100%（中間 0，下行最低 1 Hz）；輸出改峰值 ±10V（乘數 10、拿掉 2x 模式多乘的 2），超過 ±10V 硬削（使用者裁示，AM 模式會到）；說明書三語已改、技術規格 FM Mode 重複條已刪。
6. （已完成）官網 theKICK 說明已同步最新 yaml（三語、node --check 通過），未上傳。
7. （已完成、已安裝、未聽）theKICK 調變照 AU 搬：SAMPLE→MOD AMT；新增 RATIO（0.25–16x，CV 1V/Oct）、MOD DECAY（5–2000 ms，CV 每 V 100 ms），enum 尾端；PM/RM/AM/SYNC 照 AU（SYNC=調變振盪器 PITCH×RATIO 每圈縮放載波相位）；LOAD WAV／Mode／Waveform Points（Whole file 預設、256–4096，照 HONKI）移右鍵；版本鍵 4（舊 patch MOD DECAY=舊 PITCH ENV DECAY ms、RATIO=1）。面板 vcv-layout 重排：第 1 列 PITCH/RATIO/MOD DECAY，mode 燈不上面板。yaml 三語已改；官網 theKICK 尚未同步這次調變改動。
8. （已完成、已安裝、未聽）MODULATION OSC 照 AU：表長 2048、點數 256–4096 預設 2048（Whole file 已拿掉）、切段照 tk_table_from_source；原始 wav 存 patch storage（JSON 另存 2048 表＋檔名供 preset/複製貼上）；版本鍵 5（舊 1024 表當原始取樣）；右鍵選單 Load/Clear Modulation OSC、Modulation OSC Points。
9. （已完成、已安裝、未聽，2026-12-09）PITCH ENV DECAY 與 MOD DECAY 同曲線 3.75 / 80（正中）/ 500 ms，存旋鈕位置、CV 每 V 行程 0.1；VCA DECAY 不動（最長 1000 ms）；版本鍵 6，舊值依毫秒換算、超過 500 夾住；yaml 三語已改。
10. （已完成、已安裝、未在 Rack 看過，2026-12-09）theKICK 改名 PITCH ENV AMT→FREQ AMT、PITCH ENV DECAY→F. DECAY、MOD DECAY→M. DECAY、TONE→LPF（只改顯示名）；面板改 12HP 採設計稿 R1：MAIN / MOD / OUTPUT 三列，區名字樣在旋鈕與 CV 孔之間，OUTPUT 列 DRIVE、FEEDBACK、LPF、DECAY；yaml 三語已改（DRIVE 條標題仍叫 FOLD）；官網未同步。（已被第 11 項 16HP 取代）
11. （已完成、已安裝、未在 Rack 看過，2026-12-09）theKICK 改 16HP：最上方波形顯示（照 AU 預覽：旋鈕值離線算一下 kick、背景執行緒照 Bogaudio 寫法、latest-only；粉紅描線已依使用者裁示刪除，改為觸發時白色播放位置線）；DSP 抽成獨立引擎，抽取前後 bit-identical 已驗證；佈局第二版：動畫區標題下全寬、左 12HP 區各列內部照 12HP 版（三列整體下移收緊）、CV 孔全部在右側兩直排逐列左右交替、白色區蓋滿 243.84、TRIG/ACCENT/OUT 在三等分中心 Y=343；說明書已同步；FREQ AMT 雙擊歸 0、初始約 27%。預覽橘、描線粉紅為暫定配色。12HP 最終版備份 scratchpad/theKICK.cpp.12hp_final。設計稿網頁已刪。
12. （已完成、已安裝、未在 Rack 看過，2026-12-09）theKICK 照 AU 同步（引言 theKICK-AU/HANDOFF_VCV_SYNC.md）：模式 PM/RM/EXP FM/SYNC（版本鍵 7、舊 AM→RM）、M. DECAY 5/80/500 ms、旋鈕 10 ms 平滑、觸發示波器式顯示＋ZOOM 細條（播放線已刪）；白色區改標準（標籤 7pt 粉紅 Y=336、孔 Y=362，規範文件與 CLAUDE.md 已更正）；PITCH 改名 FREQ、PITCH 下方 Hz 顯示與輸入刪除；顯示區加高 89.1、其餘下移 8.6；右側 CV 兩排 X 183.3 / 219.3；說明書三語已同步；官網未同步。後續：左側旋鈕區左右等距重排；模式與調變 WAV 載入／清除改為波形框上緣兩個下拉選單（右鍵選單已移除這些項目）；ZOOM 雙擊只在細條上生效（照 AU）。
- 已知現況（未改）：Uni Rhythm 第 2 聲沒有外部輸入孔，MIX 100% 時第 2 聲打擊無聲。

## 待辦
- （已完成 2026-12-09）官網 modules.html 已 commit + push（6b537f9）。

---

# v2.8.0 送審（2026-12-09）

- 已 commit + push：ddc93ee（全部累積改動）、839334b（版本號 2.8.0）、24dd1e2（plugin.json Universal Rhythm 9 風格、theKICK 介紹）。送審 SHA = 24dd1e2c0488bbf4b632152b79b00aebb3c54fe7，送審內文已給使用者貼到 VCV Library 送審串。
- 本機已裝 cppcheck 與 LLVM clang-tidy（brew）。檢查腳本在 tools/static_analysis/（run_cppcheck.sh、tidy.py、check_manifest.py）。送審前跑結果：cppcheck 只剩 Rack SDK glew.h 一則（非本專案）；clang-tidy clang-analyzer-* 乾淨。審查端實際設定未取得，不保證完全一致。
- 本輪修：struct 成員預設值（ExpandedHit、KotekanPair、KotekanDefinition、RoleLanes、FillCtx）、URPhraseEngine strcpy→memcpy、Obserfour/Observer/Pyramid/QQ/Runshow widget 指標 = nullptr、TWNC2 std::rand→random::uniform、刪除未註冊的 FFTComp（FFTComp.cpp、FFTCompDSP.hpp、MaskingModel.hpp、ERBGrouping.hpp、SPECTRAL_V2_DESIGN.md，git 可救回）。
- GitHub issue：#6 面板載入失敗＝舊檔名問題，現況全部面板檔都在；#7 換風格聲音種類錯＝舊版 applySynthModifiers 在 lastStyles 更新前呼叫，現版 cacheRolePreset 先設 soundStyles 再套，已修（讀碼判斷未實聽）。兩則都未關閉、未回覆。#10 靜態分析也未關閉。
- 2.8.0 所有改動都未在 Rack 實機聽過/看過。

## 建置
RACK_DIR=/Users/madzine/MADZINE/Documents/Tools/Rack-SDK make -j8 install（在工作目錄執行；舊 ~/Documents 路徑會失敗）
