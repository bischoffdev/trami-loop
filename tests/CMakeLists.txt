add_executable(trami_tests
    TimingTests.cpp
    SongTests.cpp
    EngineTests.cpp
    StretchTests.cpp
    ImportTests.cpp
    ProjectSerializerTests.cpp
    ExportTests.cpp
    AcidTests.cpp
    MidiTests.cpp
    VersionTests.cpp
    ../src/io/SampleImporter.cpp
    ../src/io/ProjectSerializer.cpp
    ../src/io/MidiFileIO.cpp
    ../src/io/WavExporter.cpp
    ../src/io/AcidChunkReader.cpp
    ../src/io/AcidProjectReader.cpp
)
target_compile_definitions(trami_tests PRIVATE
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_USE_MP3AUDIOFORMAT=1
)
target_link_libraries(trami_tests PRIVATE trami_core mp3lame juce::juce_audio_formats Catch2::Catch2WithMain)

include(${catch2_SOURCE_DIR}/extras/Catch.cmake)
catch_discover_tests(trami_tests)
