# Debian 13 only packages Qwt for Qt 5. Accept an unpacked Qwt 6.3 tree
# so release builds can use the same sources on Linux and Windows.
set(QWT_SOURCE_DIR "" CACHE PATH "Unpacked Qwt 6.3 source tree")
if(QWT_SOURCE_DIR)
    if(NOT EXISTS "${QWT_SOURCE_DIR}/src/qwt_global.h")
        message(FATAL_ERROR "QWT_SOURCE_DIR must contain src/qwt_global.h")
    endif()
    find_package(Qt6 REQUIRED COMPONENTS PrintSupport Concurrent)
    file(GLOB qwt_sources CONFIGURE_DEPENDS "${QWT_SOURCE_DIR}/src/qwt*.cpp")
    list(FILTER qwt_sources EXCLUDE REGEX "/qwt_(polar_.*|plot_(glcanvas|opengl_canvas|svgitem))\\.cpp$")
    add_library(dream_qwt STATIC ${qwt_sources})
    add_custom_command(OUTPUT "${QWT_SOURCE_DIR}/qwt" PRE_BUILD
        COMMAND create_symlink "${QWT_SOURCE_DIR}/src" "${QWT_SOURCE_DIR}/qwt")
    set_target_properties(dream_qwt PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
    target_include_directories(dream_qwt SYSTEM PUBLIC "${QWT_SOURCE_DIR}")
    target_compile_definitions(dream_qwt PUBLIC QWT_NO_OPENGL QWT_NO_SVG)
    target_link_libraries(dream_qwt PUBLIC Qt6::Widgets Qt6::PrintSupport Qt6::Concurrent)
else()
    find_path(QWT_INCLUDE_DIR qwt/qwt_dial.h PATH_SUFFIXES qwt-qt6 qt6/qwt qwt REQUIRED)
    find_library(QWT_LIB NAMES qwt-qt6 qwt6-qt6 qwt REQUIRED)
    add_library(dream_qwt UNKNOWN IMPORTED)
    set_target_properties(dream_qwt PROPERTIES
        IMPORTED_LOCATION "${QWT_LIB}" INTERFACE_INCLUDE_DIRECTORIES "${QWT_INCLUDE_DIR}")
endif()
