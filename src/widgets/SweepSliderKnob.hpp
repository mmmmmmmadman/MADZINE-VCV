#pragma once
#include <rack.hpp>
#include <vector>
#include <cmath>

using namespace rack;

namespace madzine {
namespace widgets {

/**
 * SweepSliderKnob - 一排同型直向推桿共用的操作行為
 *
 * 使用模組: ALEXANDERPLATZ (AlexEQFader)、SHINJUKU (ShinjukuEQFader)
 *
 * 1. 一筆劃過：按住推桿後先往橫向移動，進入劃線模式。滑鼠水平位置決定哪一支、
 *    垂直位置決定數值（推桿把手中心對齊滑鼠高度）。兩次移動事件之間跳過的推桿
 *    以前後兩點內插補值。
 * 2. 單支微調：按住後先往直向移動（或按住 Ctrl/Cmd），維持 Rack 原本的相對拖動。
 * 3. 雙擊：回到 configParam 預設值（Rack resetAction，含 undo）。
 * 4. Undo：劃線模式整筆合併成一個 ComplexAction，Ctrl+Z 一次復原整條線。
 *
 * TSelf 必須提供 static constexpr float HANDLE_HEIGHT，且 draw() 的把手位置為
 * handleY = (1 - scaledValue) * (box.size.y - HANDLE_HEIGHT)。
 */
template <typename TSelf>
struct SweepSliderKnob : app::SliderKnob {
    enum DragMode { MODE_NONE, MODE_UNDECIDED, MODE_FINE, MODE_SWEEP };

    // 判定劃線或微調所需的最小位移（推桿本地單位）
    static constexpr float DECIDE_THRESHOLD = 3.f;

    DragMode dragMode = MODE_NONE;
    math::Vec pressPos = math::Vec(0.f, 0.f);   // 按下點（本推桿座標）
    math::Vec sweepPos = math::Vec(0.f, 0.f);   // 虛擬滑鼠位置（父層座標，累積位移，游標鎖定時也正確）
    math::Vec dragTotal = math::Vec(0.f, 0.f);  // 拖曳累積位移（本地單位）
    float originStartValue = 0.f;               // 拖曳開始時本推桿的值（與 Knob 內部記錄相同）

    struct SweepEntry {
        TSelf* fader = nullptr;
        int paramId = -1;
        float oldValue = 0.f;
    };
    std::vector<SweepEntry> sweepEntries;

    void onButton(const ButtonEvent& e) override {
        if (e.button == GLFW_MOUSE_BUTTON_LEFT && e.action == GLFW_PRESS) {
            pressPos = e.pos;
        }
        app::SliderKnob::onButton(e);
    }

    void onDragStart(const DragStartEvent& e) override {
        if (e.button == GLFW_MOUSE_BUTTON_LEFT) {
            engine::ParamQuantity* pq = getParamQuantity();
            originStartValue = pq ? pq->getValue() : 0.f;
            dragTotal = math::Vec(0.f, 0.f);
            sweepPos = box.pos.plus(pressPos);
            sweepEntries.clear();
            int mods = APP->window->getMods() & RACK_MOD_MASK;
            if (!module || !parent || (mods & RACK_MOD_CTRL)) {
                dragMode = MODE_FINE;
            } else {
                dragMode = MODE_UNDECIDED;
            }
        }
        app::SliderKnob::onDragStart(e);
    }

    void onDragMove(const DragMoveEvent& e) override {
        if (e.button != GLFW_MOUSE_BUTTON_LEFT) {
            app::SliderKnob::onDragMove(e);
            return;
        }

        float zoom = getAbsoluteZoom();
        math::Vec delta = (zoom > 0.f) ? e.mouseDelta.div(zoom) : e.mouseDelta;
        math::Vec prevPos = sweepPos;
        sweepPos = sweepPos.plus(delta);
        dragTotal = dragTotal.plus(delta);

        if (dragMode == MODE_UNDECIDED) {
            float ax = std::fabs(dragTotal.x);
            float ay = std::fabs(dragTotal.y);
            if (ax >= DECIDE_THRESHOLD && ax > ay) {
                beginSweep();
                // 第一段從按下點畫到目前位置
                applySweep(box.pos.plus(pressPos), sweepPos);
                return;
            }
            if (ay >= DECIDE_THRESHOLD) {
                dragMode = MODE_FINE;
            }
            app::SliderKnob::onDragMove(e);
            return;
        }

        if (dragMode == MODE_SWEEP) {
            applySweep(prevPos, sweepPos);
            return;
        }

        app::SliderKnob::onDragMove(e);
    }

