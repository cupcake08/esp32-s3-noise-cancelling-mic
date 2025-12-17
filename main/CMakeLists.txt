idf_component_register(
    SRCS 
        "mic_test.c"
        "dsp.c"
        "i2s_mic.c"
        "usb_audio.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_gpio driver
)
