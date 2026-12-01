"""Host-test the Baidu OAuth, list, refresh and download-link state machine."""

from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
HEADERS = {
    "esp_crt_bundle.h": "#pragma once\ninline int esp_crt_bundle_attach(void*) { return 0; }\n",
    "esp_heap_caps.h": r'''
#pragma once
#include <cstddef>
#define MALLOC_CAP_8BIT 1
inline std::size_t esp_get_free_heap_size(){return 120000;}
inline std::size_t heap_caps_get_largest_free_block(int){return 50000;}
''',
    "esp_log.h": r'''
#pragma once
#include <cstdio>
#define ESP_LOGW(tag,...) do{(void)tag;printf(__VA_ARGS__);puts("");}while(0)
''',
    "esp_http_client.h": r'''
#pragma once
#include <cstddef>
using esp_err_t=int;
constexpr int ESP_OK=0;
struct Http;
using esp_http_client_handle_t=Http*;
enum {HTTP_METHOD_GET=0};
struct esp_http_client_config_t {
  const char* url;
  int (*crt_bundle_attach)(void*);
  int method;
  int timeout_ms;
  int buffer_size;
  int buffer_size_tx;
  bool disable_auto_redirect;
};
Http* esp_http_client_init(const esp_http_client_config_t*);
int esp_http_client_open(Http*,int);
int esp_http_client_fetch_headers(Http*);
int esp_http_client_get_status_code(Http*);
void esp_http_client_set_header(Http*,const char*,const char*);
int esp_http_client_read(Http*,char*,int);
bool esp_http_client_is_complete_data_received(Http*);
void esp_http_client_close(Http*);
void esp_http_client_cleanup(Http*);
''',
}

