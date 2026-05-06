cmake_minimum_required(VERSION 3.5)
project(powerup_wrapper)

# Custom rule to compile with eosio-cpp directly
# Note: The standard find_package(cdt) + add_contract approach does not work on macOS
# due to toolchain incompatibilities with the native compiler detection
add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/powerup.wasm ${CMAKE_BINARY_DIR}/powerup.abi
    COMMAND eosio-cpp -I${CMAKE_CURRENT_SOURCE_DIR}/include
            --contract=powerup
            --abigen
            --abigen_output=${CMAKE_BINARY_DIR}/powerup.abi
            -o ${CMAKE_BINARY_DIR}/powerup.wasm
            ${CMAKE_CURRENT_SOURCE_DIR}/src/powerup.cpp
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/powerup.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/include/powerup.hpp
    COMMENT "Building powerup contract with eosio-cpp"
)

add_custom_target(powerup ALL DEPENDS ${CMAKE_BINARY_DIR}/powerup.wasm ${CMAKE_BINARY_DIR}/powerup.abi)
