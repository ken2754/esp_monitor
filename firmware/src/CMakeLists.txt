idf_component_register(
    SRCS
        "main.c"
        "lcd.c"
        "gfx.c"
        "telemetry.c"
        "ui.c"
    INCLUDE_DIRS "."
    REQUIRES driver esp_timer json nvs_flash
)
