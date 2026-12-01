#pragma once

// User-selectable LivLiv companion. The numeric values are persisted in NVS.
typedef enum {
    XIAOZHI_AVATAR_NANA = 0,
    XIAOZHI_AVATAR_MIRA = 1,
    XIAOZHI_AVATAR_STELLA = 2,
    XIAOZHI_AVATAR_COUNT,
} xiaozhi_avatar_t;

static inline const char *xiaozhi_avatar_name(xiaozhi_avatar_t avatar) {
    switch (avatar) {
    case XIAOZHI_AVATAR_NANA: return "Nana";
    case XIAOZHI_AVATAR_STELLA: return "Stella";
    case XIAOZHI_AVATAR_MIRA:
    default: return "Mira";
    }
}

xiaozhi_avatar_t xiaozhi_avatar_get(void);
