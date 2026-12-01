#pragma once

#include "apps/baidu/baidu_config.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace baidu {

enum class Result : uint8_t {
    Ok,
    Pending,
    Cancelled,
    NotConfigured,
    Unauthorized,
    Network,
    Api,
    NoMemory,
};

enum class Source : uint8_t { Directory, AllAudio };

constexpr size_t kPageSize = 12;
constexpr size_t kNameBytes = 96;
constexpr size_t kFolderBytes = 40;
constexpr size_t kPathBytes = 256;

struct File {
    uint64_t fs_id = 0;
    uint64_t size = 0;
    bool is_dir = false;
    bool playable = false;
    char name[kNameBytes] = {};
    char folder[kFolderBytes] = {};
    char path[kPathBytes] = {};
};

struct ListPage {
    Source source = Source::AllAudio;
    int page = 0;
    uint32_t start = 0;
    uint32_t next_start = 0;
    bool has_more = false;
    int count = 0;
    File files[kPageSize] = {};
    char dir[kPathBytes] = {};
};

struct DeviceCode {
    char device_code[kNameBytes] = {};
    char user_code[64] = {};
    char qr_url[kPathBytes] = {};
    int interval_seconds = 5;
    int expires_seconds = 300;
};

using Cancelled = bool (*)(void *context);

class Client {
public:
    void set_cancel(Cancelled cancelled, void *context);
    bool initialize();
    bool configured() const { return configured_; }
    bool authorized() const { return !tokens_.access.empty(); }
    const std::string &appkey() const { return credentials_.appkey; }
    const std::string &refresh_token() const { return tokens_.refresh; }
    Result device_code(DeviceCode *out);
    Result poll_device_token(const char *device_code, Tokens *out);
    Result list(Source source, const char *dir, int page, uint32_t start, ListPage *out);
    Result download_link(uint64_t fs_id, std::string *url);
    void logout();
    void set_error(const char *message) { error_ = message ? message : ""; }
    const std::string &error() const { return error_; }

private:
    Result refresh(const std::string &seen);
    bool cancelled() const { return cancelled_ && cancelled_(cancel_context_); }
    Result exchange_token(const std::string &url, Tokens *out);
    Result request(const std::string &url, std::string *body, std::string *error);

    Credentials credentials_;
    Tokens tokens_;
    bool configured_ = false;
    Cancelled cancelled_ = nullptr;
    void *cancel_context_ = nullptr;
    std::string error_;
};

const char *result_text(Result result);

}  // namespace baidu
