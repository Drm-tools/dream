# Run explicitly before packaging. The CMake configure and Debian build
# steps themselves stay offline.
cmake_minimum_required(VERSION 3.18)
set(libs "${CMAKE_CURRENT_LIST_DIR}/../libs")
set(archive "${CMAKE_CURRENT_BINARY_DIR}/qwt_6.3.0.orig.tar.bz2")
file(DOWNLOAD
    "https://deb.debian.org/debian/pool/main/q/qwt/qwt_6.3.0.orig.tar.bz2"
    "${archive}" TLS_VERIFY ON
    EXPECTED_HASH SHA256=dcb085896c28aaec5518cbc08c0ee2b4e60ada7ac929d82639f6189851a6129a)
file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${libs}")
message("extracted sources to ${libs}")
file(GLOB qwt_headers "${libs}/src/*.h")
message("qwt headers ${qwt_headers}")
file(MAKE_DIRECTORY "${libs}/qwt")
file(COPY ${qwt_headers} DESTINATION "${libs}/qwt")