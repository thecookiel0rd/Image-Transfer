cmake_minimum_required(VERSION 3.24)
project(image_transfer LANGUAGES C CXX)

option(BUILD_CLIENT "Build the terminal client" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
include(FetchContent)

if(WIN32)
    add_compile_definitions(_WIN32_WINNT=0x0601)
endif()

set(SOCKPP_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(SOCKPP_BUILD_SHARED OFF CACHE BOOL "" FORCE)
FetchContent_Declare(sockpp
    URL https://codeload.github.com/fpagliughi/sockpp/tar.gz/e6c4688a576d95f42dd7628cefe68092f6c5cd0f
    URL_HASH SHA256=fabb73eb4a86a3314b0639740e1d77073775d8c98960654b0e9f2e4474695491
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
)
FetchContent_MakeAvailable(sockpp)

add_executable(server server/main.cpp)
target_include_directories(server PRIVATE "${PROJECT_SOURCE_DIR}")
target_link_libraries(server PRIVATE sockpp-static Threads::Threads)
if(MINGW)
    target_link_options(server PRIVATE -static)
endif()

if(BUILD_CLIENT)
    add_executable(client client/main.cpp client/send_file.cpp)
    target_include_directories(client PRIVATE "${PROJECT_SOURCE_DIR}")
    target_link_libraries(client PRIVATE sockpp-static Threads::Threads)
    if(MSVC)
        target_compile_options(client PRIVATE /utf-8)
    endif()
    if(MINGW)
        target_link_options(client PRIVATE -static)
    endif()
endif()
