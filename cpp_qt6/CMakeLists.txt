# 3.25: CMakePresets.json uses schema version 6.
cmake_minimum_required(VERSION 3.25)

project(
  Mdb2sqlCppQt6
  VERSION 0.1.0
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

option(MDB2SQL_BUILD_TESTS "Build tests" ON)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Sql Widgets)
if(MDB2SQL_BUILD_TESTS)
  find_package(Qt6 6.6 REQUIRED COMPONENTS Test)
endif()

if(MSVC)
  add_compile_options(/W4)
else()
  # Brace initialization that leaves trailing members at their defaults is the house style.
  add_compile_options(-Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
endif()
# Debug builds (dev preset) fail on any project warning; release is not blocked.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(CMAKE_COMPILE_WARNING_AS_ERROR ON)
endif()

qt_standard_project_setup(REQUIRES 6.6)

# Infra: SQLite through Qt SQL, no widgets (GUI without SQL, as in the SSA rules).
add_library(mdb2sql_infra STATIC src/infra/CatalogoSqlite.cpp)
target_include_directories(mdb2sql_infra PUBLIC src)
target_link_libraries(mdb2sql_infra PUBLIC Qt6::Core Qt6::Sql)

qt_add_executable(mdb2sql_cpp_qt6 WIN32 src/main.cpp src/ui/JanelaPrincipal.cpp)
target_link_libraries(mdb2sql_cpp_qt6 PRIVATE mdb2sql_infra Qt6::Widgets)

if(MDB2SQL_BUILD_TESTS)
  enable_testing()
  add_executable(mdb2sql_catalogo_tests tests/CatalogoTests.cpp)
  target_link_libraries(mdb2sql_catalogo_tests PRIVATE mdb2sql_infra Qt6::Test)
  # Generated database (never the owner's) comes from MDB2SQL_TEST_DB; without it the test is skipped.
  add_test(NAME mdb2sql_catalogo_tests COMMAND mdb2sql_catalogo_tests)
  set_tests_properties(mdb2sql_catalogo_tests PROPERTIES LABELS "infra" TIMEOUT 60)
endif()
