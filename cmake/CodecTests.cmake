# The two Qt Test suites share the same codec setup as the packaged binary.
find_package(Qt6 REQUIRED COMPONENTS Test)
enable_testing()
add_library(dream_test_codecs STATIC
    src/sourcedecoders/AudioCodec.cpp
    src/sourcedecoders/aac_codec.cpp
    src/sourcedecoders/fdk_aac_codec.cpp
    src/sourcedecoders/fdk_aac_enc_codec.cpp
    src/sourcedecoders/null_codec.cpp
    src/sourcedecoders/opus_codec.cpp
    src/sourcedecoders/xhe_aac_codec.cpp
    src/MSC/audiosuperframe.cpp
    src/MSC/xheaacsuperframe.cpp
    src/MSC/xheaacsuperframeenc.cpp
    src/SDC/audioparam.cpp
    src/util/CRC.cpp)
target_include_directories(dream_test_codecs PUBLIC . "${CMAKE_CURRENT_BINARY_DIR}/include")
target_compile_definitions(dream_test_codecs PUBLIC HAVE_LIBFDK_AAC HAVE_LIBFDK_XHE_AAC HAVE_USAC)
target_link_libraries(dream_test_codecs PUBLIC Qt6::Core fdk-xhe-aac fdk-aac ${CMAKE_DL_LIBS})
if(ENABLE_FAAC3)
    dream_faac3(dream_test_codecs PUBLIC)
endif()
if(WIN32)
    target_compile_definitions(dream_test_codecs PUBLIC NOMINMAX _USE_MATH_DEFINES)
    target_link_libraries(dream_test_codecs PUBLIC "${DL_LIBRARY}")
endif()
foreach(test drmaac xheaac)
    add_executable(tst_${test} DreamTests/tst_${test}.cpp)
    set_target_properties(tst_${test} PROPERTIES AUTOMOC ON)
    target_link_libraries(tst_${test} PRIVATE dream_test_codecs Qt6::Test)
    add_test(NAME ${test} COMMAND tst_${test})
endforeach()
