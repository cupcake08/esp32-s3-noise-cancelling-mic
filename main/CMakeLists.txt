idf_component_register(
    SRCS 
        "main.c"
        "dsp.c"
        "i2s_mic.c"
        "usb_audio.c"
        "fft_processing.c"
        "pir_sensor.c"
        "serial_output.c"
        "ble_output.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_gpio driver esp-dsp esp_timer bt nvs_flash
)
