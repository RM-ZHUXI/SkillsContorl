set(SOURCES
    calibrate_camera.cpp
    calibrate_headeye.cpp
    console.cpp
)


add_library(functions SHARED ${SOURCES})

target_include_directories(functions
    PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)

target_link_libraries(functions
    PUBLIC
        group
        fmt::fmt
        spdlog::spdlog
        nlohmann_json::nlohmann_json
        yaml-cpp::yaml-cpp
        tools
)

if(WIN32)
    target_compile_definitions(functions PRIVATE FUNCTIONS_EXPORTS)
endif()
