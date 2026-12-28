# Se puede configurar solo (cmake -S server), sin core/ ni Qt: es lo que hace
# el Dockerfile. Tambien desde la raiz con -DCRUSADER_BUILD_SERVER=ON.
cmake_minimum_required(VERSION 3.20)
project(crusader_server CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(NOT MSVC)
  add_compile_options(-Wall -Wextra)
endif()

find_package(Threads REQUIRED)
find_package(OpenSSL 3.0 REQUIRED)
if(WIN32)
  find_package(unofficial-sqlite3 CONFIG REQUIRED)
  set(CRUSADER_SQLITE unofficial::sqlite3::sqlite3)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3>=3.37)
  set(CRUSADER_SQLITE PkgConfig::SQLITE3)
endif()
# Solo cabeceras (Asio y Beast).
find_path(BOOST_INCLUDE_DIR boost/beast/core/tcp_stream.hpp REQUIRED)

add_library(crusader_server_lib STATIC
  src/Crypto.cpp
  src/Database.cpp
  src/Server.cpp
)
target_include_directories(crusader_server_lib PUBLIC
  src
  ${CMAKE_CURRENT_SOURCE_DIR}/../protocol/include
)
target_include_directories(crusader_server_lib SYSTEM PUBLIC ${BOOST_INCLUDE_DIR})
target_link_libraries(crusader_server_lib PUBLIC
  OpenSSL::SSL OpenSSL::Crypto ${CRUSADER_SQLITE} Threads::Threads)

# El servidor es para Linux. En Windows solo se compila la biblioteca, para
# los tests de sincronizacion de la app.
if(WIN32)
  target_compile_definitions(crusader_server_lib PUBLIC _WIN32_WINNT=0x0A00)
  return()
endif()

add_executable(crusader_server src/main.cpp)
target_link_libraries(crusader_server PRIVATE crusader_server_lib)

enable_testing()
add_executable(crusader_server_tests tests/test_server.cpp)
target_link_libraries(crusader_server_tests PRIVATE crusader_server_lib)
add_test(NAME server_tests COMMAND crusader_server_tests)
