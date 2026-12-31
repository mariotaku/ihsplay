# The session screen in real LVGL, with a stand-in for the stream manager and a pointer the test moves
ihsplay_add_test(session_overlay
        SOURCES test_session_overlay.c
        ${CMAKE_SOURCE_DIR}/app/ui/session/session.c
        ${CMAKE_SOURCE_DIR}/app/ui/session/connection_progress.c
        ${CMAKE_SOURCE_DIR}/app/ui/session/streaming_overlay.c
        INCLUDES $<TARGET_PROPERTY:ihsplay,INCLUDE_DIRECTORIES>
        LIBRARIES lvgl commons-array-list commons-logging ${SDL2_LIBRARIES})
