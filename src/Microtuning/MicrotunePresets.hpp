#pragma once
#include <string>

namespace Microtuning {

// Microtune presets in cents (C C# D D# E F F# G G# A A# B)
// Format: {C, C#, D, D#, E, F, F#, G, G#, A, A#, B}

// 全部以 C 為主音。研究文件以 D/G/E/A 為主音的例子，已移調到 C。
// 53-TET: 1 comma = 1200/53 cents。JI = 5-limit 純律。
const float PRESETS[][12] = {
    // Western (0-3)
    {0,0,0,0,0,0,0,0,0,0,0,0},                           // 0: Equal Temperament
    {0,11.73,3.91,15.64,-13.69,-1.96,-9.78,1.96,13.69,-15.64,17.60,-11.73}, // 1: Just Intonation
    {0,13.69,3.91,-5.87,7.82,-1.96,11.73,1.96,15.64,5.87,-3.91,9.78},       // 2: Pythagorean
    {0,50,0,50,0,0,50,0,50,0,50,0},                      // 3: Quarter-tone: 白鍵維持 12-TET，黑鍵改為其上方四分音 (150/350/650/850/1050)
    // Arabic Maqam (4-9), 24-TET 記譜慣例
    {0,0,0,0,-50,0,0,0,0,0,0,-50},                       // 4: Rast: C D E½♭ F G A B½♭
    {0,0,-50,0,0,0,0,0,0,0,0,0},                         // 5: Bayati: C D½♭ E♭ F G A♭ B♭
    {0,0,0,0,0,0,0,0,0,0,0,0},                           // 6: Hijaz: C D♭ E F G A♭ B♭ (12-TET 可演奏)
    {0,0,-50,0,0,0,0,0,0,0,0,0},                         // 7: Saba: C D½♭ E♭ F♭(=E 鍵) G A♭ B♭ (24-TET)
    {0,0,0,0,0,0,0,0,0,0,0,0},                           // 8: Nahawand (12-TET)
    {0,0,0,0,0,0,0,0,0,0,0,0},                           // 9: Kurd (12-TET)
    // Turkish Makam (10-13), 53-TET
    {0,0,3.77,0,-15.09,-1.89,0,1.89,0,5.66,0,-13.21},    // 10: Rast: commas 0 9 17 22 31 40 48 (AEU 音程 9 8 5 9 9 8 5；第七音 Eviç)
    {0,0,-18.87,-5.66,0,-1.89,0,1.89,0,0,0,0},           // 11: Ussak: tetrachord [8,5,9] + 5th
    {0,-9.43,0,0,-15.09,-1.89,0,1.89,0,0,0,0},           // 12: Hicaz: tetrachord [4,13,5] + 5th
    {0,13.21,0,16.98,0,-1.89,0,1.89,0,0,0,0},            // 13: Segah: Segâh beşlisi S T K T = commas 0 5 14 22 31 (Özkan, TDV İslâm Ansiklopedisi 36: 305) → C D♭ E♭ F G (配 Phrygian)
    // Persian (14-15)
    {0,0,-50,0,0,0,0,0,0,0,0,0},                         // 14: Shur: C D-koron(~150) E♭ F G A♭ B♭
    {0,0,-50,0,-50,0,0,-50,0,-50,0,-50},                 // 15: Segah: 原音列 C D E-koron F G A-koron B♭ (Vaziri, koron = -50) 以終止音 E-koron 為 C 重排 → C D½♭ E½♭ F G½♭ A½♭ B½♭ (配 Major)
    // Indian (16-19)
    {0,-10,4,-6,8,-2,-10,2,-8,6,-4,10},                  // 16: Shruti: 每鍵取最近的 22 shruti
    {0,-10,0,0,8,-2,0,2,-8,0,0,-12},                     // 17: Bhairav
    {0,0,4,0,8,0,12,2,0,6,0,10},                         // 18: Yaman
    {0,-10,0,-6,0,-2,0,2,-8,0,-4,0},                     // 19: Bhairavi
    // Japanese (20-23)
    {0,13.69,3.91,17.60,7.82,21.51,11.73,1.96,15.64,5.87,19.55,9.78}, // 20: Gagaku: 三分損益 (純五度上疊 11 次)，壱越置於 C
    {0,11.73,0,0,0,-1.96,0,1.96,13.69,0,0,0},            // 21: In: C D♭ F G A♭ (JI)
    {0,0,-17.60,0,0,-1.96,0,1.96,0,-15.64,0,0},          // 22: Yo: C D F G A = 1 10/9 4/3 3/2 5/3 (上原六四郎『俗楽旋律考』1895, p.107)
    {0,0,0,0,-20.51,-4.28,0,-3.11,0,0,0,-30.13},         // 23: Ryukyu: C (D) E F G B，首里節歌唱實測 (鶏冠井・森下 2021, 新潟大学教育学部研究紀要 14(2) 表7)；D 無實測，用平均律
    // Southeast Asian (24-26)
    {0,0,40,0,0,-20,0,20,0,0,-40,0},                     // 24: Slendro: 0 240 480 720 960 → C D F G B♭
    {0,20,0,-30,0,40,0,-30,-15,0,-50,0},                 // 25: Pelog: 0 120 270 540 670 785 950 (Kunst, Music in Java 1949, Appendix 61 normalised pelog) → C D♭ E♭ F G A♭ B♭
    {0,0,-28.57,42.86,0,14.29,0,-14.29,0,-42.86,28.57,0}, // 26: Thai 7-TET → C D E♭ F G A B♭
    // Chinese (27)
    {0,0,3.91,0,7.82,0,0,1.96,0,5.87,0,0}                // 27: Pentatonic: C D E G A (三分損益 = 畢達哥拉斯)
};

// Directional presets: {ascending, descending}
// 方向不同時改變的音，用大於 ±50 的音分把該鍵移到另一個音。
const float DIRECTIONAL[][2][12] = {
    // Turkish Rast on C: 第七音上行 48 commas (Eviç, B 鍵 -13.21)，下行降 4 commas 到 44 commas (Acem, 996.23 cents, 約 B♭ -4)
    {{0,0,3.77,0,-15.09,-1.89,0,1.89,0,5.66,0,-13.21}, {0,0,3.77,0,-15.09,-1.89,0,1.89,0,5.66,0,-103.77}},
    // Miyako-bushi on C: 下行 A♭ (8/5)，上行改用 B♭ (9/5)，由 A♭ 鍵發出
    {{0,11.73,0,0,0,-1.96,0,1.96,217.60,0,0,0}, {0,11.73,0,0,0,-1.96,0,1.96,13.69,0,0,0}}
};

const int PRESET_COUNT = 28;
const int DIRECTIONAL_COUNT = 2;

inline const float* getPreset(int i) { return (i >= 0 && i < PRESET_COUNT) ? PRESETS[i] : PRESETS[0]; }
inline const float* getAscending(int i) { return (i >= 0 && i < DIRECTIONAL_COUNT) ? DIRECTIONAL[i][0] : PRESETS[0]; }
inline const float* getDescending(int i) { return (i >= 0 && i < DIRECTIONAL_COUNT) ? DIRECTIONAL[i][1] : PRESETS[0]; }

} // namespace Microtuning
