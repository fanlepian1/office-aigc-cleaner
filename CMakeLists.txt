cmake_minimum_required(VERSION 3.20)
find_program(CMAKE_RC_COMPILER NAMES windres REQUIRED)
project(OfficeCleaner LANGUAGES C CXX RC)
add_executable(OfficeCleaner WIN32
    main.cpp clean.cpp app.rc
    miniz/miniz.c miniz/miniz_tdef.c miniz/miniz_tinfl.c miniz/miniz_zip.c
    pugixml/pugixml.cpp)
target_include_directories(OfficeCleaner PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(OfficeCleaner PRIVATE cxx_std_20)
target_compile_definitions(OfficeCleaner PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00)
target_link_libraries(OfficeCleaner PRIVATE gdiplus gdi32 ole32 shell32 uuid)
if(MINGW)
    target_link_options(OfficeCleaner PRIVATE -static -s -municode)
endif()
set_target_properties(OfficeCleaner PROPERTIES OUTPUT_NAME "文档标识清理")
