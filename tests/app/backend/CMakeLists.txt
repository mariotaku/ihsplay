# The app's own event handling, with a stand-in for ihslib. So use ihslib's headers, but don't link it.
ihsplay_add_test(stream_events
        SOURCES test_stream_events.c
        ${CMAKE_SOURCE_DIR}/app/app.c
        ${CMAKE_SOURCE_DIR}/app/app_events.c
        ${CMAKE_SOURCE_DIR}/app/app_gamepad.c
        ${CMAKE_SOURCE_DIR}/app/backend/input_manager.c
        ${CMAKE_SOURCE_DIR}/app/backend/stream/stream_input.c
        ${CMAKE_SOURCE_DIR}/app/backend/stream/stream_manager.c
        ${CMAKE_SOURCE_DIR}/app/util/listeners_list.c
        INCLUDES $<TARGET_PROPERTY:ihsplay,INCLUDE_DIRECTORIES>
        LIBRARIES lvgl commons-array-list commons-logging ${SDL2_LIBRARIES})
