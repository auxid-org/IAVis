include(FetchContent)

FetchContent_Declare(
        IAGHI
        GIT_REPOSITORY https://github.com/I-A-S/IAGHI
        GIT_TAG        main
        OVERRIDE_FIND_PACKAGE
)

FetchContent_Declare(
        glm
        GIT_REPOSITORY https://github.com/g-truc/glm
        GIT_TAG        master
        OVERRIDE_FIND_PACKAGE
)

set(IAGHI_BUILD_UTILS ON CACHE BOOL "Build IAGHI utility module (GLSL, image upload)" FORCE)

FetchContent_MakeAvailable(IAGHI glm)

if(IAVis_BUILD_EXAMPLES)
    FetchContent_Declare(
            SDL
            GIT_REPOSITORY https://github.com/libsdl-org/SDL
            GIT_TAG        main
            OVERRIDE_FIND_PACKAGE
    )

    FetchContent_MakeAvailable(SDL)
endif()
