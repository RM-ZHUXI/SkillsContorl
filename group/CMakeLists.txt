set(SOURCES
    memory.cpp
    skillList.cpp
    skillgroup.cpp
    state.cpp
)


add_library(group SHARED ${SOURCES})

target_include_directories(group
    PUBLIC
        ${CMAKE_SOURCE_DIR}/include
        ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(group
    PUBLIC
        fmt::fmt
        spdlog::spdlog
        nlohmann_json::nlohmann_json
        yaml-cpp::yaml-cpp
        tools
        ${OpenCV_LIBS}
)

if(WIN32)
    target_compile_definitions(group PRIVATE TOOLS_EXPORTS)
endif()
