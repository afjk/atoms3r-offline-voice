idf_component_register(SRCS "main.cpp" "klm.c" "../Koyori/src/koyori.cpp" "../Koyori/src/KoyoriVoice.cpp" "../Koyori/src/frontend/reading.cpp" INCLUDE_DIRS "." "../Koyori/src" PRIV_REQUIRES asr_s3 esp_timer esp_psram esp_driver_usb_serial_jtag vfs spi_flash esp_partition esp_rom fvad)
target_compile_definitions(${COMPONENT_LIB} PRIVATE KOYORI_ESP_DSP KLM_BPE=1 KLM_DIM=256 KLM_HEADS=8 KLM_FF=768)
