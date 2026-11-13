cmake_minimum_required(VERSION 3.20)
project(MaxxDSP VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(cmake/CompilerWarnings.cmake)

enable_testing()

# -----------------------------------------------------------------------------
# maxxdsp_audio_core
# -----------------------------------------------------------------------------
add_library(maxxdsp_audio_core INTERFACE)
target_include_directories(maxxdsp_audio_core INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
set_project_warnings(maxxdsp_audio_core)

# -----------------------------------------------------------------------------
# maxxdsp_dsp
# -----------------------------------------------------------------------------
add_library(maxxdsp_dsp INTERFACE)
target_include_directories(maxxdsp_dsp INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(maxxdsp_dsp INTERFACE maxxdsp_audio_core)
set_project_warnings(maxxdsp_dsp)

# -----------------------------------------------------------------------------
# maxxdsp_config
# -----------------------------------------------------------------------------
add_library(maxxdsp_config INTERFACE)
target_include_directories(maxxdsp_config INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
set_project_warnings(maxxdsp_config)

# -----------------------------------------------------------------------------
# maxxdsp_device
# -----------------------------------------------------------------------------
add_library(maxxdsp_device STATIC
    src/device/DeviceEnumerator.cpp
    src/device/DeviceEnumerator.hpp
    src/device/WasapiPlaybackClient.cpp
    src/device/WasapiPlaybackClient.hpp
    src/device/WasapiCaptureClient.cpp
    src/device/WasapiCaptureClient.hpp
)
target_include_directories(maxxdsp_device PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(maxxdsp_device PUBLIC
    maxxdsp_audio_core
    ole32
    oleaut32
    avrt
)
set_project_warnings(maxxdsp_device)

# -----------------------------------------------------------------------------
# maxxdsp_routing
# -----------------------------------------------------------------------------
add_library(maxxdsp_routing STATIC
    src/routing/AudioRouterEngine.cpp
    src/routing/AudioRouterEngine.hpp
    src/routing/ChannelMatrix.hpp
    src/routing/MixBus.hpp
    src/routing/RoutingGraph.hpp
)
target_include_directories(maxxdsp_routing PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(maxxdsp_routing PUBLIC
    maxxdsp_audio_core
    maxxdsp_dsp
    maxxdsp_device
)
set_project_warnings(maxxdsp_routing)

# -----------------------------------------------------------------------------
# maxxdsp_device_probe (Diagnostic Utility)
# -----------------------------------------------------------------------------
add_executable(maxxdsp_device_probe
    tools/device_probe/main.cpp
)
target_link_libraries(maxxdsp_device_probe PRIVATE
    maxxdsp_device
)
set_project_warnings(maxxdsp_device_probe)

# -----------------------------------------------------------------------------
# maxxdsp_audio_player (Audio Playback Probe)
# -----------------------------------------------------------------------------
add_executable(maxxdsp_audio_player
    tools/audio_player/main.cpp
)
target_link_libraries(maxxdsp_audio_player PRIVATE
    maxxdsp_device
)
set_project_warnings(maxxdsp_audio_player)

# -----------------------------------------------------------------------------
# maxxdsp_audio_router (Real-Time Audio Router CLI)
# -----------------------------------------------------------------------------
add_executable(maxxdsp_audio_router
    tools/audio_router/main.cpp
)
target_link_libraries(maxxdsp_audio_router PRIVATE
    maxxdsp_routing
    maxxdsp_device
)
set_project_warnings(maxxdsp_audio_router)

# -----------------------------------------------------------------------------
# maxxdsp_tests
# -----------------------------------------------------------------------------
add_executable(maxxdsp_tests
    tests/main.cpp
    tests/unit/Test_RingBuffer.cpp
    tests/unit/Test_ChannelMatrix.cpp
    tests/unit/Test_DeviceEnumerator.cpp
    tests/unit/Test_WasapiClients.cpp
    tests/unit/Test_AudioRouterEngine.cpp
    tests/dsp/Test_BiquadFilter.cpp
    tests/dsp/Test_Crossover.cpp
    tests/dsp/Test_Limiter.cpp
)

target_link_libraries(maxxdsp_tests PRIVATE
    maxxdsp_audio_core
    maxxdsp_dsp
    maxxdsp_routing
    maxxdsp_config
    maxxdsp_device
)

set_project_warnings(maxxdsp_tests)

add_test(NAME AllTests COMMAND maxxdsp_tests)
