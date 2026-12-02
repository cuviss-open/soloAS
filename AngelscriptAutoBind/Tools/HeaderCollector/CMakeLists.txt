cmake_minimum_required(VERSION 3.20)
project(AngelscriptAutoBindHeaderCollector LANGUAGES CXX)

find_path(LIBCLANG_INCLUDE_DIR clang-c/Index.h REQUIRED)
find_library(LIBCLANG_LIBRARY NAMES clang libclang REQUIRED)

add_executable(AngelscriptAutoBindHeaderCollector main.cpp)
target_compile_features(AngelscriptAutoBindHeaderCollector PRIVATE cxx_std_17)
target_include_directories(AngelscriptAutoBindHeaderCollector PRIVATE ${LIBCLANG_INCLUDE_DIR})
target_link_libraries(AngelscriptAutoBindHeaderCollector PRIVATE ${LIBCLANG_LIBRARY})

if(WIN32)
    get_filename_component(LIBCLANG_LIBRARY_DIR "${LIBCLANG_LIBRARY}" DIRECTORY)
    find_file(LIBCLANG_DLL NAMES libclang.dll HINTS "${LIBCLANG_LIBRARY_DIR}/../bin" "${LIBCLANG_LIBRARY_DIR}" REQUIRED)
    add_custom_command(TARGET AngelscriptAutoBindHeaderCollector POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${LIBCLANG_DLL}" "$<TARGET_FILE_DIR:AngelscriptAutoBindHeaderCollector>"
        VERBATIM)
endif()

# PE timestamps otherwise change the authenticated helper identity on each build.
if(MSVC)
    target_compile_options(AngelscriptAutoBindHeaderCollector PRIVATE /Brepro)
    target_link_options(AngelscriptAutoBindHeaderCollector PRIVATE /Brepro /INCREMENTAL:NO)
endif()
