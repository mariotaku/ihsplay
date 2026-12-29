ihsplay_add_test(pairing_keys
        SOURCES test_pairing_keys.c
        ${CMAKE_SOURCE_DIR}/app/settings/pairing_keys.c
        ${CMAKE_SOURCE_DIR}/app/util/path_join.c
        INCLUDES ${INIH_INCLUDE_DIRS}
        LIBRARIES commons-logging commons-ini-writer ${INIH_LIBRARIES})