    void onDragEnd(const DragEndEvent& e) override {
        if (e.button != GLFW_MOUSE_BUTTON_LEFT || dragMode != MODE_SWEEP) {
            dragMode = MODE_NONE;
            app::SliderKnob::onDragEnd(e);
            return;
        }

        // 劃線模式：本推桿也由劃線改值，undo 交給下方 ComplexAction。
        // 結束前暫時把本推桿值設回起始值，讓 Knob::onDragEnd 判定無變化而不另外推一筆
        // （同時完成游標解鎖等收尾），之後再設回劃線結果。
        engine::ParamQuantity* pq = getParamQuantity();
        float originNewValue = pq ? pq->getValue() : 0.f;
        if (pq) pq->setValue(originStartValue);
        app::SliderKnob::onDragEnd(e);
        if (pq) pq->setValue(originNewValue);

        if (module) {
            history::ComplexAction* complexAction = new history::ComplexAction;
            complexAction->name = "draw faders";
            for (const SweepEntry& entry : sweepEntries) {
                engine::ParamQuantity* q = entry.fader ? entry.fader->getParamQuantity() : nullptr;
                if (!q) continue;
                float newValue = q->getValue();
                if (newValue == entry.oldValue) continue;
                history::ParamChange* h = new history::ParamChange;
                h->name = "draw faders";
                h->moduleId = module->id;
                h->paramId = entry.paramId;
                h->oldValue = entry.oldValue;
                h->newValue = newValue;
                complexAction->push(h);
            }
            if (complexAction->isEmpty()) {
                delete complexAction;
            } else {
                APP->history->push(complexAction);
            }
        }

        sweepEntries.clear();
        dragMode = MODE_NONE;
    }

    void onDoubleClick(const DoubleClickEvent& e) override {
        // 回到 configParam 預設值，Rack resetAction 會推 ParamChange 供 undo
        if (getParamQuantity()) {
            resetAction();
            e.consume(this);
            return;
        }
        app::SliderKnob::onDoubleClick(e);
    }

    // 進入劃線模式：記錄同一模組所有同型推桿的起始值
    void beginSweep() {
        dragMode = MODE_SWEEP;
        sweepEntries.clear();
        if (!parent) return;
        for (widget::Widget* child : parent->children) {
            TSelf* fader = dynamic_cast<TSelf*>(child);
            if (!fader || fader->module != module) continue;
            engine::ParamQuantity* q = fader->getParamQuantity();
            if (!q) continue;
            SweepEntry entry;
            entry.fader = fader;
            entry.paramId = fader->paramId;
            // 本推桿用拖曳開始時的值（未決定階段可能已被相對拖動微改）
            entry.oldValue = (fader == static_cast<TSelf*>(this)) ? originStartValue : q->getValue();
            sweepEntries.push_back(entry);
        }
    }

    // 從 p0 到 p1（父層座標）的線段經過的每支推桿，依內插高度設值
    void applySweep(math::Vec p0, math::Vec p1) {
        float lo = std::fmin(p0.x, p1.x);
        float hi = std::fmax(p0.x, p1.x);
        for (const SweepEntry& entry : sweepEntries) {
            TSelf* fader = entry.fader;
            if (!fader) continue;
            float left = fader->box.pos.x;
            float right = fader->box.pos.x + fader->box.size.x;
            if (right < lo || left > hi) continue;

            float y;
            float dx = p1.x - p0.x;
            if (std::fabs(dx) < 1e-6f) {
                y = p1.y;
            } else {
                float cx = clamp(fader->box.pos.x + fader->box.size.x * 0.5f, lo, hi);
                float t = (cx - p0.x) / dx;
                y = p0.y + (p1.y - p0.y) * t;
            }
            setFromY(fader, y);
        }
    }

    // 父層座標 y 轉成推桿值：把手中心對齊 y
    static void setFromY(TSelf* fader, float parentY) {
        engine::ParamQuantity* q = fader->getParamQuantity();
        if (!q) return;
        float travel = fader->box.size.y - TSelf::HANDLE_HEIGHT;
        if (travel <= 0.f) return;
        float localY = parentY - fader->box.pos.y;
        float scaled = 1.f - (localY - TSelf::HANDLE_HEIGHT * 0.5f) / travel;
        q->setScaledValue(clamp(scaled, 0.f, 1.f));
    }
};

} // namespace widgets
} // namespace madzine
