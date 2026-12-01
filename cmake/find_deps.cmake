include(FetchContent)

if (IAVis_BUILD_3D OR IAVis_BUILD_CANVAS2D)
    if (NOT TARGET IAGHI)
        FetchContent_Declare(
                IAGHI
                GIT_REPOSITORY https://github.com/IASoft-PVT-LTD/IAGHI.git
                GIT_TAG        d56f0623c294cc1523c7938b95c415d149981e83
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
    if (NOT TARGET glm)
        FetchContent_Declare(
                glm
                GIT_REPOSITORY https://github.com/g-truc/glm
                GIT_TAG        1.0.3
                OVERRIDE_FIND_PACKAGE
        )
        FetchContent_MakeAvailable(glm)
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
