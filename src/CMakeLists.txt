# Core library: model + real-time engine logic. Pure C++, no JUCE, unit-testable.
add_library(trami_core STATIC
    model/Timing.cpp
    model/Sample.cpp
    model/Pattern.cpp
    model/Song.cpp
    engine/Sequencer.cpp
    engine/SnapshotBuilder.cpp
    engine/Synth.cpp
    engine/TimeStretcher.cpp
    engine/StretchCache.cpp
    engine/AudioRecorder.cpp
    engine/MidiRemoteMapper.cpp
)
target_include_directories(trami_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(trami_core PUBLIC rubberband)
target_compile_options(trami_core PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive->
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
)

# Embedded binary assets (app icon & embedded CHANGELOG.md for About dialog).
juce_add_binary_data(TramiAssets
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/../assets/icon-128.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/../CHANGELOG.md"
)

# Desktop application.
juce_add_gui_app(TramiLoop
    PRODUCT_NAME "TramiLoop"
    COMPANY_NAME "trami"
    BUNDLE_ID    "dev.bischoff.trami-loop"
    VERSION      "${PROJECT_VERSION}"
    ICON_BIG     "${CMAKE_CURRENT_SOURCE_DIR}/../assets/icon-512.png"
    ICON_SMALL   "${CMAKE_CURRENT_SOURCE_DIR}/../assets/icon-128.png"
    DOCUMENT_EXTENSIONS "trami" "trami-zip" "acd" "acd-zip" "acp" "acp-zip"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "TramiLoop uses audio input to record tracks."
    HARDENED_RUNTIME_ENABLED TRUE
    HARDENED_RUNTIME_OPTIONS
        "com.apple.security.cs.disable-library-validation"
        "com.apple.security.cs.allow-unsigned-executable-memory"
        "com.apple.security.device.audio-input"
    PLIST_TO_MERGE "<plist><dict><key>CFBundleDisplayName</key><string>TramiLoop ${PROJECT_VERSION}</string></dict></plist>"
)

target_sources(TramiLoop PRIVATE
    app/Main.cpp
    app/MainWindow.cpp
    engine/AudioEngine.cpp
    engine/BuiltInFx.cpp
    engine/BuiltInFxPack.cpp
    engine/TramiSampler.cpp
    engine/MidiDeviceWatcher.cpp
    engine/PluginHost.cpp
    io/SampleImporter.cpp
    io/ProjectSerializer.cpp
    io/MidiFileIO.cpp
    io/WavExporter.cpp
    io/AcidChunkReader.cpp
    io/AcidProjectReader.cpp
    io/UpdateChecker.cpp
    ui/TramiLookAndFeel.cpp
    ui/IconButton.cpp
    ui/PatternGrid.cpp
    ui/TrackHeader.cpp
    ui/TrackPropertiesDialog.cpp
    ui/PluginRackDialog.cpp
    ui/SampleBrowserPanel.cpp
    ui/WaveEditorPanel.cpp
    ui/PianoRollPanel.cpp
    ui/VirtualMidiKeyboardWindow.cpp
    ui/MixerPanel.cpp
    ui/FxRackPanel.cpp
    ui/PluginPickerPopover.cpp
    ui/BottomDockPanel.cpp
    ui/LayoutManager.cpp
    ui/PatternView.cpp
    ui/ArrangerGrid.cpp
    ui/ArrangerTrackHeader.cpp
    ui/ArrangerView.cpp
    ui/StudioOneZoomCorner.cpp
    ui/DAWTrackControls.cpp
    ui/PatternListPanel.cpp
    ui/TransportBar.cpp
    ui/SplashScreenWindow.cpp
    ui/MainContainer.cpp
)

if(APPLE)
    target_sources(TramiLoop PRIVATE engine/PluginThumbnailMac.mm)
    set_source_files_properties(engine/MidiDeviceWatcher.cpp PROPERTIES COMPILE_OPTIONS "-fblocks")
endif()
if(WIN32)
    target_link_libraries(TramiLoop PRIVATE cfgmgr32)
endif()

target_compile_definitions(TramiLoop PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=$<BOOL:${APPLE}>
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:TramiLoop,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:TramiLoop,JUCE_VERSION>"
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(TramiLoop
    PRIVATE
        trami_core
        TramiAssets
        rubberband
        mp3lame
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
