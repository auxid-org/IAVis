include(FetchContent)

FetchContent_Declare(
        IAGHI
        GIT_REPOSITORY https://github.com/IASoft-PVT-LTD/IAGHI.git
        GIT_TAG        aa2f18c5a3d50201312faff3caabc3151cc12db4
        OVERRIDE_FIND_PACKAGE
)

FetchContent_Declare(
        glm
        GIT_REPOSITORY https://github.com/g-truc/glm
        GIT_TAG        1.0.3
        OVERRIDE_FIND_PACKAGE
)

set(IAGHI_BUILD_UTILS ON CACHE BOOL "Build IAGHI utility module (GLSL, image upload)" FORCE)

FetchContent_MakeAvailable(IAGHI glm)

if(IAVis_BUILD_EXAMPLES)
    FetchContent_Declare(
            SDL
            GIT_REPOSITORY https://github.com/libsdl-org/SDL
            GIT_TAG        release-3.4.20
            OVERRIDE_FIND_PACKAGE
    )

    FetchContent_MakeAvailable(SDL)
endif()
