# ArduinoJson is header-only; host tests fetch the same version the firmware pins.
FetchContent_Declare(
  arduinojson
  GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git
  GIT_TAG v7.4.2
)
FetchContent_GetProperties(arduinojson)
if(NOT arduinojson_POPULATED)
  FetchContent_Populate(arduinojson)
endif()

add_executable(WaveformModelTest
  WaveformModelTest.cpp
  ${REPO_ROOT}/src/waveform/WaveformModel.cpp
)

target_include_directories(WaveformModelTest PRIVATE
  ${REPO_ROOT}/src/waveform
  ${arduinojson_SOURCE_DIR}/src
)

target_link_libraries(WaveformModelTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(WaveformModelTest)
