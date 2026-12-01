idf_component_register(
    EMBED_FILES "apps/home/cities.json.gz"
    SRCS
        "main.cc"
        "device_control.cc"
        "device_control_mcp.cc"
        "voice_intent.cc"
        "apps/lists/list_service.cc"
        "apps/lists/list_mcp.cc"
        "apps/lists/app_lists.cc"
        "apps/aihot/aihot_news.cc"
        "apps/aihot/aihot_mcp.cc"
        "apps/reminders/reminder_core.cc"
        "apps/reminders/reminder_service.cc"
        "apps/reminders/reminder_mcp.cc"
        "apps/reminders/app_reminders.cc"
        "apps/bazi/bazi_almanac.c"
        "apps/bazi/bazi_core.c"
        "apps/bazi/app_bazi.cc"
        "apps/liuyao/liuyao_core.c"
        "apps/liuyao/app_liuyao.cc"
        "apps/calendar/calendar_core.c"
        "apps/calendar/app_calendar.cc"
        "apps/xinghai/xinghai_core.c"
        "apps/xinghai/app_xinghai.cc"
        "apps/remote/app_remote.cc"
        "apps/remote/remote_ui.cc"
        "apps/remote/ble_hid_remote.cc"
        "apps/xiaozhi/opus_encoder_storage.cc"
        "boot_chime.c"
        "ui_sfx.c"
        "ui_sfx_tone.c"
        "boot_splash.c"
        "launcher/launcher.cc"
        "launcher/network_launcher.cc"
        "launcher/sleep_timer.cc"
        "launcher/app_registry.cc"
        "launcher/wifi_setup.cc"
        "launcher/wifi_picker.cc"
        "launcher/network_diagnostics.cc"
        "launcher/settings.cc"
        "launcher/power.cc"
        "launcher/system_overlay.cc"
        "fonts/buddy_font_16.c"
        "fonts/boot_title_24.c"
        "fonts/ganzhi_font_20.c"
        "fonts/ganzhi_font_13.c"
        "fonts/ganzhi_font_12.c"
        "fonts/launcher_font_12.c"
        "fonts/launcher_title_20.c"
        "fonts/calendar_font_9.c"
        "fonts/liuyao_font_12.c"
        "fonts/liuyao_title_20.c"
        "fonts/liuyao_hidden_font_9.c"
        "fonts/ui_font_20.c"
        "fonts/ui_digits_32.c"
        "apps/radio/app_radio.cc"
        "apps/radio/radio_catalog.cc"
        "apps/radio/radio_player.cc"
        "apps/radio/radio_source.cc"
        "apps/radio/radio_ui.cc"
        "apps/voice/time_sync.c"
        "ui/ui_pixel.c"
        "ui/ui_capture.c"
        "apps/voice/nvs_settings.c"
        "apps/xiaozhi/xiaozhi_protocol.cc"
        "apps/xiaozhi/xiaozhi_audio.cc"
        "apps/xiaozhi/xiaozhi_ui.cc"
        "apps/xiaozhi/xiaozhi_face.cc"
        "apps/xiaozhi/xiaozhi_avatar.cc"
        "apps/xiaozhi/livliv_assets.cc"
        "apps/xiaozhi/xiaozhi_store.cc"
        "apps/xiaozhi/xiaozhi_ota.cc"
        "apps/xiaozhi/app_xiaozhi.cc"
        "apps/baidu/app_baidu.cc"
        "apps/baidu/baidu_api.cc"
        "apps/baidu/baidu_config.cc"
        "apps/baidu/baidu_player.cc"
        "apps/baidu/baidu_ui.cc"
        "apps/netease/app_netease.cc"
        "apps/netease/netease_api.cc"
        "apps/netease/netease_voice_search.cc"
        "apps/netease/netease_json.cc"
        "apps/netease/netease_lyrics.cc"
        "apps/netease/netease_player.cc"
        "apps/netease/netease_ui.cc"
        "apps/home/home_profile.c"
        "apps/home/home_photo.c"
        "apps/home/home_clock.c"
        "apps/home/home_almanac.c"
        "apps/home/home_weather.c"
        "apps/home/home_daily_quote.c"
        "apps/home/home_upload.cc"
        "apps/home/app_home.cc"
    INCLUDE_DIRS
        "."
        "launcher"
        "apps"
        "apps/radio"
        "apps/voice"
        "apps/xiaozhi"
        "apps/home"
        "apps/bazi"
        "apps/liuyao"
        "apps/calendar"
        "apps/xinghai"
        "apps/remote"
        "apps/baidu"
        "ui"
        "fonts"
    REQUIRES
        bsp
        esp-wifi-connect
        esp_wifi
        nvs_flash
        esp_http_client
        esp_websocket_client
        json
        mbedtls
        esp_codec_dev
        esp_audio_codec
        bt
        esp_timer
        esp_pm
        spi_flash
        esp_driver_usb_serial_jtag
        esp_http_server
        esp_app_format
        spiffs
        lwip
)

target_link_options(${COMPONENT_LIB} INTERFACE
    "-Wl,--undefined=__wrap_opus_encoder_create,--undefined=__wrap_opus_encoder_destroy"
    "-Wl,--wrap=opus_encoder_create,--wrap=opus_encoder_destroy")

# Phone setup page: gzip at build time (mtime 0, reproducible); served as-is.
idf_build_get_property(python PYTHON)
set(phone_setup_html "${CMAKE_CURRENT_SOURCE_DIR}/apps/home/phone_setup.html")
set(phone_setup_gz "${CMAKE_CURRENT_BINARY_DIR}/phone_setup.html.gz")
add_custom_command(OUTPUT "${phone_setup_gz}"
    COMMAND "${python}" -c "import gzip,sys;open(sys.argv[2],'wb').write(gzip.compress(open(sys.argv[1],'rb').read(),9,mtime=0))"
            "${phone_setup_html}" "${phone_setup_gz}"
    DEPENDS "${phone_setup_html}"
    VERBATIM)
add_custom_target(phone_setup_gz DEPENDS "${phone_setup_gz}")
add_dependencies(${COMPONENT_LIB} phone_setup_gz)
target_add_binary_data(${COMPONENT_LIB} "${phone_setup_gz}" BINARY)

if(PASSPORT_RADIO_HLS_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PASSPORT_RADIO_HLS_TEST=1)
endif()
