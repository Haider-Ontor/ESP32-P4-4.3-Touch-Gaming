idf_component_register(SRCS "main.c" "gfx.c" "launcher.c" "td.c" "ttt.c" "fighter.c" "cricket.c" "chess.c" "shooter.c" "jungle.c" "app_switch.c"
                       PRIV_REQUIRES esp_hw_support app_update esp_driver_uart esp_driver_ppa esp_driver_gpio esp_lcd esp_timer nvs_flash waveshare__esp32_p4_wifi6_touch_lcd_4_3 espressif__esp_lcd_touch espressif__esp_codec_dev
                       INCLUDE_DIRS ".")
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -ffast-math -Wno-unused-function)
