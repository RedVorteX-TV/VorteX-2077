# CyberpunkArmada: the CyPort runtime built for Linux ARM64 (ArmadaOS on the AYN Odin 3).
#
# The runtime sources are the ones the Android build uses (read from android-app/CMakeLists.txt, so new files of the
# upstream project are picked up), minus the Android-only pieces (JNI bridge, custom Vulkan driver loader), plus the
# Linux platform layer (SDL2 window / Vulkan surface, AAudio on SDL2 audio) and the frontend in linux/frontend.
#
#   cmake -S linux -B build -G Ninja -DCMAKE_BUILD_TYPE=Release [-DCMAKE_TOOLCHAIN_FILE=linux/cmake/aarch64-linux-gnu-clang.cmake]
#   ninja -C build
cmake_minimum_required(VERSION 3.22)
project(cyberpunk_armada LANGUAGES C CXX ASM)

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Build with clang: the runtime needs libc++ (the game's C++ library ABI) and clang's asm syntax")
endif()

set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(RUNTIME_DIR "${ROOT}/runtime")
set(LINUX_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(CYP_VERSION "0.1.0" CACHE STRING "CyberpunkArmada version")

# --- Source list of the Android build ---------------------------------------------------------------------------------
file(READ "${ROOT}/android-app/CMakeLists.txt" ANDROID_CMAKE)
function(cyp_sources_of target out)
    string(REGEX MATCH "add_library\\(${target} SHARED[^)]*\\)" block "${ANDROID_CMAKE}")
    string(REGEX MATCHALL "\"\\$\\{RUNTIME_DIR\\}/[^\"]+\"" items "${block}")
    set(list "")
    foreach(it ${items})
        string(REGEX REPLACE "\"\\$\\{RUNTIME_DIR\\}/([^\"]+)\"" "\\1" rel "${it}")
        list(APPEND list "${rel}")
    endforeach()
    set(${out} "${list}" PARENT_SCOPE)
endfunction()
cyp_sources_of(cyport RUNTIME_REL)
cyp_sources_of(cyp_lsfg LSFG_REL)

set(ANDROID_ONLY "graphics/vulkan/vk_driver_loader.cpp" "darwin/libcxx_bridge.cpp")
set(RUNTIME_SRC "")
foreach(rel ${RUNTIME_REL})
    list(FIND ANDROID_ONLY "${rel}" idx)
    if(idx EQUAL -1)
        list(APPEND RUNTIME_SRC "${RUNTIME_DIR}/${rel}")
    endif()
endforeach()

# libcxx_bridge.cpp binds the game's std::__1 imports to the host's libc++ by mangled name. The NDK's libc++ lives in
# std::__ndk1; desktop libc++ uses std::__1 (Apple's own namespace), so the names are rewritten for this build.
set(BRIDGE_OUT "${CMAKE_CURRENT_BINARY_DIR}/gen/libcxx_bridge.cpp")
file(READ "${RUNTIME_DIR}/darwin/libcxx_bridge.cpp" BRIDGE_SRC)
string(REPLACE "St6__ndk1" "St3__1" BRIDGE_SRC "${BRIDGE_SRC}")
string(REPLACE "std::__ndk1::" "std::__1::" BRIDGE_SRC "${BRIDGE_SRC}")
# bionic's mbstate_t is a struct of that name; glibc's is a typedef of __mbstate_t (mangled as such).
string(REPLACE "9mbstate_t" "11__mbstate_t" BRIDGE_SRC "${BRIDGE_SRC}")
string(REPLACE "#include \"libcxx_bridge.hpp\"" "#include \"darwin/libcxx_bridge.hpp\"" BRIDGE_SRC "${BRIDGE_SRC}")
string(REPLACE "#include \"darwin_abi.hpp\"" "#include \"darwin/darwin_abi.hpp\"" BRIDGE_SRC "${BRIDGE_SRC}")
string(REPLACE "#include \"../core/" "#include \"core/" BRIDGE_SRC "${BRIDGE_SRC}")
string(REPLACE "#include \"../objc/" "#include \"objc/" BRIDGE_SRC "${BRIDGE_SRC}")
file(WRITE "${BRIDGE_OUT}.tmp" "${BRIDGE_SRC}")
configure_file("${BRIDGE_OUT}.tmp" "${BRIDGE_OUT}" COPYONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${RUNTIME_DIR}/darwin/libcxx_bridge.cpp"
             "${ROOT}/android-app/CMakeLists.txt")

set(CYP_ARCH_FLAGS -march=armv8.2-a+lse+rcpc)
set(CYP_COMMON_DEFS CYP_LINUX=1 NDEBUG=1)

# --- Static C++ runtime: libc++ + libc++abi + LLVM libunwind (the Mach-O unwind tables are registered with
# __unw_add_dynamic_fde, an LLVM libunwind API) -----------------------------------------------------------------------
set(CYP_CXX_RUNTIME_LINK -nostdlib++ --unwindlib=none -Wl,-Bstatic -lc++ -lc++abi -lunwind -Wl,-Bdynamic)

if(NOT CYP_SDL2_LIBRARY)
    find_library(CYP_SDL2_LIBRARY NAMES SDL2-2.0 SDL2 REQUIRED)
endif()

# --- The game executable -------------------------------------------------------------------------------------------
add_executable(cyberpunk-armada
    ${RUNTIME_SRC}
    "${BRIDGE_OUT}"
    "${LINUX_DIR}/platform/linux_surface.cpp"
    "${LINUX_DIR}/platform/aaudio_sdl.cpp"
    "${LINUX_DIR}/frontend/main.cpp"
    "${LINUX_DIR}/frontend/config.cpp"
    "${LINUX_DIR}/frontend/input_map.cpp"
)
target_include_directories(cyberpunk-armada PRIVATE "${RUNTIME_DIR}" "${LINUX_DIR}" "${LINUX_DIR}/compat")
if(CYP_SDL2_EXTRA_INCLUDE)
    target_include_directories(cyberpunk-armada PRIVATE "${CYP_SDL2_EXTRA_INCLUDE}")
endif()
target_compile_definitions(cyberpunk-armada PRIVATE ${CYP_COMMON_DEFS})
target_compile_options(cyberpunk-armada PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-std=c++20 -stdlib=libc++>
    -O2 ${CYP_ARCH_FLAGS} -fPIC -gline-tables-only -fno-omit-frame-pointer -fno-semantic-interposition
    -Wthread-safety -D_LIBCPP_ENABLE_THREAD_SAFETY_ANNOTATIONS -Wno-unused-parameter)
set_source_files_properties("${RUNTIME_DIR}/game/cp2077_runner.cpp" PROPERTIES
    COMPILE_DEFINITIONS "CYP_BUILD_VERSION_RAW=${CYP_VERSION}-armada")
target_link_options(cyberpunk-armada PRIVATE -stdlib=libc++ ${CYP_CXX_RUNTIME_LINK}
    "-Wl,-rpath,\$ORIGIN/../lib" -Wl,--build-id)
target_link_libraries(cyberpunk-armada PRIVATE "${CYP_SDL2_LIBRARY}" dl pthread m)

# --- LSFG frame generation (optional at run time: dlopen'ed when a Lossless.dll is given) ---------------------------
set(LSFG_SRC "")
foreach(rel ${LSFG_REL})
    list(APPEND LSFG_SRC "${RUNTIME_DIR}/${rel}")
endforeach()
add_library(cyp_lsfg SHARED ${LSFG_SRC})
target_include_directories(cyp_lsfg PRIVATE
    "${LINUX_DIR}/compat"
    "${RUNTIME_DIR}/third_party/lsfg"
    "${RUNTIME_DIR}/third_party/dxbc/include/dxbc"
    "${RUNTIME_DIR}/third_party/dxbc/include/spirv"
    "${RUNTIME_DIR}/third_party/dxbc/include/util"
    "${RUNTIME_DIR}/third_party/dxbc/include/dxvk")
target_compile_options(cyp_lsfg PRIVATE -std=c++17 -stdlib=libc++ -O2 ${CYP_ARCH_FLAGS} -fPIC -fexceptions -frtti
    -fvisibility=hidden -w -DNDEBUG -DVK_NO_PROTOTYPES=1 -DCYP_LINUX=1
    -include "${RUNTIME_DIR}/third_party/lsfg/lsfg_log_redirect.h")
target_link_options(cyp_lsfg PRIVATE -stdlib=libc++ ${CYP_CXX_RUNTIME_LINK} -Wl,--exclude-libs,ALL -Wl,--no-undefined)
target_link_libraries(cyp_lsfg PRIVATE dl pthread m)
set_target_properties(cyp_lsfg PROPERTIES OUTPUT_NAME cyp_lsfg)
