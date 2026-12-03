cmake_minimum_required(VERSION 3.21)

project(ProtoboardAnalyzer
    VERSION 1.0.0
    DESCRIPTION "Analizador de componentes y topología eléctrica en protoboard (YOLOv8 ONNX + OpenCV + Qt6)"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    add_compile_options(/utf-8)
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Sql)
find_package(OpenCV REQUIRED)

# Biblioteca central reutilizable (visión IA + base de datos SQLite)
add_library(ProtoboardCore STATIC
    src/models/Types.h
    src/database/DatabaseManager.h
    src/database/DatabaseManager.cpp
    src/vision/ProtoboardAnalyzer.h
    src/vision/ProtoboardAnalyzer.cpp
    src/vision/BoardCalibrator.h
    src/vision/BoardCalibrator.cpp
)

target_include_directories(ProtoboardCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${OpenCV_INCLUDE_DIRS}
)

target_compile_definitions(ProtoboardCore PUBLIC
    PDI_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(ProtoboardCore PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Sql
    ${OpenCV_LIBS}
)

# Ejecutable principal de escritorio Qt6 (WIN32 oculta consola negra en Windows)
add_executable(${PROJECT_NAME} WIN32
    src/main.cpp
    src/ui/GridCalibrationDialog.h
    src/ui/GridCalibrationDialog.cpp
    src/ui/CornerAdjustDialog.h
    src/ui/CornerAdjustDialog.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
    src/ui/MainWindow.ui
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    ProtoboardCore
    Qt6::Widgets
)

# Suite de pruebas automatizadas con CTest
enable_testing()
add_executable(ProtoboardTests
    tests/test_protoboard.cpp
)
target_link_libraries(ProtoboardTests PRIVATE
    ProtoboardCore
)
add_test(NAME ProtoboardPipelineTests COMMAND ProtoboardTests)

# Herramienta de validación de la calibración geométrica (opcional): -DPDI_BUILD_TESTS=ON
# Uso: test_calibracion <dir_salida> <imagen>[@x,y,w,h] ... -> guarda las 4 etapas por imagen
option(PDI_BUILD_TESTS "Compilar herramientas de validacion adicionales" OFF)
if(PDI_BUILD_TESTS)
    add_executable(test_calibracion tests/test_calibracion.cpp)
    target_link_libraries(test_calibracion PRIVATE ProtoboardCore)

    # Capturas de la GUI de calibración sin interacción (QT_QPA_PLATFORM=offscreen)
    add_executable(test_gui_calibracion
        tests/test_gui_calibracion.cpp
        src/ui/GridCalibrationDialog.h
        src/ui/GridCalibrationDialog.cpp
        src/ui/CornerAdjustDialog.h
        src/ui/CornerAdjustDialog.cpp
    )
    target_link_libraries(test_gui_calibracion PRIVATE ProtoboardCore Qt6::Widgets)
endif()
