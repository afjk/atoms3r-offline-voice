idf_component_register(SRCS "main.cpp" "face_ui.cpp" "klm.c" "../Koyori/src/koyori.cpp" "../Koyori/src/KoyoriVoice.cpp" "../Koyori/src/frontend/reading.cpp" INCLUDE_DIRS "." "../Koyori/src" PRIV_REQUIRES asr_s3 esp_timer esp_psram esp_driver_usb_serial_jtag esp_driver_i2s vfs spi_flash esp_partition esp_rom fvad nvs_flash)
target_compile_definitions(${COMPONENT_LIB} PRIVATE KOYORI_ESP_DSP KLM_BPE=1 KLM_DIM=256 KLM_HEADS=8 KLM_FF=768)

target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=i2s_channel_enable")

# Fit the experimental memory layer without resizing model partitions. Core inference remains optimized for performance.
set_source_files_properties("main.cpp" "../Koyori/src/frontend/reading.cpp" "../Koyori/src/KoyoriVoice.cpp" PROPERTIES COMPILE_OPTIONS "-Os")

# Quiet boot used for unattended hardware validation; normal builds speak.
if(ATOM_HANDSFREE_QUIET_BOOT)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ATOM_HANDSFREE_QUIET_BOOT)
endif()
