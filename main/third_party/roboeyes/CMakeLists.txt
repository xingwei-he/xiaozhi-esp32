cmake_minimum_required(VERSION 3.16)

# Helper for the vendored RoboEyes port. The main component adds
# third_party/roboeyes/src to INCLUDE_DIRS and compiles roboeyes_gfx.cc
# directly; these variables are kept for reuse by other components.
set(ROBOEYES_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/roboeyes_gfx.cc"
    PARENT_SCOPE)
set(ROBOEYES_INCLUDE_DIRS
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    PARENT_SCOPE)
