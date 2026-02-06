# MAC Address Spoofer for Windows
# Build with: cmake -B build && cmake --build build --config Release

cmake_minimum_required(VERSION 3.10)
project(MacSpoof VERSION 2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Source files
add_executable(spoof spoof.cpp)

# Windows-specific settings
if(WIN32)
    # Link required Windows libraries
    target_link_libraries(spoof PRIVATE
        iphlpapi      # GetAdaptersAddresses
        wlanapi       # WLAN APIs
        ws2_32        # Winsock
        setupapi      # SetupAPI for device management
        wininet       # Internet connectivity check
    )
    
    # Request admin privileges via manifest
    if(MSVC)
        set_target_properties(spoof PROPERTIES
            LINK_FLAGS "/MANIFESTUAC:\"level='requireAdministrator' uiAccess='false'\""
        )
    endif()
    
    # Static linking for portability
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endif()

# Installation
install(TARGETS spoof
    RUNTIME DESTINATION bin
)
