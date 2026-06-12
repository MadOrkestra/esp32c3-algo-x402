cmake_minimum_required(VERSION 3.16.0)
# Avoid git describe when the repo has no commits/tags yet.
set(PROJECT_VER "1.0.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32_x402)
