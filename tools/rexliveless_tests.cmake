# Explicit test targets stay out of normal game builds and release payloads.
function(c2_rexliveless_tests root sdk imgui)
  set(guide "${root}/third_party/rexliveless")
  add_executable(rexliveless_log_test EXCLUDE_FROM_ALL "${root}/tools/rexliveless_log_test.cpp")
  target_include_directories(rexliveless_log_test PRIVATE "${sdk}/runtime")
  target_compile_options(rexliveless_log_test PRIVATE -UNDEBUG)
  target_compile_definitions(rexliveless_log_test PRIVATE _CRT_SECURE_NO_WARNINGS)
  add_test(NAME rexliveless_log COMMAND rexliveless_log_test)
  add_executable(rexliveless_input_test EXCLUDE_FROM_ALL
    "${root}/tools/rexliveless_input_test.cpp" "${root}/src/common/rexliveless.cpp" "${guide}/src/input.cpp"
    "${imgui}/imgui.cpp" "${imgui}/imgui_draw.cpp"
    "${imgui}/imgui_widgets.cpp" "${imgui}/imgui_tables.cpp")
  target_include_directories(rexliveless_input_test PRIVATE "${sdk}/runtime" "${guide}/include" "${imgui}")
  target_compile_definitions(rexliveless_input_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(rexliveless_input_test PRIVATE SDL3::SDL3-static)
  target_compile_options(rexliveless_input_test PRIVATE -UNDEBUG)
  add_test(NAME rexliveless_input COMMAND rexliveless_input_test)

  add_executable(rexliveless_backend_test EXCLUDE_FROM_ALL
    "${root}/tools/rexliveless_backend_test.cpp" "${guide}/src/server_backend.cpp"
    "${guide}/src/mock_backend.cpp" "${guide}/src/http.cpp")
  target_include_directories(rexliveless_backend_test PRIVATE "${sdk}/runtime" "${guide}/third_party")
  target_compile_options(rexliveless_backend_test PRIVATE -UNDEBUG)
  target_compile_definitions(rexliveless_backend_test PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
  if(WIN32)
    target_link_libraries(rexliveless_backend_test PRIVATE ws2_32 winhttp)
  else()
    target_link_libraries(rexliveless_backend_test PRIVATE ${CMAKE_DL_LIBS} pthread)
  endif()
  add_test(NAME rexliveless_backend COMMAND rexliveless_backend_test "${CMAKE_BINARY_DIR}/rexliveless-fixtures")

  add_executable(rexliveless_backend_order_test EXCLUDE_FROM_ALL
    "${root}/tests/rexliveless_backend_order_test.cpp" "${guide}/src/mock_backend.cpp")
  target_include_directories(rexliveless_backend_order_test PRIVATE "${sdk}/runtime" "${guide}/third_party")
  target_compile_definitions(rexliveless_backend_order_test PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
  add_test(NAME rexliveless_backend_order COMMAND rexliveless_backend_order_test "${CMAKE_BINARY_DIR}/rexliveless-fixtures")

  add_executable(rexliveless_runtime_test EXCLUDE_FROM_ALL
    "${root}/tests/rexliveless_runtime_test.cpp" "${guide}/src/guest.cpp"
    "${guide}/src/enumerator.cpp" "${guide}/src/net.cpp" "${guide}/src/xam_live.cpp"
    "${guide}/src/live_sessions.cpp" "${guide}/src/live_stats.cpp" "${guide}/src/live_storage.cpp"
    "${guide}/src/mock_backend.cpp")
  target_include_directories(rexliveless_runtime_test PRIVATE "${sdk}/runtime"
    "${guide}/src" "${guide}/include" "${guide}/third_party" "${imgui}")
  target_compile_options(rexliveless_runtime_test PRIVATE -UNDEBUG)
  target_compile_definitions(rexliveless_runtime_test PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
  if(WIN32)
    target_link_libraries(rexliveless_runtime_test PRIVATE ws2_32 iphlpapi)
  else()
    target_link_libraries(rexliveless_runtime_test PRIVATE pthread)
  endif()
  add_test(NAME rexliveless_runtime COMMAND rexliveless_runtime_test)

  add_executable(rexliveless_matchmaking_test EXCLUDE_FROM_ALL
    "${root}/tests/rexliveless_matchmaking_test.cpp" "${guide}/src/guest.cpp"
    "${guide}/src/enumerator.cpp" "${guide}/src/net.cpp" "${guide}/src/xam_live.cpp"
    "${guide}/src/live_sessions.cpp" "${guide}/src/live_stats.cpp" "${guide}/src/live_storage.cpp"
    "${guide}/src/server_backend.cpp" "${guide}/src/http.cpp" "${guide}/src/mock_backend.cpp")
  target_include_directories(rexliveless_matchmaking_test PRIVATE "${sdk}/runtime"
    "${guide}/src" "${guide}/include" "${guide}/third_party" "${imgui}")
  target_compile_options(rexliveless_matchmaking_test PRIVATE -UNDEBUG)
  target_compile_definitions(rexliveless_matchmaking_test PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
  if(WIN32)
    target_link_libraries(rexliveless_matchmaking_test PRIVATE ws2_32 iphlpapi winhttp)
  else()
    target_link_libraries(rexliveless_matchmaking_test PRIVATE ${CMAKE_DL_LIBS} pthread)
  endif()
  get_filename_component(cmake_bin "${CMAKE_COMMAND}" DIRECTORY)
  find_program(C2_FIXTURE_PYTHON NAMES python3 python HINTS "${cmake_bin}/../python")
  if(C2_FIXTURE_PYTHON)
    add_executable(achievements_test EXCLUDE_FROM_ALL
      "${root}/tests/achievements_test.cpp" "${sdk}/runtime/xam/achievements.cpp")
    target_include_directories(achievements_test PRIVATE "${sdk}/runtime")
    target_compile_options(achievements_test PRIVATE -UNDEBUG)
    target_compile_definitions(achievements_test PRIVATE _CRT_SECURE_NO_WARNINGS)
    add_test(NAME achievements_store COMMAND achievements_test "${CMAKE_BINARY_DIR}/achievement-fixtures")

    add_executable(rexliveless_achievements_test EXCLUDE_FROM_ALL
      "${root}/tests/rexliveless_achievements_test.cpp" "${guide}/src/server_backend.cpp"
      "${guide}/src/mock_backend.cpp" "${guide}/src/http.cpp")
    target_include_directories(rexliveless_achievements_test PRIVATE "${sdk}/runtime" "${guide}/third_party")
    target_compile_options(rexliveless_achievements_test PRIVATE -UNDEBUG)
    target_compile_definitions(rexliveless_achievements_test PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
    if(WIN32)
      target_link_libraries(rexliveless_achievements_test PRIVATE ws2_32 winhttp)
    else()
      target_link_libraries(rexliveless_achievements_test PRIVATE ${CMAKE_DL_LIBS} pthread)
    endif()
    add_test(NAME rexliveless_achievements COMMAND "${C2_FIXTURE_PYTHON}"
      "${root}/tools/rexliveless_achievements_fixture.py" "$<TARGET_FILE:rexliveless_achievements_test>"
      "${CMAKE_BINARY_DIR}/achievement-server-fixtures")
    set_tests_properties(rexliveless_achievements PROPERTIES TIMEOUT 30)
    add_test(NAME rexliveless_matchmaking COMMAND "${C2_FIXTURE_PYTHON}"
      "${root}/tools/rexliveless_matchmaking_fixture.py" --client "$<TARGET_FILE:rexliveless_matchmaking_test>"
      --directory "${CMAKE_BINARY_DIR}/rexliveless-matchmaking-fixtures")
    set_tests_properties(rexliveless_matchmaking PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
  endif()
endfunction()
