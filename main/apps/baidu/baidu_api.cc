#include "apps/baidu/baidu_api.h"

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"

#include <algorithm>
#include <cctype>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <strings.h>

namespace baidu {
namespace {

constexpr char kTag[] = "baidu_api";
constexpr size_t kListResponseBytes = 14 * 1024;
constexpr size_t kMaxScanChunks = 6;
constexpr size_t kTlsLargestBlock = 16 * 1024;
constexpr size_t kTlsFreeBytes = 36 * 1024;

bool supported_extension(const char *name) {
    if (!name) return false;
    const char *dot = std::strrchr(name, '.');
    if (!dot || dot == name) return false;
    return !strcasecmp(dot, ".mp3") || !strcasecmp(dot, ".m4a") ||
           !strcasecmp(dot, ".aac") || !strcasecmp(dot, ".wav");
}

void shorten_utf8(const char *source, char *out, size_t capacity) {
    if (!out || !capacity) return;
    out[0] = '\0';
    if (!source) return;
    const size_t length = std::strlen(source);
    if (length < capacity) {
        std::memcpy(out, source, length + 1);
        return;
    }
    static const char ellipsis[] = "\xe2\x80\xa6";
    const char *dot = std::strrchr(source, '.');
    size_t extension = dot && dot != source && std::strlen(dot) <= 10
        ? std::strlen(dot) : 0;
    size_t room = capacity - 1;
    if (room < extension + 4) extension = 0;
    size_t keep = room - extension - (extension ? 3 : 0);
    while (keep && (static_cast<unsigned char>(source[keep]) & 0xc0) == 0x80) --keep;
    std::memcpy(out, source, keep);
    size_t used = keep;
    if (extension) {
        std::memcpy(out + used, ellipsis, 3);
        used += 3;
        std::memcpy(out + used, source + length - extension, extension);
        used += extension;
    }
    out[used] = '\0';
}

void copy_text(char *out, size_t capacity, const char *value) {
    if (!out || !capacity) return;
    if (!value) value = "";
    std::snprintf(out, capacity, "%s", value);
}

std::string url_encode(const char *value) {
    static const char hex[] = "0123456789ABCDEF";
    std::string result;
    if (!value) return "/";
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(value); *p; ++p) {
        if (std::isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') {
            result.push_back(static_cast<char>(*p));
        } else {
            result.push_back('%');
            result.push_back(hex[*p >> 4]);
            result.push_back(hex[*p & 0x0f]);
        }
    }
    return result;
}

const char *parent_folder(const char *path, char *out, size_t capacity) {
    copy_text(out, capacity, "我的网盘");
    if (!path || path[0] != '/') return out;
    const char *last = std::strrchr(path, '/');
    if (!last || last == path) return out;
    const char *start = last - 1;
    while (start > path && *start != '/') --start;
    if (*start == '/') ++start;
    const size_t length = static_cast<size_t>(last - start);
    if (!length || length >= capacity) return out;
    std::memcpy(out, start, length);
    out[length] = '\0';
    return out;
}

int token_errno(const cJSON *root) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, "errno");
    return cJSON_IsNumber(item) ? item->valueint : -100;
}

bool invalid_token_error(int code) { return code == 111 || code == -6; }

bool usable_json_number(const cJSON *item) {
    return cJSON_IsNumber(item) && item->valuedouble >= 1 &&
           item->valuedouble <= 9007199254740991.0;
}

int append_files(const cJSON *list, ListPage *page, bool *stopped, const char *folder) {
    const int count = cJSON_IsArray(list) ? cJSON_GetArraySize(list) : 0;
    *stopped = false;
    for (int i = 0; i < count; ++i) {
        const cJSON *entry = cJSON_GetArrayItem(list, i);
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(entry, "fs_id");
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(entry, "server_filename");
        const cJSON *is_dir = cJSON_GetObjectItemCaseSensitive(entry, "isdir");
        if (!usable_json_number(id) || !cJSON_IsString(name) || !name->valuestring[0])
            continue;
        const bool directory = cJSON_IsNumber(is_dir) && is_dir->valueint != 0;
        if (!directory && !supported_extension(name->valuestring)) continue;
        if (page->count >= static_cast<int>(kPageSize)) {
            *stopped = true;
            return i;
        }
        File &file = page->files[page->count++];
        file.fs_id = static_cast<uint64_t>(id->valuedouble);
        const cJSON *size = cJSON_GetObjectItemCaseSensitive(entry, "size");
        file.size = cJSON_IsNumber(size) ? static_cast<uint64_t>(size->valuedouble) : 0;
        file.is_dir = directory;
        file.playable = !directory;
        shorten_utf8(name->valuestring, file.name, sizeof(file.name));
        const cJSON *path = cJSON_GetObjectItemCaseSensitive(entry, "path");
        copy_text(file.path, sizeof(file.path), cJSON_IsString(path) ? path->valuestring : "");
        if (folder) copy_text(file.folder, sizeof(file.folder), folder);
        else parent_folder(file.path, file.folder, sizeof(file.folder));
    }
    return count;
}

}  // namespace

