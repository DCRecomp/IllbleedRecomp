# Validation and tools only (IB15): the interpreters the compiled code replaced and the raw
# GDI reader. Illbleed.exe links none of these (ib15_product_roles checks its linker map).
add_library(ib_legacy_disc STATIC disc/gdi_disc.cpp)
target_link_libraries(ib_legacy_disc PUBLIC ib_system ib_port)

# IB03 single-step SH-4 interpreter.
add_library(ib_legacy_sh4_interpreter STATIC "${PROJECT_SOURCE_DIR}/translator/sh4/src/cpu.cpp")
target_link_libraries(ib_legacy_sh4_interpreter PUBLIC ib_sh4_decoder)
# Reference ARM7 interpreter (synthetic programs, code outside the compiled driver).
add_library(ib_legacy_arm7_interpreter STATIC interpreters/arm7_interpreter.cpp)
target_link_libraries(ib_legacy_arm7_interpreter PUBLIC ib_system)

# Validation machine: code outside the compiled images falls back to the interpreters.
add_library(ib_legacy_hybrid STATIC interpreters/hybrid_interpreter.cpp)
target_link_libraries(ib_legacy_hybrid PUBLIC ib_system_machine ib_legacy_sh4_interpreter ib_legacy_arm7_interpreter
                      ib_legacy_disc)

# Device tests and tools: the services with the reference interpreter and the GDI reader.
add_library(ib_legacy_boot INTERFACE)
target_link_libraries(ib_legacy_boot INTERFACE ib_system ib_legacy_disc ib_legacy_arm7_interpreter)
