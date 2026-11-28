cmake_minimum_required(VERSION 3.21)

project(ProtoboardAnalyzer
    VERSION 0.1.0
    DESCRIPTION "Analizador de componentes y conexiones en protoboard mediante OpenCV y Qt"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Activar procesamiento automático de Qt (MOC, UIC, RCC)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# Buscar dependencias: Qt6 (Widgets y Sql) y OpenCV
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Sql)
find_package(OpenCV REQUIRED)

# Archivos fuente organizados por módulos
set(PROJECT_SOURCES
    src/main.cpp
    src/models/Types.h
    src/database/DatabaseManager.h
    src/database/DatabaseManager.cpp
    src/vision/ProtoboardAnalyzer.h
    src/vision/ProtoboardAnalyzer.cpp
    src/vision/ComponentSegmenter.h
    src/vision/ComponentSegmenter.cpp
    src/vision/GridGeometry.h
    src/vision/FeatureExtractor.h
    src/vision/FeatureExtractor.cpp
    src/vision/PinDetector.h
    src/vision/PinDetector.cpp
    src/vision/PinMapper.h
    src/vision/PinMapper.cpp
    src/ui/GridCalibrationDialog.h
    src/ui/GridCalibrationDialog.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
    src/ui/MainWindow.ui
)

add_executable(${PROJECT_NAME} ${PROJECT_SOURCES})

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Sql
    ${OpenCV_LIBS}
)

# Prueba de validación OE2/OE3 (opcional): cmake -DPDI_BUILD_TESTS=ON
# Compara los pines detectados contra la verdad conocida de las muestras sintéticas
# y guarda las imágenes anotadas para revisión visual.
option(PDI_BUILD_TESTS "Compilar pruebas de validacion OE2/OE3" OFF)
if(PDI_BUILD_TESTS)
    add_executable(test_oe2_oe3
        tests/test_oe2_oe3.cpp
        src/vision/ProtoboardAnalyzer.cpp
        src/vision/ComponentSegmenter.cpp
        src/vision/FeatureExtractor.cpp
        src/vision/PinDetector.cpp
        src/vision/PinMapper.cpp
    )
    target_include_directories(test_oe2_oe3 PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(test_oe2_oe3 PRIVATE Qt6::Core Qt6::Gui ${OpenCV_LIBS})
endif()