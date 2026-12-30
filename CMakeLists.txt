cmake_minimum_required(VERSION 3.20)

project(EvolBeing_Gen_Alpha LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
set(PYBIND11_FINDPYTHON ON)
find_package(Python 3.14 REQUIRED COMPONENTS Interpreter Development.Embed)
execute_process(COMMAND "${Python_EXECUTABLE}" -m pybind11 --cmakedir
    OUTPUT_VARIABLE _pybind11_dir OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE _pybind11_result)
if(_pybind11_result EQUAL 0)
    list(PREPEND CMAKE_PREFIX_PATH "${_pybind11_dir}")
endif()
find_package(pybind11 3.0 CONFIG REQUIRED)

add_library(GeomCore STATIC 
    src/SurfaceMesh.cpp
    src/ObjIO.cpp
    src/CartesianGrid.cpp
    src/Geometry2D.cpp
    src/ComputeMesh2D.cpp
    src/SpatialAlgorithms2D.cpp
    src/PoolValidation.cpp
    src/ComputeMeshValidation.cpp
)
target_include_directories(GeomCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(GeomCore PUBLIC cxx_std_20)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(EvolBeing_Gen_Alpha
            app/main.cpp
            app/MainWindow.cpp
            include/MainWindow.hpp
            app/ScriptEngine.cpp
            app/Gui2DWindow.cpp
            include/Gui2DWindow.hpp
            app/MeshGraphicsView.cpp
            include/MeshGraphicsView.hpp
            )
target_include_directories(EvolBeing_Gen_Alpha
                    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include
                    )

target_link_libraries(EvolBeing_Gen_Alpha 
                      PRIVATE 
                        GeomCore
                        Qt6::Widgets
                        pybind11::embed
                      )

if(MSVC)
    target_compile_options(GeomCore PRIVATE /W4 /permissive-)
    target_compile_options(EvolBeing_Gen_Alpha PRIVATE /W4 /permissive-)
endif()
include(CTest)
if(BUILD_TESTING)
    add_executable(Geometry2DTests tests/Geometry2DTests.cpp)
    target_link_libraries(Geometry2DTests PRIVATE GeomCore)
    add_test(NAME Geometry2DTests COMMAND Geometry2DTests)
    add_executable(Geometry2DStage4Tests tests/Geometry2DStage4Tests.cpp)
    target_link_libraries(Geometry2DStage4Tests PRIVATE GeomCore)
    add_test(NAME Geometry2DStage4Tests COMMAND Geometry2DStage4Tests)
endif()
if(BUILD_TESTING)
    add_executable(Geometry2DPointerTests tests/Geometry2DPointerTests.cpp)
    target_link_libraries(Geometry2DPointerTests PRIVATE GeomCore)
    add_test(NAME Geometry2DPointerTests COMMAND Geometry2DPointerTests)
endif()
if(BUILD_TESTING)
    add_executable(Geometry2DMergeTests tests/Geometry2DMergeTests.cpp)
    target_link_libraries(Geometry2DMergeTests PRIVATE GeomCore)
    add_test(NAME Geometry2DMergeTests COMMAND Geometry2DMergeTests)
endif()

if(BUILD_TESTING)
    add_executable(CartesianGridOriginTests tests/CartesianGridOriginTests.cpp)
    target_link_libraries(CartesianGridOriginTests PRIVATE GeomCore)
    add_test(NAME CartesianGridOriginTests COMMAND CartesianGridOriginTests)
endif()

if(BUILD_TESTING)
    add_executable(PoolValidationTests tests/PoolValidationTests.cpp)
    target_link_libraries(PoolValidationTests PRIVATE GeomCore)
    add_test(NAME PoolValidationTests COMMAND PoolValidationTests)
endif()

if(BUILD_TESTING)
    add_executable(ComputeMeshValidationTests tests/ComputeMeshValidationTests.cpp)
    target_link_libraries(ComputeMeshValidationTests PRIVATE GeomCore)
    add_test(NAME ComputeMeshValidationTests COMMAND ComputeMeshValidationTests)
endif()
