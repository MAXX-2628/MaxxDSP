cmake_minimum_required(VERSION 3.20)
project(MaxxDSP VERSION 0.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT: the installed router runs on a clean Windows without the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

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
add_library(maxxdsp_config STATIC
    src/config/ProfileManager.cpp
    src/config/ProfileManager.hpp
    src/config/Profile.hpp
)
target_include_directories(maxxdsp_config PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
set_project_warnings(maxxdsp_config)

# -----------------------------------------------------------------------------
# maxxdsp_device
# -----------------------------------------------------------------------------
add_library(maxxdsp_device STATIC
    src/device/DeviceEnumerator.cpp
    src/device/DeviceEnumerator.hpp
    src/device/DeviceNotificationClient.cpp
    src/device/DeviceNotificationClient.hpp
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
# maxxdsp_service
# -----------------------------------------------------------------------------
add_library(maxxdsp_service STATIC
    src/service/NamedPipeServer.cpp
    src/service/NamedPipeServer.hpp
    src/service/NamedPipeClient.cpp
    src/service/NamedPipeClient.hpp
    src/service/ServiceDispatcher.cpp
    src/service/ServiceDispatcher.hpp
    src/service/IpcProtocol.hpp
)
target_include_directories(maxxdsp_service PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(maxxdsp_service PUBLIC
    maxxdsp_routing
    maxxdsp_device
    maxxdsp_config
)
set_project_warnings(maxxdsp_service)

# -----------------------------------------------------------------------------
# Executables & CLI Tools
# -----------------------------------------------------------------------------
add_executable(maxxdsp_device_probe
    tools/device_probe/main.cpp
)
target_link_libraries(maxxdsp_device_probe PRIVATE maxxdsp_device)
set_project_warnings(maxxdsp_device_probe)

add_executable(maxxdsp_audio_player
    tools/audio_player/main.cpp
)
target_link_libraries(maxxdsp_audio_player PRIVATE maxxdsp_device)
set_project_warnings(maxxdsp_audio_player)

add_executable(maxxdsp_audio_router
    tools/audio_router/main.cpp
)
target_link_libraries(maxxdsp_audio_router PRIVATE maxxdsp_routing maxxdsp_device)
set_project_warnings(maxxdsp_audio_router)

add_executable(maxxdsp_service_host
    tools/service_host/main.cpp
)
target_link_libraries(maxxdsp_service_host PRIVATE maxxdsp_service)
set_project_warnings(maxxdsp_service_host)

add_executable(maxxdsp_cli
    tools/service_cli/main.cpp
)
target_link_libraries(maxxdsp_cli PRIVATE maxxdsp_service)
set_project_warnings(maxxdsp_cli)

add_executable(maxxdsp_live_tuner
    tools/live_tuner/main.cpp
)
target_link_libraries(maxxdsp_live_tuner PRIVATE
    maxxdsp_routing
    maxxdsp_device
    maxxdsp_config
)
set_project_warnings(maxxdsp_live_tuner)

add_executable(maxxdsp_aux_router
    tools/aux_router/main.cpp
    tools/aux_router/EngineControl.cpp
    tools/aux_router/ControlWindow.cpp
    tools/aux_router/aux_router.manifest
    tools/aux_router/aux_router.rc
)
target_link_libraries(maxxdsp_aux_router PRIVATE
    maxxdsp_routing
    maxxdsp_device
    maxxdsp_config
    comctl32
    uxtheme
    user32
    gdi32
    gdiplus
    dwmapi
)
set_project_warnings(maxxdsp_aux_router)

add_executable(maxxdsp_devinst tools/devinst/main.cpp)
target_link_libraries(maxxdsp_devinst PRIVATE setupapi newdev)
set_project_warnings(maxxdsp_devinst)

add_executable(maxxdsp_driver_selftest tools/driver_selftest/main.cpp)
target_link_libraries(maxxdsp_driver_selftest PRIVATE maxxdsp_device)
set_project_warnings(maxxdsp_driver_selftest)

# -----------------------------------------------------------------------------
# maxxdsp_tests
# -----------------------------------------------------------------------------
add_executable(maxxdsp_tests
    tests/main.cpp
    tests/unit/Test_RingBuffer.cpp
    tests/unit/Test_Resampler.cpp
    tests/unit/Test_ChannelMatrix.cpp
    tests/unit/Test_DeviceEnumerator.cpp
    tests/unit/Test_WasapiClients.cpp
    tests/unit/Test_AudioRouterEngine.cpp
    tests/unit/Test_NamedPipeIpc.cpp
    tests/unit/Test_ProfileManager.cpp
    tests/unit/Test_ModuleChain.cpp
    tests/unit/Test_RouterSettings.cpp
    tests/unit/Test_ControlSpec.cpp
    tests/unit/Test_EngineControl.cpp
    tests/unit/Test_IngestDevice.cpp
    tests/unit/Test_Spectrum.cpp
    tests/unit/Test_DelayLine.cpp
    tests/unit/Test_DelayMeasure.cpp
    tests/unit/Test_DropMotion.cpp
    tests/unit/Test_DefaultDeviceGuard.cpp
    tests/unit/Test_ToneDetect.cpp
    tools/aux_router/EngineControl.cpp
    tests/dsp/Test_BiquadFilter.cpp
    tests/dsp/Test_Crossover.cpp
    tests/dsp/Test_Limiter.cpp
    tests/dsp/Test_MasteringExtensions.cpp
    tests/dsp/Test_StabilitySoak.cpp
)

target_link_libraries(maxxdsp_tests PRIVATE
    maxxdsp_audio_core
    maxxdsp_dsp
    maxxdsp_routing
    maxxdsp_config
    maxxdsp_device
    maxxdsp_service
)

set_project_warnings(maxxdsp_tests)

add_test(NAME AllTests COMMAND maxxdsp_tests)
