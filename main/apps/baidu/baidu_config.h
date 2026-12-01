#pragma once

#include <string>

namespace baidu {

struct Credentials {
    std::string appkey;
    std::string secret;
};

struct Tokens {
    std::string access;
    std::string refresh;
};

struct ConfigStatus {
    bool configured = false;
    bool authorized = false;
    char appkey_hint[24] = {};
};

bool credentials_valid(const std::string &appkey, const std::string &secret);
bool load_credentials(Credentials *out);
bool save_credentials(const std::string &appkey, const std::string &secret);
bool load_fixed_dir(std::string *out);
bool save_fixed_dir(const std::string &path);
void clear_fixed_dir();
bool load_tokens(Tokens *out);
bool save_tokens(const Tokens &tokens);
void clear_tokens();
void clear_all();
ConfigStatus status();

}  // namespace baidu
