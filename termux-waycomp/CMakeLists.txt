cmake_minimum_required(VERSION 3.20)
project(termux-waycomp VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(Threads REQUIRED)

add_library(waycomp_core STATIC
    src/ipc_wire.c
    src/drm_virt.c
    src/damage_ring.c
    src/diag_counters.c
    src/wl_surface_state.c
    src/dmabuf_validator.c
)
target_include_directories(waycomp_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(waycomp_core PRIVATE -Wall -Wextra -Werror)
target_link_libraries(waycomp_core PUBLIC Threads::Threads)

find_package(PkgConfig QUIET)
set(WAYCOMP_PROTO_SOURCES "")
set(WAYCOMP_PROTO_DEFS "")

set(WAYCOMP_STATIC_WAYLAND_PREFIX "" CACHE PATH "Optional prefix with static libwayland-server.a + libffi.a for NDK builds")
set(WAYCOMP_PROTOCOLS_DIR "" CACHE PATH "Optional path to wayland-protocols XML root")

# Allow Linux host builds AND Termux builds (where TERMUX_PREFIX is defined) to detect wayland-server/protocols,
# while keeping standalone Android NDK cross-compiles free from host x86_64 pkg-config leakage.
if(WAYCOMP_STATIC_WAYLAND_PREFIX AND EXISTS "${WAYCOMP_STATIC_WAYLAND_PREFIX}/include/wayland-server.h")
    set(WAYLAND_SERVER_FOUND TRUE)
    set(WAYLAND_SERVER_INCLUDE_DIRS "${WAYCOMP_STATIC_WAYLAND_PREFIX}/include")
    set(WAYLAND_SERVER_LIBRARIES
        "${WAYCOMP_STATIC_WAYLAND_PREFIX}/lib/libwayland-server.a"
        "${WAYCOMP_STATIC_WAYLAND_PREFIX}/lib/libffi.a"
        m)
elseif(PkgConfig_FOUND AND (NOT ANDROID OR DEFINED ENV{TERMUX_PREFIX}))
    pkg_check_modules(WAYLAND_SERVER wayland-server)
    pkg_check_modules(WAYLAND_PROTOCOLS wayland-protocols)
    pkg_check_modules(VULKAN vulkan)
endif()

if(WAYCOMP_PROTOCOLS_DIR AND EXISTS "${WAYCOMP_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml")
    set(WAYLAND_PROTOCOLS_FOUND TRUE)
    set(WAYLAND_PROTOCOLS_DIR "${WAYCOMP_PROTOCOLS_DIR}")
elseif(WAYLAND_PROTOCOLS_FOUND)
    pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
endif()

find_program(WAYLAND_SCANNER wayland-scanner)

add_executable(termux-waycomp
    src/cli/waycomp_ctl.c
)
target_compile_options(termux-waycomp PRIVATE -Wall -Wextra -Werror)
target_link_libraries(termux-waycomp PRIVATE waycomp_core)

if(WAYLAND_SERVER_FOUND AND WAYLAND_PROTOCOLS_FOUND AND WAYLAND_SCANNER)
    set(PROTO_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/protocols")
    file(MAKE_DIRECTORY "${PROTO_GEN_DIR}")

    function(waycomp_add_wayland_protocol XML_REL OUT_NAME DEF_NAME)
        set(XML_PATH "${WAYLAND_PROTOCOLS_DIR}/${XML_REL}")
        if(EXISTS "${XML_PATH}")
            set(HDR_FILE "${PROTO_GEN_DIR}/${OUT_NAME}-server-protocol.h")
            set(SRC_FILE "${PROTO_GEN_DIR}/${OUT_NAME}-protocol.c")
            add_custom_command(
                OUTPUT "${HDR_FILE}" "${SRC_FILE}"
                COMMAND "${WAYLAND_SCANNER}" server-header "${XML_PATH}" "${HDR_FILE}"
                COMMAND "${WAYLAND_SCANNER}" private-code "${XML_PATH}" "${SRC_FILE}"
                DEPENDS "${XML_PATH}"
                COMMENT "Generating Wayland server protocol ${OUT_NAME}"
                VERBATIM
            )
            list(APPEND WAYCOMP_PROTO_SOURCES "${SRC_FILE}" "${HDR_FILE}")
            list(APPEND WAYCOMP_PROTO_DEFS "${DEF_NAME}=1")
            set(WAYCOMP_PROTO_SOURCES "${WAYCOMP_PROTO_SOURCES}" PARENT_SCOPE)
            set(WAYCOMP_PROTO_DEFS "${WAYCOMP_PROTO_DEFS}" PARENT_SCOPE)
        endif()
    endfunction()

    waycomp_add_wayland_protocol("stable/xdg-shell/xdg-shell.xml" "xdg-shell" "WAYCOMP_HAS_XDG_SHELL")
    waycomp_add_wayland_protocol("unstable/linux-dmabuf/linux-dmabuf-unstable-v1.xml" "linux-dmabuf-unstable-v1" "WAYCOMP_HAS_LINUX_DMABUF")
    waycomp_add_wayland_protocol("unstable/linux-explicit-synchronization/linux-explicit-synchronization-unstable-v1.xml" "linux-explicit-synchronization-unstable-v1" "WAYCOMP_HAS_EXPLICIT_SYNC")
    waycomp_add_wayland_protocol("stable/presentation-time/presentation-time.xml" "presentation-time" "WAYCOMP_HAS_PRESENTATION")
    waycomp_add_wayland_protocol("stable/viewporter/viewporter.xml" "viewporter" "WAYCOMP_HAS_VIEWPORTER")
    waycomp_add_wayland_protocol("staging/fractional-scale/fractional-scale-v1.xml" "fractional-scale-v1" "WAYCOMP_HAS_FRACTIONAL_SCALE")
    waycomp_add_wayland_protocol("unstable/relative-pointer/relative-pointer-unstable-v1.xml" "relative-pointer-unstable-v1" "WAYCOMP_HAS_RELATIVE_POINTER")
    waycomp_add_wayland_protocol("unstable/pointer-constraints/pointer-constraints-unstable-v1.xml" "pointer-constraints-unstable-v1" "WAYCOMP_HAS_POINTER_CONSTRAINTS")
endif()

if(WAYCOMP_PROTO_SOURCES)
    add_library(waycomp_protocols STATIC ${WAYCOMP_PROTO_SOURCES})
    target_include_directories(waycomp_protocols PUBLIC "${PROTO_GEN_DIR}" ${WAYLAND_SERVER_INCLUDE_DIRS})
endif()

add_executable(termux-waycompd
    src/waycomp_host.c
    src/vk_ahb_bridge.c
)
target_compile_options(termux-waycompd PRIVATE -Wall -Wextra -Werror)
target_link_libraries(termux-waycompd PRIVATE waycomp_core)

if(WAYLAND_SERVER_FOUND)
    target_compile_definitions(termux-waycompd PRIVATE WAYCOMP_HAS_WAYLAND_SERVER=1 ${WAYCOMP_PROTO_DEFS})
    target_include_directories(termux-waycompd PRIVATE ${WAYLAND_SERVER_INCLUDE_DIRS})
    if(TARGET waycomp_protocols)
        target_link_libraries(termux-waycompd PRIVATE waycomp_protocols)
    endif()
    target_link_libraries(termux-waycompd PRIVATE ${WAYLAND_SERVER_LIBRARIES})
endif()

if(ANDROID)
    target_link_libraries(termux-waycompd PRIVATE android nativewindow vulkan log)
elseif(VULKAN_FOUND)
    target_include_directories(termux-waycompd PRIVATE ${VULKAN_INCLUDE_DIRS})
    target_link_libraries(termux-waycompd PRIVATE ${VULKAN_LIBRARIES})
endif()

enable_testing()
add_executable(waycomp_core_tests
    tests/test_core.c
    src/vk_ahb_bridge.c
)
target_compile_options(waycomp_core_tests PRIVATE -UNDEBUG -Wall -Wextra -Werror)
target_link_libraries(waycomp_core_tests PRIVATE waycomp_core)
if(ANDROID)
    target_link_libraries(waycomp_core_tests PRIVATE android nativewindow vulkan log)
endif()
add_test(NAME waycomp_core_tests COMMAND waycomp_core_tests)

install(TARGETS termux-waycomp termux-waycompd RUNTIME DESTINATION bin)
install(FILES scripts/termux-waycomp-proot-env.sh DESTINATION bin
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
install(FILES etc/termux-waycomp.conf DESTINATION etc)