const char *result_text(Result result) {
    switch (result) {
        case Result::Ok: return "ok";
        case Result::Pending: return "pending";
        case Result::Cancelled: return "cancelled";
        case Result::NotConfigured: return "not configured";
        case Result::Unauthorized: return "unauthorized";
        case Result::Network: return "network";
        case Result::Api: return "api";
        case Result::NoMemory: return "no memory";
    }
    return "unknown";
}

void Client::set_cancel(Cancelled cancelled, void *context) {
    cancelled_ = cancelled;
    cancel_context_ = context;
}

bool Client::initialize() {
    error_.clear();
    configured_ = load_credentials(&credentials_);
    tokens_ = {};
    if (configured_) load_tokens(&tokens_);
    if (!configured_) error_ = "请先在手机设置中填写百度网盘 AppKey 和 SecretKey";
    return configured_;
}

Result Client::request(const std::string &url, std::string *body, std::string *error) {
    if (cancelled()) return Result::Cancelled;
    if (esp_get_free_heap_size() < kTlsFreeBytes ||
        heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < kTlsLargestBlock) {
        if (error) *error = "内存不足，无法建立 HTTPS 连接";
        return Result::NoMemory;
    }
    esp_http_client_config_t config{};
    config.url = url.c_str();
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.method = HTTP_METHOD_GET;
    config.timeout_ms = 12000;
    config.buffer_size = 1024;
    config.buffer_size_tx = 2048;
    config.disable_auto_redirect = true;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        if (error) *error = "无法创建 HTTPS 请求";
        return Result::NoMemory;
    }
    esp_http_client_set_header(client, "User-Agent", "pan.baidu.com");
    esp_http_client_set_header(client, "Accept-Encoding", "identity");
    Result result = Result::Network;
    if (esp_http_client_open(client, 0) == ESP_OK &&
        esp_http_client_fetch_headers(client) >= 0) {
        const int status = esp_http_client_get_status_code(client);
        if (body) body->clear();
        char chunk[512];
        for (;;) {
            if (cancelled()) {
                result = Result::Cancelled;
                break;
            }
            const int read = esp_http_client_read(client, chunk, sizeof(chunk));
            if (read < 0) {
                result = Result::Network;
                break;
            }
            if (!read) {
                result = status >= 200 && status < 300 ? Result::Ok : Result::Api;
                if (result == Result::Api && error)
                    *error = status == 401 || status == 403 ? "百度授权已失效" : "百度服务返回错误";
                break;
            }
            if (body) body->append(chunk, static_cast<size_t>(read));
            if (body && body->size() > kListResponseBytes) {
                result = Result::NoMemory;
                if (error) *error = "百度返回内容过大";
                break;
            }
        }
    } else {
        if (error) *error = "无法连接百度服务";
        result = Result::Network;
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    if (result == Result::Network || result == Result::NoMemory)
        ESP_LOGW(kTag, "request failed result=%s", result_text(result));
    return result;
}

