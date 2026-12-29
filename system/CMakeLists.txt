# Platform services of the product (IB15): the compiled game's view of the console at
# the register contract the game uses (bus, interrupts, DMA, Maple and memory card,
# GD-ROM and flash calls, PVR display lists, AICA voices and the state of the sound CPU
# that runs the compiled driver). No interpreter: see legacy/ for the validation build.
add_library(ib_system STATIC
    bus/boot_bus.cpp
    bus/services.cpp
    maple/vmu.cpp
    firmware/boot_firmware.cpp
    firmware/disc_boot.cpp
    pvr/pvr_ta.cpp
    pvr/pvr_render.cpp
    pvr/wide_picture.cpp
    pvr/middle_picture.cpp
    aica/arm7.cpp
    aica/aica.cpp aica/aica_voice.cpp)
target_include_directories(ib_system PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(ib_system PUBLIC ib_sh4_state ib_port ib_native_events ib_native_video ib_native_textures)

# The machine loop over the compiled images. The consumer links ib_game_image and one of
# ib_product_runtime (the game) or ib_legacy_hybrid (validation).
# sdk/: the hardware functions of the game's SDK, in C++ (IB15.5).
add_library(ib_system_machine STATIC machine/hybrid_machine.cpp machine/session_run.cpp machine/coverage.cpp machine/coverage_recorder.cpp sdk/timer.cpp sdk/g2.cpp sdk/g2_copy.cpp sdk/maple.cpp)
target_link_libraries(ib_system_machine PUBLIC ib_system ib_sh4_decoder)

# The product's answer to code outside the compiled images: an explicit error.
add_library(ib_product_runtime STATIC machine/hybrid_compiled_only.cpp aica/arm7_compiled_only.cpp)
target_link_libraries(ib_product_runtime PUBLIC ib_system_machine)
