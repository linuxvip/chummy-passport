#include "apps/baidu/baidu_config.h"

#include "mbedtls/sha256.h"
#include "nvs.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace baidu {
namespace {

constexpr char kConfigNamespace[] = "baidu_cfg";
constexpr char kAuthNamespace[] = "baidu_auth";
constexpr size_t kCredentialMax = 96;
constexpr size_t kTokenMax = 192;
constexpr size_t kFixedDirMax = 256;
std::mutex s_mutex;

bool readable_key(const std::string &value) {
    if (value.empty() || value.size() >= kCredentialMax) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return c >= 0x21 && c <= 0x7e;
    });
}

bool fixed_dir_valid(const std::string &path) {
    return path.size() > 1 && path.size() < kFixedDirMax && path.front() == '/';
}

bool read_string(nvs_handle_t handle, const char *key, char *out, size_t capacity) {
    if (!out || !capacity) return false;
    size_t length = capacity;
    out[0] = '\0';
    return nvs_get_str(handle, key, out, &length) == ESP_OK && out[0] != '\0';
}

bool fingerprint(const Credentials &credentials, char out[65]) {
    if (!credentials_valid(credentials.appkey, credentials.secret)) return false;
    unsigned char digest[32];
    const uint8_t lengths[2] = {
        static_cast<uint8_t>(credentials.appkey.size()),
        static_cast<uint8_t>(credentials.secret.size()),
    };
    mbedtls_sha256_context context;
    mbedtls_sha256_init(&context);
    const bool ok =
        mbedtls_sha256_starts(&context, 0) == 0 &&
        mbedtls_sha256_update(&context, lengths, sizeof(lengths)) == 0 &&
        mbedtls_sha256_update(&context,
                              reinterpret_cast<const unsigned char *>(credentials.appkey.data()),
                              credentials.appkey.size()) == 0 &&
        mbedtls_sha256_update(&context,
                              reinterpret_cast<const unsigned char *>(credentials.secret.data()),
                              credentials.secret.size()) == 0 &&
        mbedtls_sha256_finish(&context, digest) == 0;
    mbedtls_sha256_free(&context);
    if (!ok) return false;
    for (size_t i = 0; i < sizeof(digest); ++i) {
        std::snprintf(out + i * 2, 3, "%02x", digest[i]);
    }
    out[64] = '\0';
    return true;
}

bool stored_fingerprint_matches(nvs_handle_t config, const Credentials &credentials) {
    char saved[65];
    char current[65];
    if (!read_string(config, "fingerprint", saved, sizeof(saved)) ||
        !fingerprint(credentials, current)) return false;
    return std::strcmp(saved, current) == 0;
}

}  // namespace

bool credentials_valid(const std::string &appkey, const std::string &secret) {
    return readable_key(appkey) && readable_key(secret);
}

bool load_credentials(Credentials *out) {
    if (!out) return false;
    std::lock_guard<std::mutex> lock(s_mutex);
    nvs_handle_t handle;
    if (nvs_open(kConfigNamespace, NVS_READONLY, &handle) != ESP_OK) return false;
    char appkey[kCredentialMax], secret[kCredentialMax];
    const bool ok = read_string(handle, "appkey", appkey, sizeof(appkey)) &&
                    read_string(handle, "secret", secret, sizeof(secret));
    nvs_close(handle);
    if (!ok || !credentials_valid(appkey, secret)) return false;
    out->appkey = appkey;
    out->secret = secret;
    return true;
}

bool save_credentials(const std::string &appkey, const std::string &secret) {
    if (!credentials_valid(appkey, secret)) return false;
    std::lock_guard<std::mutex> lock(s_mutex);

    Credentials previous;
    nvs_handle_t config;
    if (nvs_open(kConfigNamespace, NVS_READWRITE, &config) != ESP_OK) return false;
    char old_key[kCredentialMax], old_secret[kCredentialMax];
    const bool had_previous =
        read_string(config, "appkey", old_key, sizeof(old_key)) &&
        read_string(config, "secret", old_secret, sizeof(old_secret));
    const bool changed = !had_previous || appkey != old_key || secret != old_secret;

    Credentials next{appkey, secret};
    char digest[65];
    const bool ok = fingerprint(next, digest) &&
        nvs_set_str(config, "appkey", appkey.c_str()) == ESP_OK &&
        nvs_set_str(config, "secret", secret.c_str()) == ESP_OK &&
        nvs_set_str(config, "fingerprint", digest) == ESP_OK &&
        nvs_commit(config) == ESP_OK;
    nvs_close(config);
    if (!ok) return false;

    if (changed) {
        nvs_handle_t auth;
        if (nvs_open(kAuthNamespace, NVS_READWRITE, &auth) == ESP_OK) {
            nvs_erase_all(auth);
            nvs_commit(auth);
            nvs_close(auth);
        }
        nvs_handle_t current;
        if (nvs_open(kConfigNamespace, NVS_READWRITE, &current) == ESP_OK) {
            nvs_erase_key(current, "fixed_dir");
            nvs_commit(current);
            nvs_close(current);
        }
    }
    return true;
}