Result Client::device_code(DeviceCode *out) {
    if (!out || !configured_) return Result::NotConfigured;
    out->device_code[0] = out->user_code[0] = out->qr_url[0] = '\0';
    const std::string url =
        "https://openapi.baidu.com/oauth/2.0/device/code"
        "?response_type=device_code&scope=basic%2Cnetdisk&client_id=" +
        url_encode(credentials_.appkey.c_str());
    std::string body, error;
    Result result = request(url, &body, &error);
    if (result != Result::Ok && result != Result::Api) {
        error_ = error;
        return result;
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    if (!root) {
        error_ = "百度授权响应格式错误";
        return Result::Api;
    }
    const cJSON *code = cJSON_GetObjectItemCaseSensitive(root, "device_code");
    const cJSON *user = cJSON_GetObjectItemCaseSensitive(root, "user_code");
    const cJSON *expires = cJSON_GetObjectItemCaseSensitive(root, "expires_in");
    const cJSON *interval = cJSON_GetObjectItemCaseSensitive(root, "interval");
    if (cJSON_IsString(code) && cJSON_IsString(user) && code->valuestring[0] &&
        user->valuestring[0]) {
        copy_text(out->device_code, sizeof(out->device_code), code->valuestring);
        copy_text(out->user_code, sizeof(out->user_code), user->valuestring);
        out->interval_seconds = cJSON_IsNumber(interval) && interval->valueint > 0
            ? interval->valueint : 5;
        out->expires_seconds = cJSON_IsNumber(expires) && expires->valueint > 0
            ? expires->valueint : 300;
        std::snprintf(out->qr_url, sizeof(out->qr_url),
                      "https://openapi.baidu.com/device?display=page&code=%s",
                      out->user_code);
        result = Result::Ok;
    } else {
        const cJSON *oauth_error = cJSON_GetObjectItemCaseSensitive(root, "error");
        error_ = cJSON_IsString(oauth_error) ? "百度拒绝当前 AppKey" : "无法获取百度授权码";
        result = Result::Api;
    }
    cJSON_Delete(root);
    return result;
}

Result Client::exchange_token(const std::string &url, Tokens *out) {
    std::string body, error;
    Result result = request(url, &body, &error);
    if (result != Result::Ok && result != Result::Api) {
        error_ = error;
        return result;
    }
    // OAuth reports authorization_pending with HTTP 400 and a JSON body, so
    // preserve and parse the body for API-level responses as well.
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    if (!root) {
        error_ = "百度令牌响应格式错误";
        return Result::Api;
    }
    const cJSON *access = cJSON_GetObjectItemCaseSensitive(root, "access_token");
    const cJSON *refresh = cJSON_GetObjectItemCaseSensitive(root, "refresh_token");
    const cJSON *oauth_error = cJSON_GetObjectItemCaseSensitive(root, "error");
    if (cJSON_IsString(access) && access->valuestring[0]) {
        out->access = access->valuestring;
        if (cJSON_IsString(refresh) && refresh->valuestring[0])
            out->refresh = refresh->valuestring;
        result = Result::Ok;
    } else if (cJSON_IsString(oauth_error) &&
               !std::strcmp(oauth_error->valuestring, "authorization_pending")) {
        result = Result::Pending;
    } else {
        error_ = cJSON_IsString(oauth_error) ? oauth_error->valuestring : "百度授权失败";
        result = Result::Api;
    }
    cJSON_Delete(root);
    return result;
}

Result Client::poll_device_token(const char *device_code, Tokens *out) {
    if (!configured_ || !device_code || !device_code[0] || !out)
        return Result::NotConfigured;
    std::string url =
        "https://openapi.baidu.com/oauth/2.0/token?grant_type=device_token&code=" +
        url_encode(device_code) + "&client_id=" +
        url_encode(credentials_.appkey.c_str()) + "&client_secret=" +
        url_encode(credentials_.secret.c_str());
    Result result = exchange_token(url, out);
    if (result == Result::Ok) {
        tokens_ = *out;
        save_tokens(tokens_);
    }
    return result;
}

Result Client::refresh(const std::string &seen) {
    if (tokens_.refresh.empty()) return Result::Unauthorized;
    if (!seen.empty() && tokens_.access != seen && !tokens_.access.empty())
        return Result::Ok;
    const std::string url =
        "https://openapi.baidu.com/oauth/2.0/token?grant_type=refresh_token&refresh_token=" +
        url_encode(tokens_.refresh.c_str()) + "&client_id=" +
        url_encode(credentials_.appkey.c_str()) + "&client_secret=" +
        url_encode(credentials_.secret.c_str());
    Tokens next;
    Result result = exchange_token(url, &next);
    if (result == Result::Ok) {
        tokens_ = next;
        save_tokens(tokens_);
    } else if (result == Result::Api) {
        logout();
        return Result::Unauthorized;
    }
    return result;
}

Result Client::list(Source source, const char *dir, int page, uint32_t start,
                    ListPage *out) {
    if (!out) return Result::NoMemory;
    *out = {};
    out->source = source;
    out->page = page;
    out->start = start;
    copy_text(out->dir, sizeof(out->dir), source == Source::Directory ? dir : "/");
    if (!configured_) return Result::NotConfigured;
    if (tokens_.access.empty()) return Result::Unauthorized;

    uint32_t cursor = start;
    bool api_more = true;
    for (size_t chunk = 0; chunk < kMaxScanChunks && api_more &&
                           out->count < static_cast<int>(kPageSize); ++chunk) {
        bool refreshed = false;
        Result result = Result::Network;
        for (int attempt = 0; attempt < 2; ++attempt) {
            std::string url;
            if (source == Source::AllAudio) {
                char part[768];
                const std::string access = url_encode(tokens_.access.c_str());
                std::snprintf(part, sizeof(part),
                    "https://pan.baidu.com/rest/2.0/xpan/multimedia?method=categorylist"
                    "&access_token=%s&category=2&parent_path=%%2F&recursion=1"
                    "&ext=mp3%%2Cwav%%2Cm4a%%2Caac&order=name&desc=0&start=%" PRIu32
                    "&limit=%u",
                    access.c_str(), cursor, static_cast<unsigned>(kPageSize));
                url = part;
            } else {
                const std::string encoded = url_encode(dir ? dir : "/");
                const std::string access = url_encode(tokens_.access.c_str());
                url.reserve(encoded.size() + access.size() + 192);
                url = "https://pan.baidu.com/rest/2.0/xpan/file?method=list"
                      "&access_token=" + access + "&dir=" + encoded +
                      "&order=name&desc=0&start=" + std::to_string(cursor) +
                      "&limit=" + std::to_string(kPageSize);
            }
            std::string body, error;
            result = request(url, &body, &error);
            if (result == Result::Cancelled) return result;
            if (result != Result::Ok) {
                error_ = error;
                break;
            }
            cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
            if (!root) {
                error_ = "百度文件列表格式错误";
                result = Result::Api;
                break;
            }
            const int code = token_errno(root);
            if (invalid_token_error(code) && !refreshed) {
                cJSON_Delete(root);
                refreshed = true;
                const Result refreshed_result = refresh(tokens_.access);
                if (refreshed_result == Result::Ok) continue;
                result = refreshed_result;
                break;
            }
            if (code == 0) {
                const cJSON *array = cJSON_GetObjectItemCaseSensitive(root, "list");
                const int raw = cJSON_IsArray(array) ? cJSON_GetArraySize(array) : 0;
                bool stopped = false;
                const char *base = dir && dir[0] ? std::strrchr(dir, '/') : nullptr;
                const char *folder = source == Source::Directory
                    ? (!dir || !dir[0] || !std::strcmp(dir, "/") ? "我的网盘"
                       : base && base[1] ? base + 1 : "我的网盘")
                    : nullptr;
                const int consumed = raw ? append_files(array, out, &stopped, folder) : 0;
                const cJSON *more = cJSON_GetObjectItemCaseSensitive(root, "has_more");
                api_more = stopped || (cJSON_IsNumber(more) ? more->valueint != 0
                                                            : raw >= static_cast<int>(kPageSize));
                cursor += static_cast<uint32_t>(consumed);
                result = Result::Ok;
            } else if (code == -9) {
                out->count = 0;
                api_more = false;
                result = Result::Ok;
            } else {
                error_ = "百度网盘列表读取失败";
                ESP_LOGW(kTag, "list errno=%d", code);
                result = Result::Api;
            }
            cJSON_Delete(root);
            break;
        }
        if (result != Result::Ok) {
            if (chunk == 0) return result;
            api_more = true;
            break;
        }
    }
    out->next_start = cursor;
    out->has_more = api_more;
    return Result::Ok;
}

Result Client::download_link(uint64_t fs_id, std::string *url) {
    if (!url) return Result::NoMemory;
    url->clear();
    if (!configured_) return Result::NotConfigured;
    if (tokens_.access.empty()) return Result::Unauthorized;
    bool refreshed = false;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const std::string access = url_encode(tokens_.access.c_str());
        const std::string request_url =
            "https://pan.baidu.com/rest/2.0/xpan/multimedia?method=filemetas"
            "&access_token=" + access + "&fsids=%5B" +
            std::to_string(fs_id) + "%5D&dlink=1";
        std::string body, error;
        Result result = request(request_url, &body, &error);
        if (result == Result::Cancelled) return result;
        if (result != Result::Ok) {
            error_ = error;
            return result;
        }
        cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
        if (!root) {
            error_ = "百度下载地址格式错误";
            return Result::Api;
        }
        const int code = token_errno(root);
        if (invalid_token_error(code) && !refreshed) {
            cJSON_Delete(root);
            refreshed = true;
            result = refresh(tokens_.access);
            if (result == Result::Ok) continue;
            return result;
        }
        const cJSON *file = cJSON_GetArrayItem(
            cJSON_GetObjectItemCaseSensitive(root, "list"), 0);
        const cJSON *dlink = cJSON_GetObjectItemCaseSensitive(file, "dlink");
        if (code == 0 && cJSON_IsString(dlink) &&
            !std::strncmp(dlink->valuestring, "https://", 8)) {
            *url = dlink->valuestring;
            url->push_back(std::strchr(dlink->valuestring, '?') ? '&' : '?');
            *url += "access_token=" + url_encode(tokens_.access.c_str());
            cJSON_Delete(root);
            return Result::Ok;
        }
        error_ = "无法获取百度下载地址";
        cJSON_Delete(root);
        return Result::Api;
    }
    return Result::Unauthorized;
}

void Client::logout() {
    tokens_ = {};
    clear_tokens();
}

}  // namespace baidu
