include(FetchContent)

if (IAVis_BUILD_3D OR IAVis_BUILD_CANVAS2D)
    if (NOT TARGET IAGHI)
        FetchContent_Declare(
                IAGHI
                GIT_REPOSITORY https://github.com/auxid-org/iaghi.git
                GIT_TAG        b7f57c3da684975ac01cc394a9c314ed6a71e801
                OVERRIDE_FIND_PACKAGE
        )

        set(IAGHI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        if (EMSCRIPTEN)
            # The 3D renderer needs the utils for image upload; its shaders are WGSL, so never GLSL.
            set(IAGHI_BUILD_UTILS ${IAVis_BUILD_3D} CACHE BOOL "Build IAGHI utility module" FORCE)
            set(IAGHI_BUILD_UTILS_GLSL OFF CACHE BOOL "Build GLSL-to-SPIR-V compiler in GHI Utils" FORCE)
        else ()
            set(IAGHI_BUILD_UTILS ON CACHE BOOL "Build IAGHI utility module (GLSL, image upload)" FORCE)
            set(IAGHI_BUILD_UTILS_GLSL ON CACHE BOOL "Build GLSL-to-SPIR-V compiler in GHI Utils" FORCE)
        endif ()

        FetchContent_MakeAvailable(IAGHI)
    else ()
        message(STATUS "IAVis: Using external IAGHI target provided by parent project")
    endif ()
endif ()

if (IAVis_BUILD_3D)
    if (NOT TARGET iamath)
        FetchContent_Declare(
                iamath
                GIT_REPOSITORY https://github.com/auxid-org/iamath.git
                GIT_TAG        a53ae578d6d9b08eb16f677418b46bfaae607509
        )
        FetchContent_MakeAvailable(iamath)
    endif ()

    if (IAVis_BUILD_EXAMPLES AND NOT EMSCRIPTEN)
        FetchContent_Declare(
                SDL
                GIT_REPOSITORY https://github.com/libsdl-org/SDL
                GIT_TAG        release-3.4.20
                OVERRIDE_FIND_PACKAGE
        )
        FetchContent_MakeAvailable(SDL)
    endif ()
endif ()