bool load_fixed_dir(std::string *out) {
    if (!out) return false;
    out->clear();
    std::lock_guard<std::mutex> lock(s_mutex);
    nvs_handle_t handle;
    if (nvs_open(kConfigNamespace, NVS_READONLY, &handle) != ESP_OK) return false;
    char path[kFixedDirMax];
    const bool ok = read_string(handle, "fixed_dir", path, sizeof(path));
    nvs_close(handle);
    if (!ok || !fixed_dir_valid(path)) return false;
    *out = path;
    return true;
}

bool save_fixed_dir(const std::string &path) {
    if (!fixed_dir_valid(path)) return false;
    std::lock_guard<std::mutex> lock(s_mutex);
    nvs_handle_t handle;
    if (nvs_open(kConfigNamespace, NVS_READWRITE, &handle) != ESP_OK) return false;
    const bool ok = nvs_set_str(handle, "fixed_dir", path.c_str()) == ESP_OK &&
                    nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return ok;
}

void clear_fixed_dir() {
    std::lock_guard<std::mutex> lock(s_mutex);
    nvs_handle_t handle;
    if (nvs_open(kConfigNamespace, NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_erase_key(handle, "fixed_dir");
    nvs_commit(handle);
    nvs_close(handle);
}

bool load_tokens(Tokens *out) {
    if (!out) return false;
    std::lock_guard<std::mutex> lock(s_mutex);
    nvs_handle_t config;
    if (nvs_open(kConfigNamespace, NVS_READONLY, &config) != ESP_OK) return false;
    char appkey[kCredentialMax], secret[kCredentialMax];
    Credentials credentials;
    const bool have_credentials =
        read_string(config, "appkey", appkey, sizeof(appkey)) &&
        read_string(config, "secret", secret, sizeof(secret));
    if (have_credentials) {
        credentials.appkey = appkey;
        credentials.secret = secret;
    }
    const bool matching = have_credentials && stored_fingerprint_matches(config, credentials);
    nvs_close(config);
    if (!matching) return false;

    nvs_handle_t auth;
    if (nvs_open(kAuthNamespace, NVS_READONLY, &auth) != ESP_OK) return false;
    char access[kTokenMax], refresh[kTokenMax];
    const bool ok = read_string(auth, "access", access, sizeof(access)) &&
                    read_string(auth, "refresh", refresh, sizeof(refresh));
    nvs_close(auth);
    if (!ok) return false;
    out->access = access;
    out->refresh = refresh;
    return true;
}

bool save_tokens(const Tokens &tokens) {
    if (tokens.access.empty() || tokens.access.size() >= kTokenMax ||
        tokens.refresh.size() >= kTokenMax) return false;
    std::lock_guard<std::mutex> lock(s_mutex);
    nvs_handle_t handle;
    if (nvs_open(kAuthNamespace, NVS_READWRITE, &handle) != ESP_OK) return false;
    bool ok = nvs_set_str(handle, "access", tokens.access.c_str()) == ESP_OK;
    if (ok && !tokens.refresh.empty()) ok = nvs_set_str(handle, "refresh", tokens.refresh.c_str()) == ESP_OK;
    else if (ok) nvs_erase_key(handle, "refresh");
    if (ok) ok = nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return ok;
}

void clear_tokens() {
    std::lock_guard<std::mutex> lock(s_mutex);
    nvs_handle_t handle;
    if (nvs_open(kAuthNamespace, NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_erase_all(handle);
    nvs_commit(handle);
    nvs_close(handle);
}

void clear_all() {
    std::lock_guard<std::mutex> lock(s_mutex);
    for (const char *name : {kConfigNamespace, kAuthNamespace}) {
        nvs_handle_t handle;
        if (nvs_open(name, NVS_READWRITE, &handle) != ESP_OK) continue;
        nvs_erase_all(handle);
        nvs_commit(handle);
        nvs_close(handle);
    }
}

ConfigStatus status() {
    ConfigStatus result;
    Credentials credentials;
    result.configured = load_credentials(&credentials);
    if (result.configured) {
        const size_t length = credentials.appkey.size();
        const size_t prefix = std::min<size_t>(4, length);
        const size_t suffix = std::min<size_t>(4, length - prefix);
        std::snprintf(result.appkey_hint, sizeof(result.appkey_hint), "%.*s…%s",
                      static_cast<int>(prefix), credentials.appkey.c_str(),
                      credentials.appkey.c_str() + length - suffix);
    }
    Tokens tokens;
    result.authorized = result.configured && load_tokens(&tokens);
    return result;
}

}  // namespace baidu
