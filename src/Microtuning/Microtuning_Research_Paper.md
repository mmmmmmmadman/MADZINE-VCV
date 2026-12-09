# 世界微分音系統研究
## Microtuning Systems of the World: A Technical Analysis for Digital Implementation

**作者：MADZINE**
**日期：2026-12**
**版本：2.0**

---

## 摘要 Abstract

本論文整理世界各地傳統音樂中的微分音（microtuning）系統，說明其音程結構與文化背景，並逐一對照 MADZINE VCV Rack Quantizer 模組的實作數值。Quantizer 目前內建 28 組微分音預設、3 組上下行預設與 16 組音階遮罩，全部以 C 為主音。本文每個數值標註出處或算法；查不到出處的項目明寫「查無依據」，並在附錄 C 彙整。

版本 1.0（2024-12）是實作前的規劃文件，其中「兩個八度」與「預設值建議」的段落與現行程式不符。版本 2.0 改為描述實作現況，並修正 1.0 的錯誤數值。

---

## 目錄

1. [導論](#1-導論)
2. [方法](#2-方法)
3. [西方調音系統](#3-西方調音系統)
4. [中東音階系統](#4-中東音階系統)
5. [南亞音階系統](#5-南亞音階系統)
6. [東亞音階系統](#6-東亞音階系統)
7. [東南亞音階系統](#7-東南亞音階系統)
8. [音階遮罩](#8-音階遮罩)
9. [C 主音總表](#9-c-主音總表)
10. [技術實現](#10-技術實現)
11. [限制](#11-限制)
12. [結論與實作現況](#12-結論與實作現況)
13. [參考文獻](#13-參考文獻)
- [附錄 A：完整微分音數據表](#附錄-a完整微分音數據表)
- [附錄 B：程式現值](#附錄-b程式現值)
- [附錄 C：查無依據項目](#附錄-c查無依據項目)

---

## 1. 導論

### 1.1 什麼是微分音？

微分音（Microtone）指的是小於西方十二平均律（12-TET）半音（100 音分/cents）的音程。在世界各地的傳統音樂中，許多文化發展出獨特的音階系統，其音程並不符合西方標準。

### 1.2 音分（Cents）系統

音分是測量音程的對數單位：
- 1 八度 = 1200 cents
- 1 半音（12-TET）= 100 cents
- 1 音分 = 1/100 半音

公式見 2.1 節。

### 1.3 研究目的

1. 整理世界主要微分音系統的音程結構
2. 記錄每組 Quantizer 預設的數值、算法與出處
3. 說明 12 鍵加微調架構能表現與不能表現的部分

### 1.4 與 1.0 版的主要差異

- 1.0 版以「是否需要兩個八度」分類各系統。程式最後的做法是：24 支滑桿涵蓋兩個八度，但所有預設在兩個八度寫入相同數值；方向差異由獨立的上下行預設處理（第 10 節）。
- 1.0 版 7.3 節與附錄 B 的建議值（Turkish Rast E+8/B+8/F♯−100、Bayati A−50、Shruti 陣列）與該文自身資料矛盾，已改為程式現值。
- 錯誤數值修正：Bayati 第六音 850 改為 800；Rast 第三音上下行 ±1 comma 查無依據已刪除；其餘見各節「修正說明」。

---

## 2. 方法

### 2.1 音分公式

```
cents = 1200 × log₂(f₂ / f₁)
```

比例換算例：3/2 = 701.96 cents；5/4 = 386.31 cents；9/8 = 203.91 cents。

### 2.2 偏移公式

Quantizer 每個鍵位（C=0、C♯=1 … B=11）有一個微調偏移值。

```
偏移 = 目標音分 − 100 × 鍵位
```

例：純律大三度 5/4 = 386.31 cents，放在 E 鍵（鍵位 4），偏移 = 386.31 − 400 = −13.69。

滑桿範圍為 −50 到 +50 cents（Quantizer.cpp configParam）。

### 2.3 53-TET 與 comma 對照表

土耳其系統以 53 等分律近似 [1][12][13]：

```
1 comma = 1200 / 53 = 22.6415 cents
```

| Commas | Cents | 最近鍵位 | 偏移 |
|--------|-------|----------|------|
| 1 | 22.64 | C | +22.64 |
| 4 | 90.57 | C♯ | −9.43 |
| 5 | 113.21 | C♯ | +13.21 |
| 8 | 181.13 | D | −18.87 |
| 9 | 203.77 | D | +3.77 |
| 12 | 271.70 | D♯ | −28.30 |
| 13 | 294.34 | D♯ | −5.66 |
| 14 | 316.98 | D♯ | +16.98 |
| 17 | 384.91 | E | −15.09 |
| 18 | 407.55 | E | +7.55 |
| 22 | 498.11 | F | −1.89 |
| 23 | 520.75 | F | +20.75 |
| 31 | 701.89 | G | +1.89 |
| 40 | 905.66 | A | +5.66 |
| 44 | 996.23 | A♯ | −3.77 |
| 48 | 1086.79 | B | −13.21 |
| 49 | 1109.43 | B | +9.43 |

（以上數值由 2.1、2.2 公式計算。）

相對 Rast 音（G = 31 commas）：44 為 Acem、48 為 Eviç、49 為 Mâhûr（未降的 F♯）[12]。Makam Rast 第七音上行用 48（Eviç），下行用 44（Acem）；上下行預設的下行值不走最近鍵，44 commas 由 B 鍵發出，偏移 −103.77（10.3 節）。49 只用於標明 Mâhûr，程式沒有使用。

### 2.4 24-TET 半降音

阿拉伯音樂以 24 等分律為記譜慣例，四分音 = 50 cents [1]。半降音（½♭）在程式中寫成該鍵 −50。例：E½♭ = 350 cents，放 E 鍵，偏移 −50。波斯 koron 在程式中同樣以 −50 表示（4.3 節說明此為近似）。

### 2.5 移調到 C 的規則

所有預設以 C 為主音（MicrotunePresets.hpp 第 9 行註解）。文獻中以 D、G、E、A 為主音的例子，保留各音相對主音的音分，主音移到 C 鍵後重新計算偏移。例：

- Bayati 原寫在 D：D E½♭ F G A B♭ C，相對音分 0 150 300 500 700 800 1000，移到 C 為 C D½♭ E♭ F G A♭ B♭。
- Turkish Rast 原寫在 G：commas 0 9 17 22 31 40 48，移到 C 為 C D E F G A B 各加 comma 偏移。
- 都節原寫在 E（上原說法），移到 C 為 C D♭ F G A♭。

### 2.6 最近鍵指派規則

每個目標音分指派給最近的鍵位，偏移落在 ±50 內：

```
鍵位 = round(目標音分 / 100)
偏移 = 目標音分 − 100 × 鍵位
```

例：
- Thai 第三音 342.86 cents：距 D♯（300）42.86、距 E（400）57.14，指派 D♯，偏移 +42.86。
- Thai 第六音 857.14 cents：指派 A，偏移 −42.86。
- Slendro 第三音 480 cents：指派 F，偏移 −20。
- Pelog 第四音 540 cents：指派 F，偏移 +40。

剛好落在兩鍵正中間（偏移 ±50）時，依音名決定：
- Rast E½♭ 350 cents：音名屬 E，指派 E 鍵 −50（不是 D♯ +50）。
- Pelog 第七音 1050 cents：程式註解音名為 B♭，指派 A♯ 鍵 +50。
- Quarter-tone 黑鍵：設計為白鍵維持 12-TET、黑鍵為其上方四分音，因此 150 cents 寫成 C♯ +50。

例外：上下行預設刻意使用超過 ±50 的值，把某鍵移到另一個音（10.3 節）。

### 2.7 引用標記

方括號數字對應第 13 節參考文獻。[1] 是本專案研究資料 ethnic-quantizer-research-data.md，[2] 是本專案程式。研究資料本身只在文末列總書目，未逐項標註出處；引用 [1] 的數值，其原始出處以研究資料文末書目為範圍，無法再追溯到單一文獻。

---

## 3. 西方調音系統

### 3.1 十二平均律 (12-TET / Equal Temperament)

八度等分為 12 個半音。頻率比 = 2^(n/12)。

| 音符 | Cents | 頻率比 |
|------|-------|--------|
| C | 0 | 1.0000 |
| C# | 100 | 1.0595 |
| D | 200 | 1.1225 |
| D# | 300 | 1.1892 |
| E | 400 | 1.2599 |
| F | 500 | 1.3348 |
| F# | 600 | 1.4142 |
| G | 700 | 1.4983 |
| G# | 800 | 1.5874 |
| A | 900 | 1.6818 |
| A# | 1000 | 1.7818 |
| B | 1100 | 1.8877 |

**程式**：預設 0，全部偏移 0。

### 3.2 純律 (Just Intonation)

5-limit 整數比。比例與音分見附錄 A.1（以 2.1 公式計算）。

**程式**：預設 1，偏移 0, +11.73, +3.91, +15.64, −13.69, −1.96, −9.78, +1.96, +13.69, −15.64, +17.60, −11.73。

### 3.3 畢達哥拉斯調音 (Pythagorean Tuning)

以純五度 3/2 上下堆疊。12 個純五度比 7 個八度多出畢氏音差 3^12/2^19 = 23.46 cents。比例見附錄 A.2。

**程式**：預設 2。D♯、F、A♯ 取下疊（32/27、4/3、16/9），其餘取上疊。與 6.1.7 節 Gagaku（全部上疊）不同。

### 3.4 四分音 (Quarter-tone / 24-TET)

八度等分為 24 份，每份 50 cents。

**程式**：預設 3。12 鍵只能放 12 個音，因此設計為白鍵維持 12-TET（0 200 400 500 700 900 1100），黑鍵改為其上方四分音（150 350 650 850 1050），偏移為黑鍵 +50。24 音中另外 12 個（50、250 等）無法同時取得。

---

## 4. 中東音階系統

### 4.1 阿拉伯 Maqam 系統

#### 4.1.1 概述

Maqam（複數 Maqamat）是阿拉伯音樂的調式系統。24-TET 只是記譜慣例，實際音高依旋律與前後音而有變化 [1][3]。Maqam 由三到五音的音組（jins，複數 ajnas）組成；Maqam World 原句："The Jins (plural Ajnas) is a maqam scale fragment of 3, 4 or 5 notes." [70]

1.0 版寫「24 個音符跨越兩個八度，從 Yakah（低 G）到 Ramal Tuti（高 G）」。兩個八度由 Yakah 起算有出處：英文維基 "Arab tone system" 列出 yakah、nawa、tuti 等音名，並寫 "A two octave range starting with yakah ... is used"（該條引 Touma 1996 pp.17–18, 24）[8][9]。「Ramal Tuti」這個音名：**查無依據**（[8] 只見 tuti；研究資料提到「理論上有 53 個音、實際只用 24 個」是土耳其系統 [1]，不是此處說法）。

#### 4.1.2 Maqam Rast

```
音符（C）：C  D  E½♭  F  G  A  B½♭  C
音分：     0  200  350  500  700  900  1050  1200
```

研究資料的範圍：D 200–204、E½♭ 350–360、A 900–906、B½♭ 1050–1060；研究資料記為上行下行無顯著差異 [1]。程式取 24-TET 記譜值。

第五級的上方 jins 有兩種：Upper Rast（上列音列，第七音 B½♭）或 Nahawand（第七音為 B♭）；Maqam World 原句："followed on the 5th degree by either Jins Upper Rast (with its tonic up on the 8th degree) or Jins Nahawand" [68]。程式只做 Upper Rast 這一種。

**程式**：預設 4，E −50、B −50。建議遮罩 Major。

#### 4.1.3 Maqam Bayati

```
音符（D）：D  E½♭  F  G  A  B♭  C  D
音分：     0  150  300  500  700  800  1000  1200
```

研究資料：E½♭ 約 140–150 [1]。

**修正說明**：1.0 版第六音寫 850，應為 800（B♭ 相對 D = 800）[1]。

**程式**：預設 5，移到 C 為 C D½♭ E♭ F G A♭ B♭，D −50。建議遮罩 Minor。

#### 4.1.4 Maqam Hijaz

```
音符（D）：D  E♭  F#  G  A  B♭  C  D
音分：     0  100  400  500  700  800  1000  1200
```

Jins Hijaz（D E♭ F♯ G）的音分見研究資料 [1]。研究資料只列下方四音組。上方 jins 有兩種，Maqam World 原句："followed by either Jins Nahawand or Jins Rast on the 4th degree" [66]：
- 第四級接 Jins Nahawand：G A B♭ C，即上列音列（移到 C 為 F G A♭ B♭）。
- 第四級接 Jins Rast：G A B½♭ C（移到 C 為 F G A½♭ B♭）。

程式只做第一種（全 12-TET）。

**程式**：預設 6，移到 C 為 C D♭ E F G A♭ B♭，全部 12-TET（偏移 0）。建議遮罩 Arabic (Hijaz)，與此音列相同。

**上下行**：研究資料寫「某些音在下行時降低約 25 cents」「第三音下行時可能降低至 −25 cents」[1]，研究資料未指出原始文獻：**原始出處查無**（2026-12 第 2 輪複查：只找到 [10] Maqam World "Jins Hijaz" 與 Ableton Tuning "Hijaz-2" 寫第三音偏低，兩者不分上下行，也沒有數值）。程式的上下行預設 Arabic Hijaz 依此實作：下行時 E 鍵 −25（10.4 節）。

#### 4.1.5 Maqam Saba

研究資料只列前四音 [1]：

```
音符（D）：D  E¼♭  F  G♭
音分：     0  ~140  ~300  ~395
```

研究資料稱 E¼♭ 為中性二度、G♭ 與 F 相距約 95 cents 小半音 [1]。

第五音以上：Maqam World 寫 Saba 在第三級疊上 Jins Hijaz，原句："overlapped by Jins Hijaz on the 3rd degree"，其後第六級接 Jins 'Ajam 或 Jins Nikriz [67]。以 D 為主音，第三級 F 上的 Jins Hijaz 為 F G♭ A B♭，移到 C 為 E♭ F♭ G A♭，即第五音 G、第六音 A♭；第六級 A♭ 上接 Jins 'Ajam 或 Nikriz，第七音為 B♭。

**程式**：預設 7，取 24-TET：C D½♭（150）E♭（300）F♭（400，即 E 鍵 0），D −50。程式註解另寫 G A♭ B♭，與 [67] 推得的第五至第七音相符；這三音程式未另設偏移（12-TET）。不建議遮罩（音列跨越 E 與 F♭ 同鍵的寫法，沒有對應的 12 音遮罩）。

#### 4.1.6 Maqam Nahawand

```
音符（D）：D  E  F  G  A  B♭  C(或 C♯)  D
音分：     0  200  300  500  700  800  1000(或 1100)  1200
```

可用 12-TET 演奏；第七音有兩種形式 [1]。研究資料原列的「上行用較低 A♭、下行用較高 A♭」已被標為查無依據 [1]，本文不採用。

**程式**：預設 8，移到 C 為 C D E♭ F G A♭ B♭，全部偏移 0。建議遮罩 Minor。第七音兩種形式沒有做成上下行預設。

#### 4.1.7 Maqam Kurd

```
音符（D）：D  E♭  F  G  A  B♭  C  D
音分：     0  100  300  500  700  800  1000  1200
```

等同 Phrygian，可用 12-TET 演奏 [1]。

**程式**：預設 9，移到 C 為 C D♭ E♭ F G A♭ B♭，全部偏移 0。建議遮罩 Phrygian。

#### 4.1.8 Maqam Sikah 與兩個八度

1.0 版寫 Sikah 上八度「可能使用不同的四分音位置」：**查無依據**。

**程式**：沒有 Sikah 預設。所有預設兩個八度數值相同。

### 4.2 土耳其 Makam 系統

#### 4.2.1 概述

53-TET，1 comma = 22.64 cents [1][12][13]。大全音 9 commas、bakiye 4 commas、küçük mücenneb 5 commas、純四度 22 commas、純五度 31 commas [1]。英文維基 "53 equal temperament" 的名稱表為 Bakiye 4、Küçük Mücennep 5、Büyük Mücennep 8、Tanini 9 commas [13]。「artık ikili」一詞只見於 [12]，[13] 的對應名稱寫作「Artık Aralık」。換算見 2.3 節。

#### 4.2.2 浮動音：Makam Rast

Makam Rast（G 主音），依 Arel-Ezgi-Uzdilek（AEU）53-TET 音程 9 8 5 9 9 8 5：

```
commas：0 9 17 22 31 40 48（上行）/ 44（下行）53
音名：  G A B C D E F#(Eviç)，下行 F(Acem)
```

英文維基 "Turkish makam" 音位表自中央 C 起算：Eviç 79、Acem 75、Mâhûr 80 commas；相對 Rast（G = 31）為 48、44、49 [12]。第七音 Eviç（48）下行時降 4 commas 成為 Acem（44）。英文維基 "Turkish makam" 原句："the leading tone is always flattened 4 commas to the note Acem" [12]。49 commas 為 Mâhûr，即未降的 F♯，不是 Rast 的第七音。上四音組上行為 Rast on D，下行為 Bûselik on D [1]。

**修正說明**：
- 1.0 版寫第三音「上行升約 1 comma、下行降約 1 comma」（B(+1)/B(−1)）：**查無依據**，已刪除。
- 研究資料 [1] 與本文 2026-12 第 2 輪以前的版本把第七音寫成 49 commas、下行 45 commas，相差 1 comma；依 AEU 音程與 [12] 音位表改為 48（Eviç）與 44（Acem）。

**程式**：預設 10（移到 C）：

| 音 | C | D | E | F | G | A | B |
|----|---|---|---|---|---|---|---|
| commas | 0 | 9 | 17 | 22 | 31 | 40 | 48 |
| 偏移 | 0 | +3.77 | −15.09 | −1.89 | +1.89 | +5.66 | −13.21 |

建議遮罩 Major。上下行預設 Turkish Rast：上行第七音 48 commas = 1086.79 cents（B 鍵 −13.21）；下行第七音 44 commas = 996.23 cents（約 B♭ −4），由 B 鍵發出，偏移 −103.77（10.3 節）。

#### 4.2.3 Seyir（旋律方向）

三種旋律方向：Çıkıcı（上行型）、İnici（下行型）、İnici-Çıkıcı（混合型）。1.0 版未註明出處；英文維基 "Turkish makam" 有 çıkıcı、inici、inici-çıkıcı 三分類 [12]。程式沒有實作 seyir。

#### 4.2.4 Makam Uşşak

Uşşak 四音組在研究資料中有 [9,5,8] 與 [8,5,9] 兩種寫法 [1]。程式採 Arel-Ezgi-Uzdilek（AEU）記譜的 [8,5,9]，第二音（Segah 音）取 8 commas。

研究資料另寫：Segah 變音記號通常代表降 1 comma，但在 Uşşak 中實務上要降 2–3 commas [1]。程式未採用實務值，維持 8 commas。

上方的 Bûselik 五音組未實作，A♭、B♭ 為 12-TET。

**程式**：預設 11，commas 0 8 13 22 31：C 0、D −18.87、E♭ −5.66、F −1.89、G +1.89。建議遮罩 Minor。

#### 4.2.5 Makam Hicaz

Hicaz 四音組有 [4,13,5] 與 [5,12,5] 兩說 [1]。程式採 [4,13,5]。

**程式**：預設 12，commas 0 4 17 22 31：C 0、D♭ −9.43、E −15.09、F −1.89、G +1.89。建議遮罩 Arabic (Hijaz)。

遮罩說明：Arabic (Hijaz) 遮罩的上方音列 A♭ B♭ 屬阿拉伯式（4.1.4）。土耳其 Hicaz 的上方為 Neva（第五音）上的 Rast 五音組，第六音為 A [65]，與 Arabic (Hijaz) 遮罩的 A♭ 不同；使用鍵 C D♭ E F G A B♭ 在 16 組遮罩中沒有完全對應。

#### 4.2.6 Makam Segah

Segâh 五音組為 0/5/14/23/31 commas（音程 5 9 9 8）[63][64]。此數值與以 Segah 音（Rast 音位 17 commas）為主音、往上取 Rast 音位 22、31、40、48 所得的相對值 5、14、23、31 相同。

研究資料另寫 Segâh 四音組為 [5,4,13] [1]，此結構第四音落在 22 commas，與 [63][64] 的 23 不同；[5,4,13] **查無外部依據**。

**程式**：預設 13，C 0、D♭ +13.21、E♭ +16.98、F +20.75、G +1.89（31 commas）；A♭ 以上為 12-TET。建議遮罩 Phrygian。

遮罩說明：Phrygian 的 B♭ 與傳統上方 Hicaz 四音組不符；上方 Hicaz 四音組的第七音約為 B −13.21（相對主音 48 commas），落在 B 鍵。使用鍵 C D♭ E♭ F G A♭ B 在 16 組遮罩中沒有完全對應。

### 4.3 波斯 Dastgah 系統

#### 4.3.1 概述

1.0 版寫「7 個主要 Dastgah 和 5 個輔助 Avaz」，原文未註明出處。Shafiei (2021) p.1 寫 radif 由 "seven dastgāhs and five āvāzes (secondary dastgāhs)" 組成，該句引 Alizadeh (2009) [21][57]（Alizadeh 原書未見）。分法不一：英文維基 "Dastgah" 同一條目內另有 seven and seven 的寫法 [20]；Farhat 本人分為 12 個 dastgah [22]，不能當作「7＋5」的出處。

特徵音程 koron（降）與 sori（升）：LilyPond 文件記 koron 約 −60 cents、sori 約 +40 cents [23]。1.0 版寫 koron/sori 各約 50–60 cents：**查無依據**（2026-12 第 2 輪複查：只找到 LilyPond 的 koron 約 −60、sori 約 +40 [23] 與 Farhat 實測 koron 約 −60 至 −65 [21][22]，沒有「50–60」的寫法），改用 [23]。程式以 24 等分記譜（Vaziri 體系 [24]）把 koron 寫成 −50；程式的波斯預設沒有使用 sori（沒有正值偏移）[2]。

1.0 版寫「波斯音樂也有上行/下行的微妙差異」：**查無依據**。程式沒有波斯上下行預設。

#### 4.3.2 Dastgah Shur

1.0 版：

```
音符（G）：G  A(koron)  B♭  C  D  E♭  F  G
音分：     0  ~150  300  500  700  800  1000  1200
```

出處：1.0 版未註明。英文維基 "Dastgah" 列 Shur 為 C D(終止音) E-koron F G A/A-koron B♭ [20]；以終止音 D 為主音移到 G，即 G A-koron B♭ C D E♭ F（第五音的可變形式 A-koron 移位後為 D-koron；取 A 時即 D），與 1.0 版音列一致。

**程式**：預設 14，移到 C 為 C D-koron E♭ F G A♭ B♭，D −50。建議遮罩 Minor。

#### 4.3.3 Dastgah Segah

音列：C D E-koron F G A-koron B♭ [20]，終止音為 E-koron [19][20]。（[19] 只支持終止音，不含完整音列。）

**程式**：預設 15，採 Vaziri 24 等分 [24]（koron = −50），並依「全部以 C 為主音」以終止音 E-koron 為主音移到 C：原音列音分 0 200 350 500 700 850 1000，以 350 為 0 重排得 0 150 350 500 650 850 1050，即 C D½♭ E½♭ F G½♭ A½♭ B½♭。偏移 D −50、E −50、G −50、A −50、B −50，C、F 為 0。建議遮罩 Major（使用鍵 C D E F G A B）。

**修正說明**：2026-12 第 2 輪以前的程式未移調，以 C 為音列起點（E −50、A −50，配 Mixolydian），與 2.5 節規則不一致，已改正。

另一組數據：Farhat 實測（轉引自 Shafiei 表 2 [21][22]）

```
0  205  340  500  700  835  995
```

此組 koron 約為 −60 至 −65（340 相對 400、835 相對 900），超出滑桿 ±50 範圍，所以未採用。Shafiei 該表標為 Shur。依英文維基 "Dastgah"，Shur 為 C D(終止音) E-koron F G A/A-koron B♭，Segah 為 C D/D-koron E-koron(終止音) F G A-koron B♭ [20]；兩者基本音集合相同（各有一個可變音），主要差在終止音，因此該表標 Shur 並無錯誤；本文借用這組音分說明 Segah 的 koron 大小。

---

## 5. 南亞音階系統

### 5.1 印度 Raga 系統

#### 5.1.1 七個基本音符（Swaras）

| Swara | 名稱 | 近似西方音符 |
|-------|------|--------------|
| Sa | Shadja | C（固定）|
| Re | Rishabh | D |
| Ga | Gandhar | E |
| Ma | Madhyam | F |
| Pa | Pancham | G（固定）|
| Dha | Dhaivat | A |
| Ni | Nishad | B |

#### 5.1.2 Shruti 系統與兩套標名

八度分為 22 個 Shruti（不等分），源自 Natya Shastra；學界對其是否等分、是否固定有不同看法 [1][25]。

22 個音分值與比例（音分以 2.1 公式計算）：

| # | Cents | 比例 | 1.0 版標名 | 研究資料標名 [1] |
|---|-------|------|-----------|------------------|
| 1 | 0 | 1/1 | Sa | Sa |
| 2 | 90 | 256/243 | Komal Re | （Bhairav、Bhairavi、Asavari 三段的 Komal Re 用此值）|
| 3 | 112 | 16/15 | | Komal Re（22 Shruti 表標於此）|
| 4 | 182 | 10/9 | Shuddha Re | |
| 5 | 204 | 9/8 | | Shuddha Re |
| 6 | 294 | 32/27 | Komal Ga | Komal Ga |
| 7 | 316 | 6/5 | | |
| 8 | 386 | 5/4 | Shuddha Ga | |
| 9 | 408 | 81/64 | | Shuddha Ga |
| 10 | 498 | 4/3 | Shuddha Ma | Shuddha Ma |
| 11 | 520 | 27/20 | | |
| 12 | 590 | 45/32 | Tivra Ma | Tivra Ma（二選一）|
| 13 | 612 | 729/512 | | Tivra Ma（二選一）|
| 14 | 702 | 3/2 | Pa | Pa |
| 15 | 792 | 128/81 | Komal Dha | Komal Dha |
| 16 | 814 | 8/5 | | |
| 17 | 884 | 5/3 | Shuddha Dha | Shuddha Dha（二選一）|
| 18 | 906 | 27/16 | | Shuddha Dha（二選一）|
| 19 | 996 | 16/9 | Komal Ni | Komal Ni |
| 20 | 1018 | 9/5 | | |
| 21 | 1088 | 15/8 | Shuddha Ni | Shuddha Ni（二選一）|
| 22 | 1110 | 243/128 | | Shuddha Ni（二選一）|

**兩套標名**：1.0 版把 Shuddha Re/Ga/Dha/Ni 標在 5-limit 純律值（182/386/884/1088）。研究資料把 Shuddha Re 標在 9/8 = 204、Shuddha Ga 標在 81/64 = 408，Dha、Ni 列兩值 [1]。程式的 Shruti 與 Yaman 預設用 204/408/906/1110（畢達哥拉斯側）；Bhairav 的 Ni 用 1088（15/8），依研究資料 Bhairav 條 [1]。1.0 版標名的出處：**查無依據**。

研究資料的 22 Shruti 表中有部分列重複或比例欄空白 [1]，本表比例由音分值反推。

研究資料的 22 Shruti 表把 Komal Rishabh 標在 16/15 = 112；研究資料各 Raga 段中只有 Bhairav、Bhairavi、Asavari 三段寫出 Komal Re，三段都用 256/243 = 90 [1]。

研究資料 Shruti 編號為 0–21，本表為 1–22；兩者編號差 1，音分值相同。

#### 5.1.3 Aroha 與 Avaroha

部分 raga 的 Aroha（上行）與 Avaroha（下行）使用的音不同 [1]。

**修正說明**：1.0 版以 Bhairav 為「完全不同」的例子。研究資料的 Bhairav Aroha 為 S r G M P d N S'，Avaroha 為 S' N d P M G r S，兩者用的音相同 [1]，無法支持此說，已改寫。Bhairav 的特徵是 komal Re 與 komal Dha，以及 Re 的搖擺（andolan）[1]。研究資料另寫搖擺範圍「從 Re2 到 Re4」：研究資料說法，**查無外部依據**。

#### 5.1.4 Raga Yaman

兩說並列：
- 1.0 版：Aroha N S G M♯ D N S'（省略 Re 與 Pa），Avaroha S' N D P M♯ G R S。出處未註明。
- 研究資料：Aroha N̤ R G M♯ P D N S'（含 Re 與 Pa），Avaroha S' N D P M♯ G R S [1]。

英文維基 "Yaman (raga)" 列 Aroha S R G m P D N S'，並寫上行樂句中 Sa 與 Pa "are frequently omitted or treated as weak notes in ascending passages"，屬當代實踐，早期不一定如此；該條沒有說 Re 被省略 [69]。

**修正說明**：1.0 版「上行省略 Re 和 Pa」中，省略 Pa 與 [69] 的「常省略或弱化 Pa」相符；省略 Re 與 [69] 不符（[69] 的上行含 Re），且 [69] 另有 Sa 常被省略或弱化，1.0 版未提。研究資料的音列含 Re 與 Pa，與 [69] 的基本音列相符。

**程式**：預設 18，R 204、G 408、M♯ 612、P 702、D 906、N 1110 [1]，偏移 0, 0, +4, 0, +8, 0, +12, +2, 0, +6, 0, +10。Aroha 省略音無法依方向實作（11 節）。建議遮罩 Lydian。

#### 5.1.5 Raga Bhairav

研究資料 [1]：S 0、r 90（256/243）、G 408（81/64）、M 498、P 702、d 792（128/81）、N 1088（15/8）。

**程式**：預設 17，偏移 0, −10, 0, 0, +8, −2, 0, +2, −8, 0, 0, −12。音列 C D♭ E F G A♭ B，沒有對應的 16 組遮罩，不建議遮罩。

#### 5.1.6 Raga Bhairavi

研究資料 [1]：S 0、r 90、g 294（32/27）、M 498、P 702、d 792、n 996（16/9）。Mishra Bhairavi 可用全部半音 [1]。

**程式**：預設 19，偏移 0, −10, 0, −6, 0, −2, 0, +2, −8, 0, −4, 0。建議遮罩 Phrygian。

#### 5.1.7 Shruti 預設

**程式**：預設 16。每個鍵位從 5.1.2 表的 22 值中取最近的一個：C 0、C♯ 90、D 204、D♯ 294、E 408、F 498、F♯ 590、G 702、G♯ 792、A 906、A♯ 996、B 1110；偏移取整數 0, −10, +4, −6, +8, −2, −10, +2, −8, +6, −4, +10。建議遮罩 Chromatic。

#### 5.1.8 三個八度

1.0 版：印度音樂跨越 Mandra（低）、Madhya（中）、Tar（高）三個八度。原文未註明出處，**待補**。

**程式**：所有預設兩個八度數值相同。

---

## 6. 東亞音階系統

### 6.1 日本音階系統

#### 6.1.1 上原六四郎與小泉文夫的說法，及兩說並列

1.0 版的說法：上原六四郎在《俗楽旋律考》（1895）[39] 提出俗樂音階是五音音階，分為含半音的陰旋與不含半音的陽旋，且兩者都有上行形與下行形；小泉文夫 [38] 把都節、律歸為下行性音階，民謠、琉球歸為上行性音階，核心概念是以完全四度為框架的四音組，中間音依旋律方向浮動。

研究資料的說法：搜尋結果未提供日本音階有明確上行/下行音程差異的證據 [1]。

本文兩說並列。1.0 版說法來自 [38][39]，兩書書名、出版者已補，頁碼待補，本文未能核對原文。

#### 6.1.2 都節音階（Miyako-bushi）

1.0 版（依上原說法，E 主音）：

```
下行形（基本）：E F A B C E
上行形：        E F A B D E（第六音 C 改為第七音 D）
```

研究資料：C D♭ F G A♭，半音數 1-4-2-2-3 [1]；未列上行形。

上行形的出處：日文維基「都節音階」引《日本国語大辞典》第 2 版，記都節音階與田舎節音階成對，並記田舎節音階上行「レ・ミ・ソ・ラ・ド・レ」、下行「レ・シ・ラ・ソ・ミ・レ」，上下行導音位置不同 [56]。這證明上原體系的俗樂音階有上下行形的說法（田舎節為例）；都節音階本身的上行形（第六音改為第七音）仍**查無權威出處**（只見低可信度個人網頁；日文維基「五音音階」的表與其矛盾且無出處）。

**程式**：
- 預設 21（In）：C D♭（16/15，+11.73）F（−1.96）G（+1.96）A♭（8/5，+13.69）。純律比例的採用依據為 1.0 版 6.1.6 節的箏調音說法（該說法本身查無依據，見 6.1.6）。建議遮罩 Japanese (In)。
- 上下行預設 Miyako-bushi：下行 A♭ = 8/5（+13.69）；上行改用 B♭ = 9/5 = 1017.60 cents，由 A♭ 鍵發出，偏移 +217.60。套用時自動切到 Japanese (In) 遮罩。

#### 6.1.3 律音階（Ritsu）

1.0 版寫律音階「下行形 6 度音用 A♭、上行形升為 B♭」。研究資料的律音階為 1 2 4 5 6（大二度、小三度、大二度、大二度、小三度），不含小六度 [1]，兩者不符。1.0 版說法：**查無依據**。

研究資料：律音階用於佛教聲明 [1]。程式沒有律音階預設。

#### 6.1.4 陽音階（Yo）

```
音符（D）：D  E  G  A  B
音分：     0  200  500  700  900
```

研究資料：1 2 4 5 6，不含半音 [1]。

1.0 版寫陽音階「用於雅樂」：**查無依據**。

**程式**：預設 22，C D（9/8，+3.91）F（−1.96）G（+1.96）A（5/3，−15.64）。不建議遮罩。純律比例：**查無依據**（研究資料只列音級 [1]，未給比例；附錄 C）。純律下 D 到 A 為 884.36 − 203.91 = 680.45 cents，比純五度 701.96 窄 21.51 cents（狼五度，11 節）。

#### 6.1.5 民謠音階（Min'yo）

研究資料：1 ♭3 4 5 ♭7 [1]。1.0 版寫具上行性格、上下行差異不大，依小泉說法 [38]。程式沒有民謠音階預設。

#### 6.1.6 箏的調音

1.0 版寫箏調音傾向使用純律（大三度 386 vs 400 cents）：**查無依據**。研究資料只寫日本傳統音階不精確符合 12-TET [1]。

#### 6.1.7 雅樂十二律（Gagaku）

日本十二律依三分損益法生成；日文維基「十二律」「三分損益法」「笙」記載雅楽調律為順八逆六／三分損益法，即畢達哥拉斯音律 [40][41][42]。

**程式**：預設 20。把壱越置於 C，純五度 3/2 往上疊 11 次，各音折回同一八度：

| 疊數 | 音分 | 鍵 | 偏移 |
|------|------|----|------|
| 0 | 0 | C | 0 |
| 1 | 701.96 | G | +1.96 |
| 2 | 203.91 | D | +3.91 |
| 3 | 905.87 | A | +5.87 |
| 4 | 407.82 | E | +7.82 |
| 5 | 1109.78 | B | +9.78 |
| 6 | 611.73 | F♯ | +11.73 |
| 7 | 113.69 | C♯ | +13.69 |
| 8 | 815.64 | G♯ | +15.64 |
| 9 | 317.60 | D♯ | +17.60 |
| 10 | 1019.55 | A♯ | +19.55 |
| 11 | 521.51 | F | +21.51 |

依鍵位排列：C♯ +13.69、D +3.91、D♯ +17.60、E +7.82、F +21.51、F♯ +11.73、G +1.96、G♯ +15.64、A +5.87、A♯ +19.55、B +9.78。

說明：
- 「上疊 11 次」有出處：日文維基「三分損益法」寫「黄鐘を起点として、三分損益法を11回繰り返せば十二律が得られる」[41]。該句以黄鐘為起點；程式把壱越置於 C，起點音名不同，各音相對音分相同。
- 笙、篳篥、龍笛的實測音分：**查無**。
- Stanford Gagaku 網站：笙只能吹 12 律中的 9 個 [43]；笙調在 A = 430 Hz（"tuned to an A-430Hz"），17 管中 15 管發聲 [55]。程式只處理相對音分，不處理絕對音高與笙的 9 律限制。
- 不指定遮罩。

### 6.2 琉球音階（Ryukyu Scale）

#### 6.2.1 結構

```
五聲：C  E  F  G  B
音分：0  400  500  700  1100
```

研究資料：1 3 4 5 7，代表曲「てぃんさぐぬ花」[1]。

#### 6.2.2 上下行（兩說並列）

1.0 版：琉球音階下行時加入經過音 D，「てぃんさぐぬ花」中的「レ」多用於下行。出處同 6.1.1（[38][39]，頁碼待補）。研究資料：查無日本音階上下行差異的證據 [1]。

**程式**：預設 23，C D（9/8，+3.91）E（5/4，−13.69）F（−1.96）G（+1.96）B（15/8，−11.73）。純律比例：**查無依據**（研究資料只列音級 [1]，未給比例；附錄 C）。D 的偏移一律生效，程式不會依方向加入或省略 D。不建議遮罩。

### 6.3 中國五聲音階

```
宮商角徵羽：C  D  E  G  A
音分（12-TET）：0  200  400  700  900
```

1.0 版寫中國傳統音樂主要使用純律：**查無依據**，已刪除。

**程式**：預設 27，以三分損益（等同畢達哥拉斯）生成 [41]：C、G（3/2，+1.96）、D（9/8，+3.91）、A（27/16，+5.87）、E（81/64，+7.82）。中國古代律學原始文獻：書目待補。建議遮罩 Penta Major。

---

## 7. 東南亞音階系統

### 7.1 印尼甘美朗（Gamelan）

#### 7.1.1 Slendro

五聲，相鄰音約等距；有人認為接近 5 等分（每級 240 cents）[1][44]。Kunst 測量 8 組 Slendro，音程範圍 206–268 cents（Polansky 整理）[1][51][52]；二手佐證：Haskell 程式庫 hmt 轉錄 Polansky 1984 的數據 [62]（Kunst 原書未見）。研究資料的典型範圍：第二音 220–240、第三音 460–480、第四音 700–720、第五音 940–960 [1]。

**程式**：預設 24，5 等分 0 240 480 720 960，指派到 C D F G B♭：D +40、F −20、G +20、B♭ −40。不建議遮罩。

#### 7.1.2 Pelog

七聲，音程不等，各團調音不同 [1][45]。

1.0 版列「一種常見形式」：0 120 270 540 670 800 1050，原文未註明出處：**查無依據**（2026-12 第 2 輪引用審查複查，仍未找到此數列的出處）。

研究資料的典型範圍：第二音 120–140、第三音 260–280、第四音 550–570、第五音 690–710、第六音 800–820、第七音 960–990（該節前文引 Surjodiningrat 1972 [48]）[1]。程式數值的第四、五、七音（540、670、1050）落在此範圍之外。

第四音：程式值 540 無出處。研究資料範圍 550–570 依 2.6 最近鍵規則會落在 F♯（−50 至 −30），不是 F；Phrygian 遮罩（含 F、不含 F♯）只對應程式這組無出處的數值。程式數值不改。

**程式**：預設 25，採 1.0 版數值，指派到 C D♭ E♭ F G A♭ B♭：D♭ +20、E♭ −30、F +40、G −30、A♭ 0、B♭ +50。建議遮罩 Phrygian。

#### 7.1.3 八度拉伸與 Ombak

甘美朗八度常超過 1200 cents，約 1200–1220 [1][49]。峇里甘美朗成對樂器刻意調出微小差異產生拍頻（ombak），中爪哇不使用 [1][50]。

**程式**：未實作八度拉伸與 ombak（11 節）。

### 7.2 泰國七平均律

1.0 版：泰國傳統音樂使用 7 等分律，原文未註明出處。此說**有出處但有爭議**：

- 支持方：Ellis (1885b) p.1105 依 ranat 等固定音高樂器提出泰國音階為 7 等分 [59]；Morton (1970) p.10 記為每級 171.43 cents [60]；Morton (1976) pp.27–29 以實測平均值認為理想上為等分，原始數據見 pp.233–237 [61]。以上頁碼均轉引自 Garzoli [58]，原文未見。
- 反對方：Garzoli (2015) 認為實測數據不支持等分，調音師調音時也不以 171.429 cents 為目標，且此理論只涵蓋固定音高打擊樂器，不涵蓋歌者與非固定音高樂器 [58]。

7 等分每級 1200/7 = 171.43 cents。

**程式**：預設 26，0 171.43 342.86 514.29 685.71 857.14 1028.57，依 2.6 最近鍵規則指派到 C D E♭ F G A B♭：D −28.57、E♭ +42.86、F +14.29、G −14.29、A −42.86、B♭ +28.57。建議遮罩 Dorian（C D E♭ F G A B♭）。

---

## 8. 音階遮罩

### 8.1 16 組遮罩

遮罩決定哪些鍵位可被量化選到（Quantizer.cpp SCALES）。微調偏移不影響鍵位選擇，選定鍵位後才加偏移。

| # | 名稱 | 音（C 主音）|
|---|------|-------------|
| 0 | Chromatic | 全 12 音 |
| 1 | Major | C D E F G A B |
| 2 | Minor | C D E♭ F G A♭ B♭ |
| 3 | Penta Major | C D E G A |
| 4 | Penta Minor | C E♭ F G B♭ |
| 5 | Dorian | C D E♭ F G A B♭ |
| 6 | Phrygian | C D♭ E♭ F G A♭ B♭ |
| 7 | Lydian | C D E F♯ G A B |
| 8 | Mixolydian | C D E F G A B♭ |
| 9 | Locrian | C D♭ E♭ F G♭ A♭ B♭ |
| 10 | Major Triad | C E G |
| 11 | Minor Triad | C E♭ G |
| 12 | Blues | C E♭ F F♯ G B♭ |
| 13 | Arabic (Hijaz) | C D♭ E F G A♭ B♭ |
| 14 | Japanese (In) | C D♭ F G A♭ |
| 15 | Whole Tone | C D E F♯ G♯ A♯ |

### 8.2 選擇理由

- **Blues、Whole Tone**：西方通用音階，不屬於任何微分音預設，提供一般量化用途。Blues 採六音形式（小調五聲加 F♯），Whole Tone 為六個全音。兩者非民族音階，無民族音樂文獻出處。
- **Arabic = Hijaz**：1.0 版與研究資料都沒有定義「Arabic」遮罩。程式採 Hijaz 音列，理由：(1) 上下行預設 Arabic Hijaz 需要搭配遮罩（Quantizer.cpp 註解：上下行預設必須搭配對應音階，否則移鍵的音會在半音全開時打亂順序）；(2) Hijaz 是本文 Arabic 預設中唯一非 Major/Minor/Phrygian、可用 12-TET 演奏的音列（4.1.4）。名稱寫成「Arabic (Hijaz)」以避免誤解為阿拉伯音樂只有一種音階。
- **Japanese = In**：同理，1.0 版與研究資料都沒有定義「Japanese」遮罩。程式採 In（都節）音列 C D♭ F G A♭，理由：上下行預設 Miyako-bushi 需要搭配此遮罩。名稱寫成「Japanese (In)」。

### 8.3 上下行預設自動切遮罩

套用上下行預設時，程式自動切換遮罩（Quantizer.cpp applyDirectional）：
- Turkish Rast：Major
- Arabic Hijaz：Arabic (Hijaz)
- Miyako-bushi：Japanese (In)

一般預設不會自動切遮罩，建議遮罩列於第 9 節，需使用者手動選擇。

---

## 9. C 主音總表

偏移依序為 C, C♯, D, D♯, E, F, F♯, G, G♯, A, A♯, B。

### 9.1 微調預設（28 組）

| # | 名稱 | 音名 | 12 鍵偏移 | 算法 | 出處 | 建議遮罩 |
|---|------|------|-----------|------|------|----------|
| 0 | Equal Temperament | 12 音 | 0,0,0,0,0,0,0,0,0,0,0,0 | 12 等分 | 3.1 | 不限 |
| 1 | Just Intonation | 12 音 | 0,11.73,3.91,15.64,−13.69,−1.96,−9.78,1.96,13.69,−15.64,17.60,−11.73 | 5-limit 比例 | 附錄 A.1 | 不限 |
| 2 | Pythagorean | 12 音 | 0,13.69,3.91,−5.87,7.82,−1.96,11.73,1.96,15.64,5.87,−3.91,9.78 | 3/2 上下疊 | 附錄 A.2 | 不限 |
| 3 | Quarter-tone | 白鍵 12-TET、黑鍵 +50 | 0,50,0,50,0,0,50,0,50,0,50,0 | 24 等分 | 3.4 | 不限 |
| 4 | Maqam Rast | C D E½♭ F G A B½♭ | 0,0,0,0,−50,0,0,0,0,0,0,−50 | 24 等分 | [1][3]；另一種上方 jins Nahawand（B♭）[68] | Major |
| 5 | Maqam Bayati | C D½♭ E♭ F G A♭ B♭ | 0,0,−50,0,0,0,0,0,0,0,0,0 | 24 等分 | [1] | Minor |
| 6 | Maqam Hijaz | C D♭ E F G A♭ B♭ | 全 0 | 12-TET | [1]；上方 [66]（另一種上方 jins 為 Rast）| Arabic (Hijaz) |
| 7 | Maqam Saba | C D½♭ E♭ F♭ | 0,0,−50,0,0,0,0,0,0,0,0,0 | 24 等分 | [1]（前四音）；第五音以上 [67] | 無 |
| 8 | Maqam Nahawand | C D E♭ F G A♭ B♭ | 全 0 | 12-TET | [1] | Minor |
| 9 | Maqam Kurd | C D♭ E♭ F G A♭ B♭ | 全 0 | 12-TET | [1] | Phrygian |
| 10 | Makam Rast | C D E F G A B | 0,0,3.77,0,−15.09,−1.89,0,1.89,0,5.66,0,−13.21 | commas 0 9 17 22 31 40 48 | [1][12]；AEU | Major |
| 11 | Makam Uşşak | C D E♭ F G | 0,0,−18.87,−5.66,0,−1.89,0,1.89,0,0,0,0 | commas [8,5,9] + 31 | [1]；AEU | Minor |
| 12 | Makam Hicaz | C D♭ E F G | 0,−9.43,0,0,−15.09,−1.89,0,1.89,0,0,0,0 | commas [4,13,5] + 31 | [1] | Arabic (Hijaz)（上方 A♭ B♭ 屬阿拉伯式；土耳其上方第六音為 A [65]，無完全對應）|
| 13 | Makam Segah | C D♭ E♭ F G | 0,13.21,0,16.98,0,20.75,0,1.89,0,0,0,0 | commas 0 5 14 23 31 | [63][64] | Phrygian（B♭ 與上方 Hicaz 第七音約 B −13.21 不符，無完全對應）|
| 14 | Dastgah Shur | C D-koron E♭ F G A♭ B♭ | 0,0,−50,0,0,0,0,0,0,0,0,0 | 24 等分 | [20] | Minor |
| 15 | Dastgah Segah | C D½♭ E½♭ F G½♭ A½♭ B½♭（終止音 E-koron 移到 C）| 0,0,−50,0,−50,0,0,−50,0,−50,0,−50 | 24 等分（Vaziri）| [19][20][24] | Major |
| 16 | Shruti | 12 鍵各取最近 shruti | 0,−10,4,−6,8,−2,−10,2,−8,6,−4,10 | 比例，取整數 | 5.1.2 | Chromatic |
| 17 | Raga Bhairav | C D♭ E F G A♭ B | 0,−10,0,0,8,−2,0,2,−8,0,0,−12 | 比例，取整數 | [1] | 無 |
| 18 | Raga Yaman | C D E F♯ G A B | 0,0,4,0,8,0,12,2,0,6,0,10 | 比例，取整數 | [1] | Lydian |
| 19 | Raga Bhairavi | C D♭ E♭ F G A♭ B♭ | 0,−10,0,−6,0,−2,0,2,−8,0,−4,0 | 比例，取整數 | [1] | Phrygian |
| 20 | Gagaku | 十二律 | 0,13.69,3.91,17.60,7.82,21.51,11.73,1.96,15.64,5.87,19.55,9.78 | 3/2 上疊 11 次 | [40][41][42] | 未指定 |
| 21 | In Scale | C D♭ F G A♭ | 0,11.73,0,0,0,−1.96,0,1.96,13.69,0,0,0 | 5-limit 比例 | 音列 [1]；純律比例**查無依據**（附錄 C）| Japanese (In) |
| 22 | Yo Scale | C D F G A | 0,0,3.91,0,0,−1.96,0,1.96,0,−15.64,0,0 | 5-limit 比例 | 音列 [1]；純律比例**查無依據**（附錄 C）| 無 |
| 23 | Ryukyu | C (D) E F G B | 0,0,3.91,0,−13.69,−1.96,0,1.96,0,0,0,−11.73 | 5-limit 比例 | 音列 [1]；純律比例**查無依據**（附錄 C）| 無 |
| 24 | Slendro | C D F G B♭ | 0,0,40,0,0,−20,0,20,0,0,−40,0 | 5 等分 | [1][44] | 無 |
| 25 | Pelog | C D♭ E♭ F G A♭ B♭ | 0,20,0,−30,0,40,0,−30,0,0,50,0 | 1.0 版數值 | 查無（第四音 540 無出處；研究資料 550–570 會落 F♯）| Phrygian（只對應程式這組無出處數值）|
| 26 | Thai 7-TET | C D E♭ F G A B♭ | 0,0,−28.57,42.86,0,14.29,0,−14.29,0,−42.86,28.57,0 | 7 等分 | [58][59][60][61]（有爭議）| Dorian |
| 27 | Chinese Pentatonic | C D E G A | 0,0,3.91,0,7.82,0,0,1.96,0,5.87,0,0 | 三分損益 | [41] | Penta Major |

### 9.2 上下行預設（3 組）

| # | 名稱 | 上行偏移 | 下行偏移 | 出處 | 自動遮罩 |
|---|------|----------|----------|------|----------|
| D0 | Turkish Rast | 同預設 10（B −13.21，48 commas）| 同預設 10，B 改 −103.77（44 commas）| [12] | Major |
| D1 | Arabic Hijaz | 全 0 | E −25，其餘 0 | [1]（原始出處查無）| Arabic (Hijaz) |
| D2 | Miyako-bushi | 0,11.73,0,0,0,−1.96,0,1.96,217.60,0,0,0 | 0,11.73,0,0,0,−1.96,0,1.96,13.69,0,0,0 | 1.0 版 [39][56]（兩說並列；都節上行形查無權威出處，見 6.1.2）| Japanese (In) |

---

## 10. 技術實現

### 10.1 參數結構

- 24 支微調滑桿（MICROTUNE_PARAM + 0..23），涵蓋兩個八度，各 −50 到 +50 cents。
- 一般預設寫入時，兩個八度使用相同的 12 個值（applyPreset：p[i % 12]）。
- 上下行預設另存上行 12 值與下行 12 值（ascCents、descCents），兩個八度共用。

### 10.2 量化與輸出

輸入音高（1V/oct）先依遮罩量化到鍵位，再加上該鍵的偏移：

```
輸出電壓 = 鍵位半音數 / 12 + 偏移 / 1200
```

### 10.3 上下行方向判斷

只在上下行預設啟用時（hasDirectional）判斷方向。每一軌每一聲道各自記錄：

- 比較這次量化結果與上一次的半音數。
- 差值大於 0.5 半音為上行，小於 −0.5 為下行；同一個音保持前一狀態。
- 初始狀態為上行。
- 上行取 ascCents，下行取 descCents。

為了在 12 鍵內表示「方向不同時改用另一個音」，上下行預設以超過 ±50 的偏移把鍵移到另一個音：
- Turkish Rast：下行時 B 鍵偏移 −103.77，發出 996.23 cents（44 commas，Acem）。
- Miyako-bushi：上行時 A♭ 鍵偏移 +217.60，發出 1017.60 cents（9/5，B♭）。

### 10.4 離開上下行模式

上下行模式中，以下任一操作都會離開上下行模式（exitDirectional）：從選單換音階、開關任一音符、拖曳或雙擊任一微調滑桿。

離開時滑桿改回一般值：上行值在 ±50 內的鍵維持滑桿現值（即套用時寫入的上行值）；上行值超出 ±50 的鍵改用下行值；若下行值也超出 ±50，該滑桿保持原值。三組上下行預設中只有 Miyako-bushi 的 A♭ 鍵上行值超出範圍（上行 +217.60、下行 +13.69），離開後該鍵為 +13.69；Turkish Rast 的 B 鍵上行 −13.21 在範圍內，離開後為 −13.21，下行的 −103.77 超出 ±50，不再出現；Arabic Hijaz 離開後全部為 0。

隨機化不套用上述補值規則：Rack 先隨機化所有參數（含微調滑桿），程式的 onRandomize 只關閉上下行模式並隨機開關音符，滑桿保留隨機值。

套用上下行預設時自動切換的遮罩（8.3 節）由程式內部寫入，不會觸發離開。

---

## 11. 限制

1. **12 鍵上限**：53-TET 的 53 音、22 shruti 的 22 音、24-TET 的 24 音都無法同時放進 12 鍵。每組預設只取 12 個以內的音。
2. **滑桿只顯示上行值**：上下行預設套用後，滑桿顯示上行值並夾在 ±50 內。Rast B 鍵下行 −103.77、都節 A♭ 鍵上行 +217.60 都無法在滑桿上顯示；Rast B 鍵滑桿顯示上行值 −13.21，都節 A♭ 鍵滑桿顯示 +50。
3. **方向只看前一個音**：程式無法預知下一個音。例：都節中從 G 上到 A♭ 鍵後立即折回 G，傳統上應用 A♭，程式依「上行」發出 B♭。
4. **不能依方向省略音**：上下行預設只能改音高，不能讓某音在某方向消失。Yaman 上行省略或弱化 Sa/Pa（5.1.4）、琉球下行才加 D 等說法無法實作。
5. **遮罩切換**：一般預設不會自動切遮罩；上下行預設會自動切（Rast 到 Major、Hijaz 到 Arabic (Hijaz)、都節到 Japanese (In)）。
6. **手動操作即離開上下行模式**：換音階、開關任一音符、拖曳或雙擊微調滑桿都會離開並套用補值規則；隨機化也會離開，但只關閉模式，滑桿保留隨機值。方向差異隨之消失（10.4 節）。
7. **甘美朗**：八度拉伸（1200–1220 cents）與 ombak 未實作；每團調音不同的特性只能由使用者手動調整。
8. **Yo 狼五度**：Yo 預設採純律，D（9/8）到 A（5/3）為 680.45 cents，比純五度窄 21.51 cents。
9. **Pelog 數值**：程式數值（540、670、1050）與研究資料 Surjodiningrat 相關範圍（550–570、690–710、960–990）不同，程式數值本身查無出處。
10. **koron 精度**：Farhat 實測 koron 約 −60 至 −65（340 相對 400、835 相對 900），超出滑桿範圍，程式採 −50（4.3.3）。
11. **絕對音高**：程式只處理相對音分。雅樂笙 A = 430 Hz [55] 等絕對音高需由使用者另行調整。

---

## 12. 結論與實作現況

### 12.1 主要發現

1. 中東與南亞系統的微分音多數可用 12 鍵加 ±50 偏移近似；方向差異（土耳其 Rast 第七音、阿拉伯 Hijaz 下行第三音）需另設上下行預設。
2. 日本音階是否有上下行差異，1.0 版（依上原、小泉）與研究資料說法相反，本文並列。
3. 1.0 版「需要兩個八度」的分類未被採用：程式所有預設兩個八度數值相同。
4. 甘美朗與傳統實測數據的個別差異大，固定數值只能作為起點。

### 12.2 實作現況

1.0 版的 Phase 1–4 規劃已改為以下實作：
- 24 支微調滑桿（兩個八度），預設兩個八度寫入相同值。
- 28 組微調預設（第 9.1 節）。
- 3 組上下行預設，依前一個音判斷方向（第 9.2、10.3 節）。
- 16 組音階遮罩（第 8 節），上下行預設自動切遮罩。

### 12.3 預設庫現況

1.0 版建議的 12 項（ET、JI、Pythagorean、Arabic Rast、Bayati、Turkish Rast 含上下行、Shruti、Slendro、Pelog、In/Yo、Ryukyu、Quarter-tone）已全部實作；另增加 Hijaz、Saba、Nahawand、Kurd、Uşşak、Hicaz、Turkish Segah、Shur、Dastgah Segah、Bhairav、Yaman、Bhairavi、Gagaku、Thai、Chinese，以及 Arabic Hijaz 與 Miyako-bushi 上下行預設。

---

## 13. 參考文獻

書目欄位以兩份文件與委託方提供的網址能確認者為限，無法確認的欄位寫「待補」。

標「（延伸閱讀）」的條目正文未引用，保留作為延伸閱讀，編號不變。

### 本專案

- [1] 本專案研究資料：ethnic-quantizer-research-data.md（MADZINE-VCV 根目錄，2026-12 校正版）。
- [2] 本專案程式：src/Microtuning/MicrotunePresets.hpp、src/Quantizer.cpp。

### Arabic Maqam

- [3] Wikipedia, "Arabic maqam". https://en.wikipedia.org/wiki/Arabic_maqam
- [4] Offtonic Theory, "Section 7.9: Maqamat". https://offtonic.com/theory/book/7-9.html（延伸閱讀）
- [5] Baba Yaga Music, "Makams and Cents". https://babayagamusic.com/Music/Makams-and-Cents.htm（延伸閱讀）
- [6] Microtonal Theory, "Makams and Maqamat". https://www.microtonaltheory.com/microtonal-ethnography/makams-and-maqamat（2026-12 查核時此網址回應 404，已失效；同站 turkish-makams、indonesian-gamelan 頁正常）（延伸閱讀）
- [7] Abu Shumays, Sami (2013). "Maqam Analysis: A Primer." *Music Theory Spectrum* 35(2): 235–255. DOI 10.1525/mts.2013.35.2.235（延伸閱讀）
- [8] Wikipedia, "Arab tone system". https://en.wikipedia.org/wiki/Arab_tone_system
- [9] Touma, Habib Hassan (1996). *The Music of the Arabs*. New expanded ed., trans. Laurie Schwartz. Portland, OR: Amadeus Press. ISBN 0-931340-88-8
- [10] Maqam World. https://www.maqamworld.com/
- [11] TAQS.IM Scale Guide. https://taqs.im/scales/（延伸閱讀）

### Turkish Makam

- [12] Wikipedia, "Turkish makam". https://en.wikipedia.org/wiki/Turkish_makam
- [13] Wikipedia, "53 equal temperament". https://en.wikipedia.org/wiki/53_equal_temperament
- [14] Microtonal Theory, "Turkish Makams". https://www.microtonaltheory.com/microtonal-ethnography/turkish-makams（延伸閱讀）
- [15] Yarman, Ozan (2008). "79-tone Tuning & Theory for Turkish Maqam Music – As a Solution to the Non-Conformance Between Current Model and Practice." Ph.D. dissertation, Istanbul Technical University. https://hdl.handle.net/11527/12485（延伸閱讀）
- [16] Yarman, Ozan & Karaosmanoğlu, M. Kemal (2014). "'Yarman-36 Makam Tone-System' for Turkish Art Music." *TWMS Journal of Applied and Engineering Mathematics* 4(2): 175–198.（延伸閱讀）
- [17] Bozkurt, Barış (2012). "Features for Analysis of Makam Music." *Proceedings of the 2nd CompMusic Workshop*, Istanbul, 12–13 July 2012, pp. 61–65.（延伸閱讀）

### Persian Dastgah

- [18] Zonis, Ella (1973). *Classical Persian Music: An Introduction*. Cambridge, MA: Harvard University Press.（延伸閱讀）
- [19] Ableton Tuning, "Dastgah-e Segah". https://tuning.ableton.com/persian-radif/dastgah-e-segah（只支持 E-koron 為終止音，不含完整音列）
- [20] Wikipedia, "Dastgah"（英文版）. https://en.wikipedia.org/wiki/Dastgah
- [21] Shafiei, Sepideh (2021). "An Analysis of Iranian Music Intervals Based on Pitch Histogram." arXiv:2108.01283
- [22] Farhat, Hormoz (1990). *The Dastgah Concept in Persian Music*. Cambridge: Cambridge University Press (Cambridge Studies in Ethnomusicology). 2004 平裝本 ISBN 0-521-54206-5。本文所引數值轉引自 [21] 表 2（[21] 引 2004 版），原書未見。
- [23] LilyPond Notation Reference v2.24, §2.10.4 "Persian classical music". https://lilypond.org/doc/v2.24/Documentation/notation/persian-classical-music（koron 約 −60、sori 約 +40 cents）
- [24] Vaziri, A. (1934). *Music Theory*. Tehran: Safi Alishāh.（轉引自 [21]，原書未見）

### Indian Raga

- [25] Wikipedia, "Shruti (music)". https://en.wikipedia.org/wiki/Shruti_(music)
- [26] 22 SHRUTI. https://22shruti.com/（延伸閱讀）
- [27] Bol Processor, "Raga intonation". https://bolprocessor.org/raga-intonation/（延伸閱讀）
- [28] Carnatic Corner, "Derivation of the 22 Srutis". http://www.carnaticcorner.com/articles/22_srutis.htm（延伸閱讀）
- [29] Thakur, Dinesh S. (2015). "The Notion of Twenty-Two Shrutis." *Resonance* 20(6): 515–531. DOI 10.1007/s12045-015-0211-6. https://www.ias.ac.in/article/fulltext/reso/020/06/0515-0531（延伸閱讀）
- [30] Ghosh, Rajarshi & Athipatla, Jayanth (2025). "ShrutiSense: Microtonal Modeling and Correction in Indian Classical Music." arXiv:2508.01498（延伸閱讀）
- [31] PureTones, "Bharat and Sarang Dev's 22 Shrutis". https://puretones.sadharani.com/（延伸閱讀）
- [32] Powers, H. S. (1980). "Mode." In *New Grove Dictionary of Music*.（卷、頁待補）（延伸閱讀）

### Japanese Scales

- [33] Wikipedia, "In scale". https://en.wikipedia.org/wiki/In_scale（延伸閱讀）
- [34] Wikipedia, "Hirajōshi scale". https://en.wikipedia.org/wiki/Hiraj%C5%8Dshi_scale（延伸閱讀）
- [35] Wikipedia, "Japanese musical scales". https://en.wikipedia.org/wiki/Japanese_musical_scales（延伸閱讀）
- [36] Wikipedia, "Ritsu and ryo scales". https://en.wikipedia.org/wiki/Ritsu_and_ryo_scales（延伸閱讀）
- [37] Piano Scales, "Japanese Scales". https://www.pianoscales.org/（延伸閱讀）
- [38] 小泉文夫 (1958). 『日本伝統音楽の研究 1：民謡研究の方法と音階の基本構造』. 東京：音楽之友社.（四音組理論出處；頁碼待補）
- [39] 上原六四郎 (1895). 『俗楽旋律考』. 東京：金港堂.（頁碼待補）
- [40] Wikipedia（日文）, 「十二律」. https://ja.wikipedia.org/wiki/十二律
- [41] Wikipedia（日文）, 「三分損益法」. https://ja.wikipedia.org/wiki/三分損益法
- [42] Wikipedia（日文）, 「笙」. https://ja.wikipedia.org/wiki/笙
- [43] Stanford Gagaku, "Pitch". https://gagaku.stanford.edu/en/theory/pitch（只支持「笙只能吹 12 律中的 9 個」；A = 430 Hz 見 [55]）

### Gamelan

- [44] Wikipedia, "Slendro". https://en.wikipedia.org/wiki/Slendro
- [45] Wikipedia, "Pelog". https://en.wikipedia.org/wiki/Pelog
- [46] Microtonal Theory, "Indonesian Gamelan". https://www.microtonaltheory.com/microtonal-ethnography/indonesian-gamelan（延伸閱讀）
- [47] Ableton Tuning, "A Guide to the Sundanese Gamelan Tuning". https://tuning.ableton.com/sundanese-gamelan/intro-to-sundanese-gamelan/（延伸閱讀）
- [48] Surjodiningrat, Wasisto, P. J. Sudarjana & Adhi Susanto (1972). *Tone Measurements of Outstanding Javanese Gamelans in Jogjakarta and Surakarta*. Jogjakarta: Gadjah Mada University Press.（76 組甘美朗測量；印尼文版 *Penjelidikan dalam pengukuran nada gamelan-gamelan djawa terkemuka di Jogjakarta dan Surakarta*，1993 年第二版）
- [49] Carterette, E. C., & Kendall, R. A. (1994). "On the Tuning and Stretched Octave of Javanese Gamelans." *Leonardo Music Journal* 4: 59–（迄頁未確認）. DOI 10.2307/1513182
- [50] Sethares, W. A., & Vitale, W. (2022). "Ombak and octave stretching in Balinese gamelan." *Journal of Mathematics and Music* 16(1): 1–17. DOI 10.1080/17459737.2020.1812128（線上首刊 2020）
- [51] Polansky, Larry (1984). "Tuning Systems in American Gamelan, Part I: Interval Sizes in Javanese Slendro." *Balungan* 1(2): 9–11.（本條原另列的 "Notes on The Tunings Of Three Central Javanese Slendro/Pelog Pairs"：查無）
- [52] Kunst, Jaap (1973). *Music in Java*. 3rd enlarged ed., ed. E. L. Heins. The Hague: Martinus Nijhoff. 2 vols.

### 技術參考

- [53] Scala Scale Archive. http://www.huygens-fokker.org/scala/（延伸閱讀）
- [54] Xenharmonic Wiki. https://en.xen.wiki/（延伸閱讀）

### 2026-12 第 2 輪引用審查新增

- [55] Stanford Gagaku, "Shō". https://gagaku.stanford.edu/en/woodwinds/sho/（"tuned to an A-430Hz"；17 管中 15 管發聲）
- [56] Wikipedia（日文）, 「都節音階」. https://ja.wikipedia.org/wiki/都節音階（該條引《日本国語大辞典》第 2 版，小学館，「都節音階」「田舎節音階」條；辭典原文未見）
- [57] Alizadeh, H. (2009). *Theory of Iranian Music*. Tehran: Mahur.（轉引自 [21]，原書未見）
- [58] Garzoli, John (2015). "The Myth of Equidistance in Thai Tuning." *Analytical Approaches to World Music* 4(2).
- [59] Ellis, Alexander J. (1885b). "On the Musical Scales of Various Nations: Appendix." *Journal of the Society of Arts* 33: 1102–07.（轉引自 [58]，原文未見）
- [60] Morton, David (1970). "Thai Traditional Music: Hot-House Plant or Sturdy Stock." *Journal of the Siam Society* 58(2): 1–44.（轉引自 [58]，原文未見）
- [61] Morton, David (1976). *The Traditional Music of Thailand*. University of California Press.（轉引自 [58]，原書未見）
- [62] hmt（Haskell 音樂理論程式庫）中 Polansky 1984 Slendro 數據的轉錄.（作者、網址待補）

### 2026-12 第 3 輪新增

- [63] TDV İslâm Ansiklopedisi, "Segâh". https://islamansiklopedisi.org.tr/segah
- [64] DergiPark 論文（Segâh 五音組 0/5/14/23/31 commas；作者、篇名、期刊待補）. https://dergipark.org.tr/en/download/article-file/2202253
- [65] TDV İslâm Ansiklopedisi, "Hicaz (Mûsiki)". https://islamansiklopedisi.org.tr/hicaz--musiki
- [66] Maqam World, "Maqam Hijaz". https://www.maqamworld.com/en/maqam/hijaz.php
- [67] Maqam World, "Maqam Saba". https://www.maqamworld.com/en/maqam/saba.php
- [68] Maqam World, "Maqam Rast". https://www.maqamworld.com/en/maqam/rast.php
- [69] Wikipedia, "Yaman (raga)". https://en.wikipedia.org/wiki/Yaman_(raga)
- [70] Maqam World, "Arabic Jins". https://www.maqamworld.com/en/jins.php

---

## 附錄 A：完整微分音數據表

### A.1 Just Intonation（純律）

| 音符 | 比率 | Cents | 與 12-TET 差 |
|------|------|-------|-------------|
| C | 1/1 | 0.00 | 0.00 |
| C# | 16/15 | 111.73 | +11.73 |
| D | 9/8 | 203.91 | +3.91 |
| D# | 6/5 | 315.64 | +15.64 |
| E | 5/4 | 386.31 | −13.69 |
| F | 4/3 | 498.04 | −1.96 |
| F# | 45/32 | 590.22 | −9.78 |
| G | 3/2 | 701.96 | +1.96 |
| G# | 8/5 | 813.69 | +13.69 |
| A | 5/3 | 884.36 | −15.64 |
| A# | 9/5 | 1017.60 | +17.60 |
| B | 15/8 | 1088.27 | −11.73 |

### A.2 Pythagorean（畢達哥拉斯）

| 音符 | 比率 | Cents | 與 12-TET 差 |
|------|------|-------|-------------|
| C | 1/1 | 0.00 | 0.00 |
| C# | 2187/2048 | 113.69 | +13.69 |
| D | 9/8 | 203.91 | +3.91 |
| D# | 32/27 | 294.13 | −5.87 |
| E | 81/64 | 407.82 | +7.82 |
| F | 4/3 | 498.04 | −1.96 |
| F# | 729/512 | 611.73 | +11.73 |
| G | 3/2 | 701.96 | +1.96 |
| G# | 6561/4096 | 815.64 | +15.64 |
| A | 27/16 | 905.87 | +5.87 |
| A# | 16/9 | 996.09 | −3.91 |
| B | 243/128 | 1109.78 | +9.78 |

### A.3 22 Shruti（印度）

比例由音分值對應（見 5.1.2）。傳統名稱沿用 1.0 版，1.0 版未註明名稱出處：**查無依據**（待補 [25] 核對）。

| Shruti # | 名稱 | 比例 | Cents |
|----------|------|------|-------|
| 1 | Chandovati | 1/1 | 0 |
| 2 | Dayavati | 256/243 | 90 |
| 3 | Ranjani | 16/15 | 112 |
| 4 | Ratika | 10/9 | 182 |
| 5 | Raudri | 9/8 | 204 |
| 6 | Krodha | 32/27 | 294 |
| 7 | Vajrika | 6/5 | 316 |
| 8 | Prasarini | 5/4 | 386 |
| 9 | Priti | 81/64 | 408 |
| 10 | Marjani | 4/3 | 498 |
| 11 | Kshiti | 27/20 | 520 |
| 12 | Rakta | 45/32 | 590 |
| 13 | Sandipani | 729/512 | 612 |
| 14 | Alapini | 3/2 | 702 |
| 15 | Madanti | 128/81 | 792 |
| 16 | Rohini | 8/5 | 814 |
| 17 | Ramya | 5/3 | 884 |
| 18 | Ugra | 27/16 | 906 |
| 19 | Kshobhini | 16/9 | 996 |
| 20 | Tivra | 9/5 | 1018 |
| 21 | Kumudvati | 15/8 | 1088 |
| 22 | Manda | 243/128 | 1110 |

---

## 附錄 B：程式現值

以下摘自 src/Microtuning/MicrotunePresets.hpp（2026-12）。順序 {C, C#, D, D#, E, F, F#, G, G#, A, A#, B}。1.0 版附錄 B 的建議值（Turkish Rast E+8/B+8、Arabic Bayati A−50 等）已作廢。

```cpp
const float PRESETS[][12] = {
    {0,0,0,0,0,0,0,0,0,0,0,0},                                         // 0  Equal Temperament
    {0,11.73,3.91,15.64,-13.69,-1.96,-9.78,1.96,13.69,-15.64,17.60,-11.73}, // 1  Just Intonation
    {0,13.69,3.91,-5.87,7.82,-1.96,11.73,1.96,15.64,5.87,-3.91,9.78},  // 2  Pythagorean
    {0,50,0,50,0,0,50,0,50,0,50,0},                                    // 3  Quarter-tone
    {0,0,0,0,-50,0,0,0,0,0,0,-50},                                     // 4  Maqam Rast
    {0,0,-50,0,0,0,0,0,0,0,0,0},                                       // 5  Maqam Bayati
    {0,0,0,0,0,0,0,0,0,0,0,0},                                         // 6  Maqam Hijaz
    {0,0,-50,0,0,0,0,0,0,0,0,0},                                       // 7  Maqam Saba
    {0,0,0,0,0,0,0,0,0,0,0,0},                                         // 8  Maqam Nahawand
    {0,0,0,0,0,0,0,0,0,0,0,0},                                         // 9  Maqam Kurd
    {0,0,3.77,0,-15.09,-1.89,0,1.89,0,5.66,0,-13.21},                  // 10 Makam Rast
    {0,0,-18.87,-5.66,0,-1.89,0,1.89,0,0,0,0},                         // 11 Makam Ussak
    {0,-9.43,0,0,-15.09,-1.89,0,1.89,0,0,0,0},                         // 12 Makam Hicaz
    {0,13.21,0,16.98,0,20.75,0,1.89,0,0,0,0},                          // 13 Makam Segah
    {0,0,-50,0,0,0,0,0,0,0,0,0},                                       // 14 Dastgah Shur
    {0,0,-50,0,-50,0,0,-50,0,-50,0,-50},                               // 15 Dastgah Segah
    {0,-10,4,-6,8,-2,-10,2,-8,6,-4,10},                                // 16 Shruti
    {0,-10,0,0,8,-2,0,2,-8,0,0,-12},                                   // 17 Raga Bhairav
    {0,0,4,0,8,0,12,2,0,6,0,10},                                       // 18 Raga Yaman
    {0,-10,0,-6,0,-2,0,2,-8,0,-4,0},                                   // 19 Raga Bhairavi
    {0,13.69,3.91,17.60,7.82,21.51,11.73,1.96,15.64,5.87,19.55,9.78},  // 20 Gagaku
    {0,11.73,0,0,0,-1.96,0,1.96,13.69,0,0,0},                          // 21 In Scale
    {0,0,3.91,0,0,-1.96,0,1.96,0,-15.64,0,0},                          // 22 Yo Scale
    {0,0,3.91,0,-13.69,-1.96,0,1.96,0,0,0,-11.73},                     // 23 Ryukyu
    {0,0,40,0,0,-20,0,20,0,0,-40,0},                                   // 24 Slendro
    {0,20,0,-30,0,40,0,-30,0,0,50,0},                                  // 25 Pelog
    {0,0,-28.57,42.86,0,14.29,0,-14.29,0,-42.86,28.57,0},              // 26 Thai 7-TET
    {0,0,3.91,0,7.82,0,0,1.96,0,5.87,0,0}                              // 27 Chinese Pentatonic
};

// {上行, 下行}
const float DIRECTIONAL[][2][12] = {
    {{0,0,3.77,0,-15.09,-1.89,0,1.89,0,5.66,0,-13.21},                // Turkish Rast
     {0,0,3.77,0,-15.09,-1.89,0,1.89,0,5.66,0,-103.77}},
    {{0,0,0,0,0,0,0,0,0,0,0,0},                                       // Arabic Hijaz
     {0,0,0,0,-25,0,0,0,0,0,0,0}},
    {{0,11.73,0,0,0,-1.96,0,1.96,217.60,0,0,0},                       // Miyako-bushi
     {0,11.73,0,0,0,-1.96,0,1.96,13.69,0,0,0}}
};
```

---

## 附錄 C：查無依據項目

以下項目在兩份文件與本文所列網址中未找到出處，或兩說矛盾未能判定：

- 「Ramal Tuti」音名（4.1.1；由 Yakah 起算兩個八度已有出處 [8]）
- Maqam Sikah 上八度不同四分音位置（4.1.8）
- Hijaz 下行第三音 −25 的原始文獻（4.1.4；只找到不分方向、無數值的「第三音偏低」）
- 土耳其 Rast 第三音上下行 ±1 comma（4.2.2，已刪除）
- 土耳其 Segâh 四音組 [5,4,13]（4.2.6，無外部依據）
- 波斯 koron/sori 50–60（4.3.1；只找到 LilyPond 60/40 與 Farhat 實測 −60 至 −65）、波斯上下行差異（4.3.1）
- Shruti 1.0 版標名與 22 shruti 傳統名稱的出處（5.1.2、附錄 A.3）
- Raga Bhairav 搖擺範圍「Re2 到 Re4」（5.1.3，研究資料說法）
- 印度三個八度說法的出處（5.1.8）
- 日本音階上下行差異（6.1.1、6.1.2、6.2.2，兩說並列；[38][39] 頁碼待補）；都節音階上行形本身無權威出處（6.1.2；上原體系有上下行形的例證為田舎節 [56]）
- 律音階下行 A♭、上行 B♭（6.1.3）
- 陽音階用於雅樂（6.1.4）
- 箏調音傾向純律（6.1.6）
- 笙、篳篥、龍笛實測音分（6.1.7）
- 中國傳統音樂主要使用純律（6.3，已刪除）
- Pelog 程式數值 0 120 270 540 670 800 1050（7.1.2；第四音 540 無出處，研究資料範圍 550–570 依最近鍵規則會落 F♯）
- 陰旋、陽旋、琉球預設（21–23）的 5-limit 純律比例（6.1.2、6.1.4、6.2.2、9.1 表）：研究資料 [1] 只列音級，未給比例；陰旋的採用依據為 1.0 版箏調音說法，該說法本身查無依據（6.1.6）

### C.1 第 2 輪引用審查後移出本清單、改為有出處的項目

- 土耳其 seyir 三分類（4.2.3）：[12]
- 阿拉伯由 Yakah 起算的兩個八度音域（4.1.1）：[8]（引 Touma 1996 pp.17–18, 24）
- 波斯 7 Dastgah＋5 Avaz（4.3.1）：Shafiei (2021) p.1 [21]，轉引 Alizadeh 2009 [57]；英文維基說法前後不一 [20]，Farhat 分 12 dastgah [22]
- Dastgah Shur 1.0 版音列（4.3.2）：[20]
- 雅樂十二律「上疊 11 次」（6.1.7）：[41]
- Slendro 音程 206–268 cents（7.1.1）：補二手佐證 [62]
- 泰國 7 等分律（7.2）：**有出處但有爭議**。支持方 Ellis 1885b、Morton 1970／1976 [59][60][61]（頁碼轉引自 Garzoli）；反對方 Garzoli 2015 [58]

### C.2 第 3 輪移出本清單、改為有出處的項目

- Maqam Hijaz 上方 jins（4.1.4）：第四級接 Jins Nahawand 或 Jins Rast [66]
- Maqam Saba 第五音以上（4.1.5）：第三級接 Jins Hijaz [67]
- Raga Yaman 上行省略音（5.1.4）：當代實踐常省略或弱化 Sa 與 Pa，Re 不省略 [69]；1.0 版「省略 Re」與此不符
- 土耳其 Segah 第五音 31 commas（4.2.6）：[63][64]

---

**文件結束**

*本研究為 MADZINE VCV Rack Quantizer 模組開發的基礎資料。*