TEST = r'''
#include "apps/baidu/baidu_api.h"
#include "esp_http_client.h"
#include <cassert>
#include <cstring>
#include <string>

struct Http {
    std::string url, body;
    int status=200;
    size_t offset=0;
};

static int token_polls=0;
static int list_calls=0;
static int refreshed_lists=0;
static bool load_saved_tokens=false;
static baidu::Tokens saved_tokens;

namespace baidu {
bool credentials_valid(const std::string& key,const std::string& secret){
    return !key.empty()&&!secret.empty();
}
bool load_credentials(Credentials *out){
    *out={"test-app-key","test-app-secret"};return true;
}
bool save_credentials(const std::string&,const std::string&){return true;}
bool load_tokens(Tokens *out){
    if(!load_saved_tokens)return false;
    *out=saved_tokens;return true;
}
bool save_tokens(const Tokens& tokens){saved_tokens=tokens;load_saved_tokens=true;return true;}
void clear_tokens(){saved_tokens={};load_saved_tokens=false;}
void clear_all(){clear_tokens();}
ConfigStatus status(){return {};}
}

static void prepare(Http *http){
    http->offset=0;
    const std::string &u=http->url;
    if(u.find("oauth/2.0/device/code")!=std::string::npos){
        http->status=200;
        http->body=R"({"device_code":"dev-code","user_code":"ABCD-EFGH","expires_in":300,"interval":1})";
    }else if(u.find("grant_type=device_token")!=std::string::npos){
        http->status=++token_polls==1?400:200;
        http->body=token_polls==1
            ?R"({"error":"authorization_pending"})"
            :R"({"access_token":"access-new","refresh_token":"refresh-new"})";
    }else if(u.find("grant_type=refresh_token")!=std::string::npos){
        http->status=200;
        http->body=R"({"access_token":"access-refreshed","refresh_token":"refresh-2"})";
    }else if(u.find("method=categorylist")!=std::string::npos){
        ++list_calls;
        if(saved_tokens.access=="access-old"&&list_calls==1){
            http->status=200;
            http->body=R"({"errno":111})";
        }else{
            if(saved_tokens.access=="access-refreshed")++refreshed_lists;
            http->status=200;
            http->body=R"({"errno":0,"has_more":0,"list":[)"
                R"({"fs_id":1,"server_filename":"song.mp3","isdir":0,"size":1234,"path":"/音乐/song.mp3"},)"
                R"({"fs_id":2,"server_filename":"cover.jpg","isdir":0,"size":9,"path":"/音乐/cover.jpg"},)"
                R"({"fs_id":3,"server_filename":"子目录","isdir":1,"path":"/音乐/子目录"}]})";
        }
    }else if(u.find("method=filemetas")!=std::string::npos){
        http->status=200;
        http->body=R"({"errno":0,"list":[{"dlink":"https://cdn.test/audio?sign=1"}]})";
    }else{
        http->status=404;
        http->body=R"({"error":"not_found"})";
    }
}

Http* esp_http_client_init(const esp_http_client_config_t *cfg){
    auto *http=new Http;http->url=cfg->url;return http;
}
int esp_http_client_open(Http *http,int){prepare(http);return 0;}
int esp_http_client_fetch_headers(Http*){return 1;}
int esp_http_client_get_status_code(Http *http){return http->status;}
void esp_http_client_set_header(Http*,const char*,const char*){}
int esp_http_client_read(Http *http,char *out,int capacity){
    const size_t left=http->body.size()-http->offset;
    if(!left)return 0;
    const size_t count=std::min<size_t>(left,std::min<size_t>(capacity,37));
    std::memcpy(out,http->body.data()+http->offset,count);
    http->offset+=count;
    return int(count);
}
bool esp_http_client_is_complete_data_received(Http *http){return http->offset==http->body.size();}
void esp_http_client_close(Http*){}
void esp_http_client_cleanup(Http *http){delete http;}

int main(){
    using namespace baidu;
    Client client;
    assert(client.initialize());
    DeviceCode code;
    assert(client.device_code(&code)==Result::Ok);
    assert(!std::strcmp(code.user_code,"ABCD-EFGH"));
    assert(std::strstr(code.qr_url,"code=ABCD-EFGH"));

    Tokens tokens;
    assert(client.poll_device_token(code.device_code,&tokens)==Result::Pending);
    assert(client.poll_device_token(code.device_code,&tokens)==Result::Ok);
    assert(tokens.access=="access-new"&&tokens.refresh=="refresh-new");
    assert(saved_tokens.access=="access-new");

    ListPage page;
    assert(client.list(Source::AllAudio,"/",0,0,&page)==Result::Ok);
    assert(page.count==2);
    assert(!page.files[0].is_dir&&page.files[0].playable);
    assert(!std::strcmp(page.files[0].name,"song.mp3"));
    assert(!std::strcmp(page.files[0].folder,"音乐"));
    assert(page.files[1].is_dir&&!page.files[1].playable);

    std::string url;
    assert(client.download_link(1,&url)==Result::Ok);
    assert(url=="https://cdn.test/audio?sign=1&access_token=access-new");

    load_saved_tokens=true;
    saved_tokens={"access-old","refresh-old"};
    token_polls=0;list_calls=0;refreshed_lists=0;
    Client expired;
    assert(expired.initialize());
    assert(expired.list(Source::AllAudio,"/",0,0,&page)==Result::Ok);
    assert(saved_tokens.access=="access-refreshed");
    assert(saved_tokens.refresh=="refresh-2");
    assert(refreshed_lists==1);
}
'''

with tempfile.TemporaryDirectory(prefix="baidu-api-") as temporary:
    tmp = Path(temporary)
    for name, source in HEADERS.items():
        path = tmp / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(source, encoding="utf-8")
    (tmp / "test.cc").write_text(TEST, encoding="utf-8")
    subprocess.run(
        ["cc", "-std=c11", "-w", "-c",
         str(ROOT / "tests/vendor/cjson/cJSON.c"), "-o", str(tmp / "cjson.o")],
        check=True,
    )
    subprocess.run(
        ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
         "-Wno-missing-field-initializers",
         "-I" + str(tmp), "-I" + str(ROOT / "main"),
         "-I" + str(ROOT / "tests/vendor/cjson"),
         str(tmp / "test.cc"), str(ROOT / "main/apps/baidu/baidu_api.cc"),
         str(tmp / "cjson.o"), "-o", str(tmp / "test")],
        check=True,
    )
    subprocess.run([str(tmp / "test")], check=True)

print("Baidu API: device-code pending, tokens, list filters, refresh and dlink PASS")
