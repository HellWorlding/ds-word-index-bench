cmake_minimum_required(VERSION 3.20)
project(ds_word_index_bench LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 측정은 Release(-O2)로 한다 (D30).
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_FLAGS_RELEASE "-O2")
set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g")

# 헤더만으로 된 라이브러리. 모든 구조는 src/wix/ 아래에 있다.
add_library(wix INTERFACE)
target_include_directories(wix INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(wix INTERFACE -Wall -Wextra -Wpedantic)

# 테스트: tests/test_*.cpp 파일 하나가 실행 파일 하나, 테스트 하나가 된다.
# 새 테스트는 파일만 추가하면 된다. 이 파일을 고칠 필요가 없다.
enable_testing()
file(GLOB WIX_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.cpp)
foreach(test_source ${WIX_TEST_SOURCES})
  get_filename_component(test_name ${test_source} NAME_WE)
  add_executable(${test_name} ${test_source})
  target_link_libraries(${test_name} PRIVATE wix)
  target_compile_definitions(${test_name} PRIVATE WIX_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()

# 측정 프로그램: 같은 소스에서 실행 파일 둘을 만든다 (D32).
#   wix_bench_time   시간 측정용. 계수기 코드가 들어가지 않는다.
#   wix_bench_count  비교 횟수용. WIX_COUNT를 정의한다.
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/bench/bench_main.cpp)
  add_executable(wix_bench_time bench/bench_main.cpp)
  target_link_libraries(wix_bench_time PRIVATE wix)
  add_executable(wix_bench_count bench/bench_main.cpp)
  target_link_libraries(wix_bench_count PRIVATE wix)
  target_compile_definitions(wix_bench_count PRIVATE WIX_COUNT)
endif()
