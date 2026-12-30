idf_component_register(
    SRCS
        "main.c"
        "guitar_dsp.c"
        "guitar_ui.c"
        "strata_drums.c"
    INCLUDE_DIRS "."
    REQUIRES layer1
)
