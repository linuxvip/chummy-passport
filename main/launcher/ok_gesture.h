#pragma once
#include "apps/app_base.h"

// Lives on the existing ADC task's stack. Resolve gestures at sample time,
// before the input queue can be delayed by network/audio teardown. Buttons in
// the mask delay their click by the double-click window; all others remain
// immediate.
class DoubleClickGesture {
public:
    explicit constexpr DoubleClickGesture(uint8_t button_mask) : mask_(button_mask) {}

    // 300 ms made every confirmation feel stalled. A 180 ms inter-press
    // window retains exclusive double-clicks while shortening single clicks.
    static constexpr int64_t kDoubleUs = 180000;

    template<class Emit>
    void poll(int64_t now, passport_app_id_t app, Emit emit) {
        if (pending_ && app != owner_) {
            pending_ = false;
            discard_tail_ = second_down_;
            second_down_ = false;
        }
        if (pending_ && !second_down_ && now - released_at_ >= kDoubleUs) flush(emit);
    }

    template<class Emit>
    void event(uint8_t button, app_btn_event_t event, uint16_t mv,
               int64_t now, passport_app_id_t app, Emit emit) {
        poll(now, app, emit);
        if (!(mask_ & (1u << button))) {
            // A different key ends the double-click opportunity. Preserve
            // input order instead of applying the pending click to a later row.
            if (event == BTN_EVT_PRESS) flush(emit);
            emit(button, event, mv);
            return;
        }
        if (event == BTN_EVT_PRESS) {
            if (pending_ && pending_button_ != button) flush(emit);
            discard_tail_ = false;
            second_down_ = pending_;
            owner_ = app;
            emit(button, event, mv); // wake screen immediately, without a click
        } else if (discard_tail_) {
            if (event == BTN_EVT_RELEASE) discard_tail_ = false;
        } else if (event == BTN_EVT_CLICK) {
            if (app != owner_) {
                pending_ = second_down_ = false;
                discard_tail_ = true;
                return; // foreground changed while the button was held
            }
            if (second_down_) {
                pending_ = second_down_ = false;
                discard_tail_ = true;
                emit(button, BTN_EVT_DOUBLE, mv);
            } else {
                pending_ = true;
                owner_ = app;
                released_at_ = now;
                mv_ = mv;
                pending_button_ = button;
            }
        } else if (event == BTN_EVT_LONG) {
            // Single then hold means Back/power, never a delayed click on the
            // parent page. LONG_UP/RELEASE keep their existing semantics.
            pending_ = second_down_ = false;
            emit(button, event, mv);
        } else if (event != BTN_EVT_RELEASE || !pending_) {
            emit(button, event, mv);
        }
    }

private:
    template<class Emit> void flush(Emit emit) {
        if (!pending_) return;
        pending_ = second_down_ = false;
        emit(pending_button_, BTN_EVT_CLICK, mv_);
        emit(pending_button_, BTN_EVT_RELEASE, mv_);
    }
    uint8_t mask_;
    int64_t released_at_ = 0;
    passport_app_id_t owner_ = APP_ID_COUNT;
    uint16_t mv_ = 0;
    uint8_t pending_button_ = BSP_BTN_OK;
    bool pending_ = false, second_down_ = false, discard_tail_ = false;
};

class OkGesture : public DoubleClickGesture {
public:
    constexpr OkGesture() : DoubleClickGesture(1u << BSP_BTN_OK) {}
};
