# Copyright (c) 2026 VillageSQL Contributors
#
# This program is free software; you can redistribute it and/or
# modify it under the terms of the GNU General Public License
# as published by the Free Software Foundation; either version 2
# of the License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, see <https://www.gnu.org/licenses/>.

cmake_minimum_required(VERSION 3.20)
project(vsql_textsearch LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(VTS_BUILD_TESTS "Build the unit tests" ON)

# Layers. Only src/vef gets the VillageSQL SDK include path; the layers
# below compile without it.
add_subdirectory(third_party/porter)
add_subdirectory(third_party/snowball)
add_subdirectory(src/analysis)
add_subdirectory(src/query)
add_subdirectory(src/scoring)
add_subdirectory(src/index)

# The extension (src/vef) needs the VillageSQL SDK. It uses the preview
# index and storage capabilities, which only the dev ABI headers carry in
# their current form. It is built by default when an SDK location is given,
# which is how the shared extension CI configures the build.
if(VillageSQL_BUILD_DIR OR VillageSQL_SDK_DIR)
  set(_vts_extension_default ON)
else()
  set(_vts_extension_default OFF)
endif()
option(VTS_BUILD_EXTENSION "Build the VillageSQL extension (needs the SDK)"
       ${_vts_extension_default})
if(VTS_BUILD_EXTENSION)
  set(VSQL_USE_DEV_ABI ON)
  list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
  find_package(VillageSQL REQUIRED)
  add_subdirectory(src/vef)
  VEF_CREATE_VEB(
    NAME vsql_textsearch
    LIBRARY_TARGET vsql_textsearch
    MANIFEST ${CMAKE_CURRENT_SOURCE_DIR}/manifest.json
  )
endif()

option(VTS_BUILD_TOOLS "Build the tools (relevance evaluation)" ON)
if(VTS_BUILD_TOOLS)
  add_subdirectory(tools)
endif()

if(VTS_BUILD_TESTS)
  enable_testing()
  add_subdirectory(test/unit)
endif()
