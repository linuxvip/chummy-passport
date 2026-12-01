#pragma once

#include "apps/xiaozhi/xiaozhi_avatar.h"
#include "lvgl.h"

#include <cstdint>

namespace xiaozhi::face::assets {

enum class PortraitFrame : uint8_t {
    Calm,
    Blink,
    Happy,
    Speaking,
    Alert,
    Confident,
    Count,
};

const lv_image_dsc_t *portrait(xiaozhi_avatar_t avatar, PortraitFrame frame);
const lv_image_dsc_t *mini_portrait(xiaozhi_avatar_t avatar);

}  // namespace xiaozhi::face::assets
