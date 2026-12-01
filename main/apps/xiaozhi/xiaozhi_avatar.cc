#include "apps/xiaozhi/xiaozhi_avatar.h"
#include "launcher/settings.h"

xiaozhi_avatar_t xiaozhi_avatar_get(void) {
    return settings_get_xiaozhi_avatar();
}
