cmake_minimum_required(VERSION 3.22)

if (POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

if (WIN32)
    # Statically link the MSVC runtime (/MT in Release, /MTd in Debug) so Windows
    # Standalone, VST3, Installer, and MSIX builds are self-contained and do not
    # crash against older system MSVCP140.dll versions (VS 2022 17.10+ mutex ABI).
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

project(OpenWav VERSION 1.0.0 LANGUAGES C CXX)

if (APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if (MSVC)
    add_compile_options(/utf-8 /bigobj)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX _USE_MATH_DEFINES)
elseif (UNIX AND NOT APPLE)
    add_compile_options(
        -U_FORTIFY_SOURCE
        -D_FORTIFY_SOURCE=0
        -Wno-format-truncation
        -Wno-stringop-overflow
        -Wno-array-bounds
    )
endif()

# Fetch JUCE from GitHub if not already available locally
include(FetchContent)
FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.6
)
FetchContent_MakeAvailable(juce)

if (APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version")
endif()

set(PLUGIN_FORMATS VST3 Standalone)
if (APPLE)
    list(APPEND PLUGIN_FORMATS AU)
endif()

# Loris Additive Synthesis Library
set(LORIS_UTILS OFF CACHE BOOL "" FORCE)
set(LORIS_PYTHON OFF CACHE BOOL "" FORCE)
set(LORIS_FFTW OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory(ThirdParty/loris EXCLUDE_FROM_ALL)

# Suppress third-party Loris compiler warnings that fail CI on Windows/Linux
if (MSVC)
    target_compile_options(loris PRIVATE /W0 /utf-8 /bigobj)
else()
    target_compile_options(loris PRIVATE -w)
endif()

# DaisySP Physical Modeling & Analog DSP Library (MIT)
# Pinned to the commit this project builds against; upstream default branch is not reproducible.
FetchContent_Declare(
    daisysp
    GIT_REPOSITORY https://github.com/electro-smith/DaisySP.git
    GIT_TAG        2c72eaf9eac5fc0dca1919d65d606da907832618
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(daisysp)
if (TARGET DaisySP)
    if (MSVC)
        target_compile_options(DaisySP PRIVATE /W0 /utf-8 /bigobj)
        target_compile_definitions(DaisySP PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX _USE_MATH_DEFINES)
        set(DAISY_LADDER_CPP "${daisysp_SOURCE_DIR}/Source/Filters/ladder.cpp")
        if (EXISTS "${DAISY_LADDER_CPP}")
            file(READ "${DAISY_LADDER_CPP}" DAISY_LADDER_SRC)
            string(REPLACE "__attribute__((optimize(\"unroll-loops\")))" "" DAISY_LADDER_SRC "${DAISY_LADDER_SRC}")
            file(WRITE "${DAISY_LADDER_CPP}" "${DAISY_LADDER_SRC}")
        endif()
    else()
        target_compile_options(DaisySP PRIVATE -w)
    endif()
endif()

# TinySoundFont single-header SF2 player (MIT)
FetchContent_Declare(
    tinysoundfont
    GIT_REPOSITORY https://github.com/schellingb/TinySoundFont.git
    GIT_TAG        a3621a19c6504885cd9583e6e26c35bc954fc8ec
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(tinysoundfont)

# Signalsmith DSP header-only C++ library (MIT)
FetchContent_Declare(
    signalsmith_dsp
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/dsp.git
    GIT_TAG        ca390d28c41ea5108a528e2e81faa4088f2f8ac8
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(signalsmith_dsp)

# Signalsmith Stretch header-only C++ library (MIT)
# signalsmith-linear is pinned by stretch's own CMakeLists (0.6.6).
FetchContent_Declare(
    signalsmith_stretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG        88061fd4eda56a2353c5d65c74aa3f4ccf76f9da
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(signalsmith_stretch)

# sfizz full SFZ 1.0/2.0/ARIA engine (BSD-2-Clause)
set(SFIZZ_SHARED     OFF CACHE BOOL "Build sfizz as static library" FORCE)
set(SFIZZ_STATIC_DEPENDENCIES ON CACHE BOOL "Static link sfizz dependencies" FORCE)
set(SFIZZ_JACK       OFF CACHE BOOL "Disable sfizz JACK standalone" FORCE)
set(SFIZZ_RENDER     OFF CACHE BOOL "Disable sfizz renderer CLI" FORCE)
set(SFIZZ_TESTS      OFF CACHE BOOL "Disable sfizz tests" FORCE)
set(SFIZZ_BENCHMARKS OFF CACHE BOOL "Disable sfizz benchmarks" FORCE)
set(SFIZZ_DEMOS      OFF CACHE BOOL "Disable sfizz demos" FORCE)
set(SFIZZ_DEVTOOLS   OFF CACHE BOOL "Disable sfizz devtools" FORCE)
set(ENABLE_LTO       OFF CACHE BOOL "Disable LTO for sfizz" FORCE)
FetchContent_Declare(
    sfizz
    GIT_REPOSITORY https://github.com/sfztools/sfizz.git
    GIT_TAG        1.2.3
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES_RECURSE TRUE
)
if (POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
endif()
FetchContent_GetProperties(sfizz)
if (NOT sfizz_POPULATED)
    FetchContent_Populate(sfizz)
    # Remove 32-bit ARM flags that break arm64 (Apple Silicon / aarch64) builds.
    # This is the one fetched source CMake still edits, because the flags are added by
    # sfizz's own CMakeLists and cannot be removed with a compile option.
    set(SFIZZ_CFG_CMAKE "${sfizz_SOURCE_DIR}/cmake/SfizzConfig.cmake")
    if (EXISTS "${SFIZZ_CFG_CMAKE}")
        file(READ "${SFIZZ_CFG_CMAKE}" SFIZZ_CFG_SRC)
        string(REPLACE "add_compile_options(-mfpu=neon)" "# patched for arm64" SFIZZ_CFG_SRC "${SFIZZ_CFG_SRC}")
        string(REPLACE "add_compile_options(-mfloat-abi=hard)" "# patched for arm64" SFIZZ_CFG_SRC "${SFIZZ_CFG_SRC}")
        file(WRITE "${SFIZZ_CFG_CMAKE}" "${SFIZZ_CFG_SRC}")
    endif()
    add_subdirectory("${sfizz_SOURCE_DIR}" "${sfizz_BINARY_DIR}" EXCLUDE_FROM_ALL)
    # Clang reports `Base::template do_pop_any` in sfizz's bundled atomic_queue.h as an error on
    # recent versions (AppleClang 17 in CI), so the suppression has to go on the target that
    # actually compiles sfizz's sources: sfizz_internal. sfizz_static and sfizz_shared are only
    # the C/C++ wrappers, so suppressing on them alone changes nothing.
    if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        foreach (sfizz_target IN ITEMS sfizz_internal sfizz_static sfizz_shared)
            if (TARGET ${sfizz_target})
                target_compile_options(${sfizz_target} PRIVATE -Wno-missing-template-arg-list-after-template-kw)
            endif()
        endforeach()
    endif()
endif()

# libKeyFinder (GPL-3.0-or-later) + FFTW3 (GPL-2.0-or-later) for offline musical key detection.
# Built statically and self-contained across macOS, Linux, and Windows (no system FFTW3 required).
set(OWMB_FFTW3_DIR "${CMAKE_BINARY_DIR}/_deps/fftw-3.3.10")
if (NOT EXISTS "${OWMB_FFTW3_DIR}/CMakeLists.txt")
    FetchContent_Declare(
        fftw3
        URL https://www.fftw.org/fftw-3.3.10.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_GetProperties(fftw3)
    if (NOT fftw3_POPULATED)
        FetchContent_Populate(fftw3)
    endif()
    set(OWMB_FFTW3_DIR "${fftw3_SOURCE_DIR}")
endif()

if (EXISTS "${OWMB_FFTW3_DIR}/CMakeLists.txt")
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(DISABLE_FORTRAN ON CACHE BOOL "" FORCE)
    set(ENABLE_FLOAT OFF CACHE BOOL "" FORCE)
    set(ENABLE_LONG_DOUBLE OFF CACHE BOOL "" FORCE)
    set(ENABLE_QUAD_PRECISION OFF CACHE BOOL "" FORCE)
    set(ENABLE_OPENMP OFF CACHE BOOL "" FORCE)
    set(ENABLE_THREADS OFF CACHE BOOL "" FORCE)
    set(WITH_COMBINED_THREADS OFF CACHE BOOL "" FORCE)
    set(_saved_cmake_policy_min "${CMAKE_POLICY_VERSION_MINIMUM}")
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    add_subdirectory("${OWMB_FFTW3_DIR}" "${CMAKE_BINARY_DIR}/_deps/fftw3-build" EXCLUDE_FROM_ALL)
    set(CMAKE_POLICY_VERSION_MINIMUM "${_saved_cmake_policy_min}")
    if (TARGET fftw3)
        if (MSVC)
            target_compile_options(fftw3 PRIVATE /W0)
        else()
            target_compile_options(fftw3 PRIVATE -w)
        endif()
    endif()
endif()

set(OWMB_KEYFINDER_DIR "${CMAKE_BINARY_DIR}/_deps/libkeyfinder-src")
if (NOT EXISTS "${OWMB_KEYFINDER_DIR}/src/keyfinder.cpp")
    FetchContent_Declare(
        libkeyfinder
        GIT_REPOSITORY https://github.com/mixxxdj/libkeyfinder.git
        GIT_TAG        v2.2.6
        GIT_SHALLOW    TRUE
    )
    FetchContent_GetProperties(libkeyfinder)
    if (NOT libkeyfinder_POPULATED)
        FetchContent_Populate(libkeyfinder)
    endif()
    set(OWMB_KEYFINDER_DIR "${libkeyfinder_SOURCE_DIR}")
endif()

if (TARGET fftw3 AND EXISTS "${OWMB_KEYFINDER_DIR}/src/keyfinder.cpp")
    add_library(keyfinder STATIC
        "${OWMB_KEYFINDER_DIR}/src/audiodata.cpp"
        "${OWMB_KEYFINDER_DIR}/src/chromagram.cpp"
        "${OWMB_KEYFINDER_DIR}/src/chromatransform.cpp"
        "${OWMB_KEYFINDER_DIR}/src/chromatransformfactory.cpp"
        "${OWMB_KEYFINDER_DIR}/src/fftadapter.cpp"
        "${OWMB_KEYFINDER_DIR}/src/keyclassifier.cpp"
        "${OWMB_KEYFINDER_DIR}/src/keyfinder.cpp"
        "${OWMB_KEYFINDER_DIR}/src/lowpassfilter.cpp"
        "${OWMB_KEYFINDER_DIR}/src/lowpassfilterfactory.cpp"
        "${OWMB_KEYFINDER_DIR}/src/spectrumanalyser.cpp"
        "${OWMB_KEYFINDER_DIR}/src/temporalwindowfactory.cpp"
        "${OWMB_KEYFINDER_DIR}/src/toneprofiles.cpp"
        "${OWMB_KEYFINDER_DIR}/src/windowfunctions.cpp"
        "${OWMB_KEYFINDER_DIR}/src/workspace.cpp"
        "${OWMB_KEYFINDER_DIR}/src/constants.cpp"
    )
    target_include_directories(keyfinder PUBLIC
        "${OWMB_KEYFINDER_DIR}/src"
        "${OWMB_FFTW3_DIR}/api"
    )
    target_link_libraries(keyfinder PUBLIC fftw3)
    if (MSVC)
        target_compile_options(keyfinder PRIVATE /W0 /utf-8)
    else()
        target_compile_options(keyfinder PRIVATE -w)
    endif()
endif()

option(OWMB_COPY_PLUGIN_AFTER_BUILD "Copy plugin to system folder after build" ON)

# Declare Audio Plugin & Standalone application target
juce_add_plugin(OpenWav
    COMPANY_NAME "OWMB"
    BUNDLE_ID "com.samplaman.owmb"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "OWMB requires microphone access for audio sample recording."
    HARDENED_RUNTIME_ENABLED TRUE
    HARDENED_RUNTIME_OPTIONS
        "com.apple.security.cs.allow-jit"
        "com.apple.security.cs.allow-unsigned-executable-memory"
        "com.apple.security.cs.disable-library-validation"
        "com.apple.security.device.audio-input"
    PLUGIN_MANUFACTURER_NAME "OWMB"
    PLUGIN_MANUFACTURER_CODE Owmb
    PLUGIN_CODE Owmb
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_AUTO_MANIFEST FALSE
    COPY_PLUGIN_AFTER_BUILD ${OWMB_COPY_PLUGIN_AFTER_BUILD}
    FORMATS ${PLUGIN_FORMATS}
    PRODUCT_NAME "OWMB"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Mac/icon_512x512@2x.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Mac/icon_32x32.png"
    PLIST_TO_MERGE "${CMAKE_CURRENT_SOURCE_DIR}/Mac/Info-Plist-Additions.plist"
)

juce_generate_juce_header(OpenWav)

juce_add_binary_data(OpenWavAssets
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/owmblogo.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/owmbico.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/mainpixeldrainlogo_cropped.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/splashit.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/samplesonics.com.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/overlay.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/rack_heavy_wear.jpg"
)

target_sources(OpenWav PRIVATE
    Source/Models/MediaItem.h
    Source/Models/PluginState.h
    Source/Models/SfzParser.h
    Source/Models/SfzParser.cpp
    Source/Models/DecentSamplerFormat.h
    Source/Models/DecentSamplerFormat.cpp
    Source/Models/Exs24Format.h
    Source/Models/Exs24Format.cpp
    Source/Models/SoundFont2Format.h
    Source/Models/SoundFont2Format.cpp
    Source/Models/AbletonAdvFormat.h
    Source/Models/AbletonAdvFormat.cpp
    Source/Models/MpcXpmFormat.h
    Source/Models/MpcXpmFormat.cpp
    Source/Models/BitwigMultisampleFormat.h
    Source/Models/BitwigMultisampleFormat.cpp
    Source/Models/SoundboxFormat.h
    Source/Models/SoundboxFormat.cpp
    Source/Models/HiseSampleMapFormat.h
    Source/Models/HiseSampleMapFormat.cpp
    Source/Database/TagDatabaseManager.h
    Source/Database/TagDatabaseManager.cpp
    Source/Database/SearchIndex.h
    Source/Database/SearchIndex.cpp
    Source/Scanner/LibraryScanner.h
    Source/Scanner/LibraryScanner.cpp
    Source/Audio/AudioEngine.h
    Source/Audio/AudioEngine.cpp
    Source/Audio/LorisResynthesizer.h
    Source/Audio/LorisResynthesizer.cpp
    Source/Audio/WavetableConverter.h
    Source/Audio/WavetableConverter.cpp
    Source/Audio/AutoSamplerEngine.h
    Source/Audio/AutoSamplerEngine.cpp
    Source/Audio/WaveScriptDSP.h
    Source/Audio/WaveScriptDSP.cpp
    Source/Audio/WaveScriptPresets.cpp
    Source/Audio/KeyDetector.h
    Source/Audio/KeyDetector.cpp
    Source/Audio/WaveformPeaks.h
    Source/Audio/WaveformPeakCache.h
    Source/Audio/WaveformPeakCache.cpp
    Source/Audio/PerformanceRackDSP.h
    Source/Audio/PerformanceRackDSP.cpp
    Source/AI/AudioEmbeddingEngine.h
    Source/AI/AudioEmbeddingEngine.cpp
    Source/AI/AiKitBuilder.h
    Source/AI/AiKitBuilder.cpp
    Source/UI/AiKitBuilderDialog.h
    Source/UI/AiKitBuilderDialog.cpp
    Source/UI/OpenWavLookAndFeel.h
    Source/UI/OpenWavLookAndFeel.cpp
    Source/UI/HeaderBarComponent.h
    Source/UI/HeaderBarComponent.cpp
    Source/UI/VerticalNavRailComponent.h
    Source/UI/VerticalNavRailComponent.cpp
    Source/UI/TagPanelComponent.h
    Source/UI/TagPanelComponent.cpp
    Source/UI/FileBrowserPanelComponent.h
    Source/UI/FileBrowserPanelComponent.cpp
    Source/UI/SampleTableComponent.h
    Source/UI/SampleTableComponent.cpp
    Source/UI/FolderBrowserComponent.h
    Source/UI/FolderBrowserComponent.cpp
    Source/UI/SampleCloudComponent.h
    Source/UI/SampleCloudComponent.cpp
    Source/UI/LibrariesComponent.h
    Source/UI/LibrariesComponent.cpp
    Source/UI/CommunityLibrariesComponent.h
    Source/UI/CommunityLibrariesComponent.cpp
    Source/UI/WaveformTransportComponent.h
    Source/UI/WaveformTransportComponent.cpp
    Source/UI/RecallPadsComponent.h
    Source/UI/RecallPadsComponent.cpp
    Source/UI/RecorderComponent.h
    Source/UI/RecorderComponent.cpp
    Source/UI/ScanProgressDialog.h
    Source/UI/ScanProgressDialog.cpp
    Source/UI/AboutDialog.h
    Source/UI/AboutDialog.cpp
    Source/UI/ConvertDialog.h
    Source/UI/ConvertDialog.cpp
    Source/UI/MergeSamplesDialog.h
    Source/UI/MergeSamplesDialog.cpp
    Source/UI/SimilarityGraphPopup.h
    Source/UI/SimilarityGraphPopup.cpp
    Source/UI/AnalysisComponent.h
    Source/UI/AnalysisComponent.cpp
    Source/UI/EditComponent.h
    Source/UI/EditComponent.cpp
    Source/UI/SampleMapComponent.h
    Source/UI/SampleMapComponent.cpp
    Source/UI/SamplerRackComponent.h
    Source/UI/SamplerRackComponent.cpp
    Source/UI/InstrumentViewComponent.h
    Source/UI/InstrumentViewComponent.cpp
    Source/UI/PerformanceComponent.h
    Source/UI/PerformanceComponent.cpp
    Source/UI/WaveScriptEditorDialog.h
    Source/UI/WaveScriptEditorDialog.cpp
    Source/UI/MultiOutMixerComponent.h
    Source/UI/MultiOutMixerComponent.cpp
    Source/UI/SliceConfigComponent.h
    Source/UI/SliceConfigComponent.cpp
    Source/UI/LorisResynthesisDialog.h
    Source/UI/LorisResynthesisDialog.cpp
    Source/UI/AutoSamplerDialog.h
    Source/UI/AutoSamplerDialog.cpp
    Source/UI/CommandPaletteOverlay.h
    Source/UI/CueSheetComponent.h
    Source/UI/CueSheetComponent.cpp
    Source/UI/ToastOverlay.h
    Source/Network/MobileSyncManager.h
    Source/Network/MobileSyncManager.cpp
    Source/Network/LocalSendManager.h
    Source/Network/LocalSendManager.cpp
    Source/Utils/LocalizationManager.h
    Source/Utils/LocalizationManager.cpp
    Source/UI/StudioIcons.h
    Source/UI/ShortcutManager.h
    Source/UI/ShortcutManager.cpp
    Source/UI/ShortcutsDialogComponent.h
    Source/UI/ShortcutsDialogComponent.cpp
    Source/UI/MobileTransferDialog.h
    Source/UI/MobileTransferDialog.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
)

target_include_directories(OpenWav PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/loris/src"
    "${CMAKE_CURRENT_BINARY_DIR}/ThirdParty/loris/src"
)

set(OWMB_COMPILE_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_PLUGINHOST_VST3=1
    $<$<PLATFORM_ID:Darwin>:JUCE_PLUGINHOST_AU=1>
)

set(OWMB_JUCE_MODULES
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_plugin_client
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_core
    juce::juce_data_structures
    juce::juce_dsp
    juce::juce_events
    juce::juce_graphics
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_opengl
)

target_compile_definitions(OpenWav PRIVATE ${OWMB_COMPILE_DEFINITIONS})

if (UNIX AND NOT APPLE)
    target_compile_definitions(OpenWav PRIVATE JUCE_USE_CURL=1)
    find_package(CURL REQUIRED)
    target_link_libraries(OpenWav PRIVATE ${CURL_LIBRARIES})
else()
    target_compile_definitions(OpenWav PRIVATE JUCE_USE_CURL=0)
endif()

if (MSVC)
    target_compile_options(OpenWav PRIVATE /utf-8 /bigobj)
    target_compile_definitions(OpenWav PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX _USE_MATH_DEFINES)
endif()
if (TARGET DaisySP)
    target_link_libraries(OpenWav PRIVATE DaisySP)
    target_compile_definitions(OpenWav PRIVATE OWMB_HAS_DAISYSP=1)
endif()
if (tinysoundfont_SOURCE_DIR)
    target_include_directories(OpenWav PRIVATE "${tinysoundfont_SOURCE_DIR}")
    target_compile_definitions(OpenWav PRIVATE OWMB_HAS_TSF=1)
endif()
if (signalsmith_dsp_SOURCE_DIR)
    # Place headers under a namespaced subdirectory so Signalsmith's windows.h
    # never shadows the Win32 SDK <windows.h> header on case-insensitive filesystems.
    set(OWMB_SIGNALSMITH_INCLUDE_ROOT "${CMAKE_CURRENT_BINARY_DIR}/owmb_deps")
    file(COPY "${signalsmith_dsp_SOURCE_DIR}/"
         DESTINATION "${OWMB_SIGNALSMITH_INCLUDE_ROOT}/signalsmith-dsp"
         FILES_MATCHING PATTERN "*.h")
    target_include_directories(OpenWav PRIVATE "${OWMB_SIGNALSMITH_INCLUDE_ROOT}")
    target_compile_definitions(OpenWav PRIVATE OWMB_HAS_SIGNALSMITH_DSP=1)
endif()
if (signalsmith_stretch_SOURCE_DIR)
    set(OWMB_SIGNALSMITH_INCLUDE_ROOT "${CMAKE_CURRENT_BINARY_DIR}/owmb_deps")
    file(COPY "${signalsmith_stretch_SOURCE_DIR}/"
         DESTINATION "${OWMB_SIGNALSMITH_INCLUDE_ROOT}/signalsmith-stretch"
         FILES_MATCHING PATTERN "*.h")
    target_include_directories(OpenWav PRIVATE "${OWMB_SIGNALSMITH_INCLUDE_ROOT}")
    if (TARGET signalsmith-stretch)
        target_link_libraries(OpenWav PRIVATE signalsmith-stretch)
    endif()
    target_compile_definitions(OpenWav PRIVATE OWMB_HAS_SIGNALSMITH_STRETCH=1)
endif()
if (TARGET sfizz::sfizz)
    target_link_libraries(OpenWav PRIVATE sfizz::sfizz)
    target_compile_definitions(OpenWav PRIVATE OWMB_HAS_SFIZZ=1)
elseif (TARGET sfizz)
    target_link_libraries(OpenWav PRIVATE sfizz)
    target_compile_definitions(OpenWav PRIVATE OWMB_HAS_SFIZZ=1)
endif()
if (TARGET keyfinder)
    target_link_libraries(OpenWav PRIVATE keyfinder)
    target_compile_definitions(OpenWav PRIVATE OWMB_HAS_KEYFINDER=1)
endif()

target_link_libraries(OpenWav PRIVATE
    OpenWavAssets
    loris
    ${OWMB_JUCE_MODULES}
)

if (APPLE)
    target_sources(OpenWav PRIVATE
        Source/UI/MetalCloudView.h
        Source/UI/MetalCloudView.mm
    )
    target_link_libraries(OpenWav PRIVATE
        "-framework Metal"
        "-framework MetalKit"
        "-framework QuartzCore"
        "-framework AppKit"
    )

    if (TARGET OpenWav_Standalone)
        add_custom_command(TARGET OpenWav_Standalone POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/Mac/OWMB.icns"
                "$<TARGET_FILE_DIR:OpenWav_Standalone>/../Resources/Icon.icns"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/samplesonics.com.png"
                "$<TARGET_FILE_DIR:OpenWav_Standalone>/../Resources/samplesonics.com.png"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/overlay.png"
                "$<TARGET_FILE_DIR:OpenWav_Standalone>/../Resources/overlay.png"
            COMMAND codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:OpenWav_Standalone>"
            COMMENT "Updating macOS Standalone Icon.icns, SampleSonics logo, and overlay assets"
        )
    endif()
    if (TARGET OpenWav_VST3)
        add_custom_command(TARGET OpenWav_VST3 POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/Mac/OWMB.icns"
                "$<TARGET_FILE_DIR:OpenWav_VST3>/../Resources/Icon.icns"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/samplesonics.com.png"
                "$<TARGET_FILE_DIR:OpenWav_VST3>/../Resources/samplesonics.com.png"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/overlay.png"
                "$<TARGET_FILE_DIR:OpenWav_VST3>/../Resources/overlay.png"
            COMMAND codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:OpenWav_VST3>"
            COMMENT "Updating macOS VST3 Icon.icns, SampleSonics logo, and overlay assets"
        )
    endif()
    if (TARGET OpenWav_AU)
        add_custom_command(TARGET OpenWav_AU POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/Mac/OWMB.icns"
                "$<TARGET_FILE_DIR:OpenWav_AU>/../Resources/Icon.icns"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/samplesonics.com.png"
                "$<TARGET_FILE_DIR:OpenWav_AU>/../Resources/samplesonics.com.png"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/overlay.png"
                "$<TARGET_FILE_DIR:OpenWav_AU>/../Resources/overlay.png"
            COMMAND codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:OpenWav_AU>"
            COMMENT "Updating macOS AU Icon.icns, SampleSonics logo, and overlay assets"
        )
    endif()
endif()

# --- Unit tests ---------------------------------------------------------------
# The test binary links the plugin's shared-code target, so it exercises the same code the
# shipped binaries do instead of compiling a hand-picked subset of sources. Nothing here opens
# a window, so the tests run headless without Xvfb.
option(OWMB_BUILD_TESTS "Build the OWMB unit test harness" ON)

if (OWMB_BUILD_TESTS)
    enable_testing()

    add_executable(owmb_tests
        tests/main.cpp
        tests/TestSfzParser.cpp
        tests/TestSearchIndex.cpp
        tests/TestTagDatabase.cpp
        tests/TestWaveScript.cpp
        tests/TestWaveformPeakCache.cpp
        tests/TestKeyDetector.cpp
    )

    target_include_directories(owmb_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
    target_compile_definitions(owmb_tests PRIVATE ${OWMB_COMPILE_DEFINITIONS})

    if (UNIX AND NOT APPLE)
        target_compile_definitions(owmb_tests PRIVATE JUCE_USE_CURL=1)
    else()
        target_compile_definitions(owmb_tests PRIVATE JUCE_USE_CURL=0)
    endif()

    target_link_libraries(owmb_tests PRIVATE
        OpenWav
        loris
        ${OWMB_JUCE_MODULES}
    )

    if (UNIX AND NOT APPLE)
        target_link_libraries(owmb_tests PRIVATE ${CURL_LIBRARIES})
    endif()
    if (TARGET DaisySP)
        target_link_libraries(owmb_tests PRIVATE DaisySP)
    endif()
    if (TARGET sfizz::sfizz)
        target_link_libraries(owmb_tests PRIVATE sfizz::sfizz)
    elseif (TARGET sfizz)
        target_link_libraries(owmb_tests PRIVATE sfizz)
    endif()
    if (TARGET keyfinder)
        target_link_libraries(owmb_tests PRIVATE keyfinder)
        target_compile_definitions(owmb_tests PRIVATE OWMB_HAS_KEYFINDER=1)
    endif()

    add_test(NAME owmb_unit_tests COMMAND owmb_tests)
endif()

