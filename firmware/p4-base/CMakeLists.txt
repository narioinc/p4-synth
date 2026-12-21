cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../../sdk/layer1"
    "${CMAKE_CURRENT_LIST_DIR}/../../sdk/layer2-fm1"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(p4_synth_base)
