# 3.25: CMakePresets.json uses schema version 6.
cmake_minimum_required(VERSION 3.25)

project(
  Mdb2sqlCppQt6
  VERSION 1.5.11
  LANGUAGES CXX)
if(WIN32)
  enable_language(RC)
endif()

# Commit shown in Ajuda > Sobre: the packaging scripts pass it, a build in the clone reads it from Git.
set(MDB2SQL_COMMIT "$ENV{MDB2SQL_SHORT_SHA}")
if(NOT MDB2SQL_COMMIT)
  execute_process(
    COMMAND git rev-parse HEAD
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE MDB2SQL_COMMIT
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
if(NOT MDB2SQL_COMMIT)
  set(MDB2SQL_COMMIT "dev")
endif()
string(TIMESTAMP MDB2SQL_MOMENTO "%Y-%m-%dT%H:%M")
# Only the file that shows them is compiled again when they change.
set_source_files_properties(
  src/ui/Caixas.cpp
  PROPERTIES COMPILE_DEFINITIONS
             "MDB2SQL_COMMIT=\"${MDB2SQL_COMMIT}\";MDB2SQL_MOMENTO=\"${MDB2SQL_MOMENTO}\"")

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
  add_compile_options(/W4 /utf-8)
else()
  # Brace initialization that leaves trailing members at their defaults is the house style.
  add_compile_options(-Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
endif()
# Debug builds (dev preset) fail on any project warning; release is not blocked.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(CMAKE_COMPILE_WARNING_AS_ERROR ON)
endif()

qt_standard_project_setup(REQUIRES 6.6)

# Domain: engine-neutral DTOs, interfaces, cancellation token, SQL validator, formatting (Qt6::Core only).
add_library(
  mdb2sql_dominio STATIC
  src/dominio/Tipos.h
  src/dominio/TokenCancelamento.h
  src/dominio/Interfaces.h
  src/dominio/Arquivos.h
  src/dominio/Arquivos.cpp
  src/dominio/DecimalExato.h
  src/dominio/DecimalExato.cpp
  src/dominio/Formatacao.h
  src/dominio/Formatacao.cpp
  src/dominio/Idioma.h
  src/dominio/Idioma.cpp
  src/dominio/ModelosSql.h
  src/dominio/ModelosSql.cpp
  src/dominio/ValidadorSql.h
  src/dominio/ValidadorSql.cpp)
target_include_directories(mdb2sql_dominio PUBLIC src)
target_link_libraries(mdb2sql_dominio PUBLIC Qt6::Core)
qt_add_resources(
  mdb2sql_dominio
  "mdb2sql_idiomas"
  PREFIX "/idiomas"
  BASE "resources/idiomas"
  FILES
    resources/idiomas/pt-BR.json
    resources/idiomas/en.json
    resources/idiomas/es.json)

# Infra: SQLite + DuckDB C API, Access ODBC + mdbtools fallback, term search, CSV/XLSX/DuckDB exporters, worker thread.
add_library(
  mdb2sql_infra STATIC
  src/infra/ClausulasSql.h
  src/infra/ClausulasSql.cpp
  src/infra/DuckDbApi.h
  src/infra/DuckDbApi.cpp
  src/infra/CatalogoSqlite.h
  src/infra/CatalogoSqlite.cpp
  src/infra/CatalogoDuckDb.h
  src/infra/CatalogoDuckDb.cpp
  src/infra/ConversorAccess.h
  src/infra/ConversorAccess.cpp
  src/infra/ConversorAccessOdbc.h
  src/infra/ConversorAccessOdbc.cpp
  src/infra/EscritorXlsx.h
  src/infra/EscritorXlsx.cpp
  src/infra/GravadorSqlite.h
  src/infra/GravadorSqlite.cpp
  src/infra/LinhasMarcadas.h
  src/infra/LinhasMarcadas.cpp
  src/infra/PastaTemporaria.h
  src/infra/PastaTemporaria.cpp
  src/infra/PesquisaTermos.h
  src/infra/PesquisaTermos.cpp
  src/infra/Exportador.h
  src/infra/Exportador.cpp
  src/infra/WorkerBanco.h
  src/infra/WorkerBanco.cpp)
target_include_directories(mdb2sql_infra PUBLIC src)
target_link_libraries(mdb2sql_infra PUBLIC mdb2sql_dominio Qt6::Core Qt6::Sql)
if(WIN32)
  target_link_libraries(mdb2sql_infra PRIVATE odbc32)
endif()

# Models: QAbstractTableModel implementations, Qt6::Core + domain only (zero infra, zero Sql, zero Widgets).
add_library(
  mdb2sql_modelos STATIC
  src/modelos/ModeloPaginaTabela.h
  src/modelos/ModeloPaginaTabela.cpp
  src/modelos/ModeloListaTabelas.h
  src/modelos/ModeloListaTabelas.cpp
  src/modelos/OrdemResultado.h
  src/modelos/OrdemResultado.cpp)
target_include_directories(mdb2sql_modelos PUBLIC src)
target_link_libraries(mdb2sql_modelos PUBLIC mdb2sql_dominio Qt6::Core)

# The Advanced Search panel and the dialogs, then the whole window: also compiled in their tests.
set(MDB2SQL_UI_PESQUISA
    src/ui/CaixaBase.h
    src/ui/CaixaPreferencias.cpp
    src/ui/Caixas.h
    src/ui/Caixas.cpp
    src/ui/Colunas.h
    src/ui/Colunas.cpp
    src/ui/Preferencias.h
    src/ui/Preferencias.cpp
    src/ui/DicaTermos.h
    src/ui/DicaTermos.cpp
    src/ui/EtapasTermos.h
    src/ui/EtapasTermos.cpp
    src/ui/LayoutFluxo.h
    src/ui/Tema.h
    src/ui/Textos.h
    src/ui/PainelPesquisaAvancada.h
    src/ui/PainelPesquisaAvancada.cpp)
set(MDB2SQL_UI_JANELA
    ${MDB2SQL_UI_PESQUISA}
    src/ui/BotaoAngulo.h
    src/ui/CaixaAndamento.h
    src/ui/DicaTexto.h
    src/ui/Grades.h
    src/ui/ListaTabelas.h
    src/ui/RotuloElidido.h
    src/ui/PainelLog.h
    src/ui/PainelLog.cpp
    src/ui/JanelaPrincipal.h
    src/ui/JanelaPrincipal.cpp
    src/ui/JanelaBusca.cpp
    src/ui/JanelaDados.cpp
    src/ui/JanelaExportacao.cpp
    src/ui/JanelaExportar.cpp
    src/ui/JanelaGrades.cpp
    src/ui/JanelaMarcas.cpp
    src/ui/JanelaMenus.cpp
    src/ui/JanelaPreferencias.cpp
    src/ui/JanelaSql.cpp
    src/ui/JanelaTabelas.cpp)
qt_add_executable(mdb2sql_cpp_qt6 WIN32 src/main.cpp ${MDB2SQL_UI_JANELA})

# The texts of Qt itself (menu of the text boxes, its dialogs) in Portuguese and Spanish, inside the program.
set(_mdb2sql_qt_textos "")
foreach(_lingua pt_BR es)
  set(_arquivo "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}/qtbase_${_lingua}.qm")
  if(EXISTS "${_arquivo}")
    list(APPEND _mdb2sql_qt_textos "${_arquivo}")
  else()
    message(STATUS "Qt texts not found, they stay in English: ${_arquivo}")
  endif()
endforeach()
if(_mdb2sql_qt_textos)
  qt_add_resources(
    mdb2sql_cpp_qt6
    "mdb2sql_qt_textos"
    PREFIX "/qt"
    BASE "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}"
    FILES ${_mdb2sql_qt_textos})
endif()
if(WIN32)
  set(MDB2SQL_ICO_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources/mdb2sql.ico")
  configure_file(resources/mdb2sql.rc.in "${CMAKE_CURRENT_BINARY_DIR}/mdb2sql.rc" @ONLY)
  target_sources(mdb2sql_cpp_qt6 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/mdb2sql.rc")
endif()
qt_add_resources(
  mdb2sql_cpp_qt6
  "mdb2sql_icones"
  PREFIX "/recursos"
  BASE "resources"
  FILES
    resources/mdb2sql.ico
    resources/mdb2sql.png)
target_compile_definitions(mdb2sql_cpp_qt6 PRIVATE MDB2SQL_VERSAO="${PROJECT_VERSION}")
target_link_libraries(mdb2sql_cpp_qt6 PRIVATE mdb2sql_modelos mdb2sql_infra Qt6::Widgets)

# Access support needs mdbtools (mdb-schema + mdb-export). The binaries are copied to
# <exe dir>/mdbtools, where ConversorAccess looks first; no local path is embedded in the binary.
if(WIN32)
  set(_mdb2sql_mdbtools_padrao "${CMAKE_CURRENT_SOURCE_DIR}/../zig_imgui/.tools/mdbtools-1.0.1")
else()
  set(_mdb2sql_mdbtools_padrao
      "${CMAKE_CURRENT_SOURCE_DIR}/../zig_imgui/.tools/mdbtools-1.0.1-linux")
endif()
set(MDB2SQL_MDBTOOLS_DIR
    "${_mdb2sql_mdbtools_padrao}"
    CACHE PATH "Folder with mdb-schema and mdb-export to copy next to the executable")
if(EXISTS "${MDB2SQL_MDBTOOLS_DIR}/mdb-export${CMAKE_EXECUTABLE_SUFFIX}")
  add_custom_target(
    mdb2sql_mdbtools ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${MDB2SQL_MDBTOOLS_DIR}"
            "$<TARGET_FILE_DIR:mdb2sql_cpp_qt6>/mdbtools"
    COMMENT "Copying mdbtools next to the executable")
  add_dependencies(mdb2sql_cpp_qt6 mdb2sql_mdbtools)
else()
  message(WARNING "mdbtools not found in ${MDB2SQL_MDBTOOLS_DIR}: opening .accdb/.mdb "
                  "will fail and mdb2sql_access_export_tests will fail. Set MDB2SQL_MDBTOOLS_DIR.")
endif()

if(WIN32)
  set(_mdb2sql_duckdb_nome "duckdb.dll")
elseif(APPLE)
  set(_mdb2sql_duckdb_nome "libduckdb.dylib")
else()
  set(_mdb2sql_duckdb_nome "libduckdb.so")
endif()
set(MDB2SQL_DUCKDB_DLL
    "${CMAKE_CURRENT_SOURCE_DIR}/../zig_imgui/zig-out/bin/${_mdb2sql_duckdb_nome}"
    CACHE FILEPATH "Optional DuckDB shared library copied next to the executable")
if(EXISTS "${MDB2SQL_DUCKDB_DLL}")
  add_custom_target(
    mdb2sql_duckdb_dll ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MDB2SQL_DUCKDB_DLL}"
            "${CMAKE_CURRENT_BINARY_DIR}/"
    COMMENT "Copying DuckDB shared library next to the executable")
  add_dependencies(mdb2sql_cpp_qt6 mdb2sql_duckdb_dll)
endif()

if(MDB2SQL_BUILD_TESTS)
  enable_testing()

  add_executable(mdb2sql_idioma_tests tests/IdiomaTests.cpp)
  target_link_libraries(mdb2sql_idioma_tests PRIVATE mdb2sql_dominio Qt6::Test)
  target_compile_definitions(mdb2sql_idioma_tests PRIVATE MDB2SQL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME mdb2sql_idioma_tests COMMAND mdb2sql_idioma_tests)
  set_tests_properties(mdb2sql_idioma_tests PROPERTIES LABELS "dominio" TIMEOUT 60)

  add_executable(mdb2sql_catalogo_tests tests/CatalogoTests.cpp)
  target_link_libraries(mdb2sql_catalogo_tests PRIVATE mdb2sql_infra Qt6::Test)
  add_test(NAME mdb2sql_catalogo_tests COMMAND mdb2sql_catalogo_tests)
  set_tests_properties(mdb2sql_catalogo_tests PROPERTIES LABELS "infra" TIMEOUT 60)

  add_executable(mdb2sql_worker_tests tests/WorkerTests.cpp)
  target_link_libraries(mdb2sql_worker_tests PRIVATE mdb2sql_infra Qt6::Test)
  add_test(NAME mdb2sql_worker_tests COMMAND mdb2sql_worker_tests)
  set_tests_properties(mdb2sql_worker_tests PROPERTIES LABELS "infra" TIMEOUT 60)

  add_executable(mdb2sql_modelo_tests tests/ModeloTests.cpp)
  target_link_libraries(mdb2sql_modelo_tests PRIVATE mdb2sql_modelos Qt6::Test)
  add_test(NAME mdb2sql_modelo_tests COMMAND mdb2sql_modelo_tests)
  set_tests_properties(mdb2sql_modelo_tests PROPERTIES LABELS "modelos" TIMEOUT 60)

  add_executable(mdb2sql_access_export_tests tests/AccessExportTests.cpp)
  target_link_libraries(mdb2sql_access_export_tests PRIVATE mdb2sql_infra Qt6::Test)
  target_compile_definitions(mdb2sql_access_export_tests
                             PRIVATE MDB2SQL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  if(TARGET mdb2sql_mdbtools)
    add_dependencies(mdb2sql_access_export_tests mdb2sql_mdbtools)
  endif()
  add_test(NAME mdb2sql_access_export_tests COMMAND mdb2sql_access_export_tests)
  set_tests_properties(mdb2sql_access_export_tests PROPERTIES LABELS "infra" TIMEOUT 60)

  add_executable(mdb2sql_termos_tests tests/PesquisaTermosTests.cpp)
  target_link_libraries(mdb2sql_termos_tests PRIVATE mdb2sql_infra Qt6::Test)
  add_test(NAME mdb2sql_termos_tests COMMAND mdb2sql_termos_tests)
  set_tests_properties(mdb2sql_termos_tests PROPERTIES LABELS "infra" TIMEOUT 60)

  add_executable(mdb2sql_ui_termos_tests tests/PainelPesquisaAvancadaTests.cpp ${MDB2SQL_UI_PESQUISA})
  qt_add_resources(
    mdb2sql_ui_termos_tests
    "mdb2sql_icones_teste"
    PREFIX "/recursos"
    BASE "resources"
    FILES
      resources/mdb2sql.ico
      resources/mdb2sql.png)
  target_compile_definitions(mdb2sql_ui_termos_tests
                             PRIVATE MDB2SQL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(mdb2sql_ui_termos_tests PRIVATE mdb2sql_modelos mdb2sql_infra Qt6::Widgets
                                                        Qt6::Test)
  add_test(NAME mdb2sql_ui_termos_tests COMMAND mdb2sql_ui_termos_tests)
  set_tests_properties(mdb2sql_ui_termos_tests PROPERTIES LABELS "ui" TIMEOUT 60)

  add_executable(mdb2sql_regressao_tests tests/RegressaoDadosTests.cpp)
  target_link_libraries(mdb2sql_regressao_tests PRIVATE mdb2sql_infra Qt6::Test)
  if(TARGET mdb2sql_duckdb_dll)
    add_dependencies(mdb2sql_regressao_tests mdb2sql_duckdb_dll)
  endif()
  add_test(NAME mdb2sql_regressao_tests COMMAND mdb2sql_regressao_tests)
  set_tests_properties(mdb2sql_regressao_tests PROPERTIES LABELS "infra" TIMEOUT 60)

  add_executable(mdb2sql_fatia3_tests tests/Fatia3Tests.cpp)
  target_link_libraries(mdb2sql_fatia3_tests PRIVATE mdb2sql_infra Qt6::Test)
  target_compile_definitions(mdb2sql_fatia3_tests
                             PRIVATE MDB2SQL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  if(TARGET mdb2sql_duckdb_dll)
    add_dependencies(mdb2sql_fatia3_tests mdb2sql_duckdb_dll)
  endif()
  if(TARGET mdb2sql_mdbtools)
    add_dependencies(mdb2sql_fatia3_tests mdb2sql_mdbtools)
  endif()
  add_test(NAME mdb2sql_fatia3_tests COMMAND mdb2sql_fatia3_tests)
  set_tests_properties(mdb2sql_fatia3_tests PROPERTIES LABELS "infra" TIMEOUT 60)

  add_executable(mdb2sql_janela_tests tests/JanelaPrincipalTests.cpp ${MDB2SQL_UI_JANELA})
  qt_add_resources(
    mdb2sql_janela_tests
    "mdb2sql_icones_janela_teste"
    PREFIX "/recursos"
    BASE "resources"
    FILES
      resources/mdb2sql.ico
      resources/mdb2sql.png)
  target_compile_definitions(mdb2sql_janela_tests PRIVATE MDB2SQL_VERSAO="${PROJECT_VERSION}")
  target_link_libraries(mdb2sql_janela_tests PRIVATE mdb2sql_modelos mdb2sql_infra Qt6::Widgets
                                                     Qt6::Test)
  if(TARGET mdb2sql_duckdb_dll)
    add_dependencies(mdb2sql_janela_tests mdb2sql_duckdb_dll)
  endif()
  add_test(NAME mdb2sql_janela_tests COMMAND mdb2sql_janela_tests)
  set_tests_properties(mdb2sql_janela_tests PROPERTIES LABELS "ui" TIMEOUT 60)
endif()
