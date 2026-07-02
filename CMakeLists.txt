cmake_minimum_required(VERSION 3.16)
project(netviz LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra)

# --- libpcap (required) ---
find_path(PCAP_INCLUDE_DIR pcap.h)
find_library(PCAP_LIBRARY NAMES pcap)

if(NOT PCAP_INCLUDE_DIR OR NOT PCAP_LIBRARY)
  message(FATAL_ERROR
    "libpcap not found. Install the development package:\n"
    "  Debian/Ubuntu : sudo apt install libpcap-dev\n"
    "  Fedora/RHEL   : sudo dnf install libpcap-devel\n"
    "  Arch          : sudo pacman -S libpcap\n"
    "  macOS         : brew install libpcap")
endif()

find_package(Threads REQUIRED)

add_executable(netviz
  backend/main.cpp
  backend/src/device.cpp
  backend/src/net_utils.cpp
  backend/src/oui.cpp
  backend/src/packet_capture.cpp
  backend/src/http_server.cpp
)

target_include_directories(netviz PRIVATE
  backend/include
  ${PCAP_INCLUDE_DIR}
)

target_link_libraries(netviz PRIVATE
  ${PCAP_LIBRARY}
  Threads::Threads
)

# Copy the frontend next to the binary so it can be found automatically.
add_custom_command(TARGET netviz POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/frontend
          $<TARGET_FILE_DIR:netviz>/frontend
  COMMENT "Copying frontend assets next to the netviz binary")
