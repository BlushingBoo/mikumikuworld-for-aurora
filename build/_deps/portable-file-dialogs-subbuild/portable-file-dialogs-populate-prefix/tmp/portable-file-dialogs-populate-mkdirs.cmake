# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file LICENSE.rst or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION ${CMAKE_VERSION}) # this file comes with cmake

# If CMAKE_DISABLE_SOURCE_CHANGES is set to true and the source directory is an
# existing directory in our source tree, calling file(MAKE_DIRECTORY) on it
# would cause a fatal error, even though it would be a no-op.
if(NOT EXISTS "D:/Fiverr/MMW4A_v4.3.1_src/build/_deps/portable-file-dialogs-src")
  file(MAKE_DIRECTORY "D:/Fiverr/MMW4A_v4.3.1_src/build/_deps/portable-file-dialogs-src")
endif()
file(MAKE_DIRECTORY
  "D:/Fiverr/MMW4A_v4.3.1_src/build/_deps/portable-file-dialogs-build"
  "D:/Fiverr/MMW4A_v4.3.1_src/build/_deps/portable-file-dialogs-subbuild/portable-file-dialogs-populate-prefix"
  "D:/Fiverr/MMW4A_v4.3.1_src/build/_deps/portable-file-dialogs-subbuild/portable-file-dialogs-populate-prefix/tmp"
  "D:/Fiverr/MMW4A_v4.3.1_src/build/_deps/portable-file-dialogs-subbuild/portable-file-dialogs-populate-prefix/src/portable-file-dialogs-populate-stamp"
  "D:/Fiverr/MMW4A_v4.3.1_src/build/_deps/portable-file-dialogs-subbuild/portable-file-dialogs-populate-prefix/src"
  "D:/Fiverr/MMW4A_v4.3.1_src/build/_deps/portable-file-dialogs-subbuild/portable-file-dialogs-populate-prefix/src/portable-file-dialogs-populate-stamp"
)

set(configSubDirs Debug)
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "D:/Fiverr/MMW4A_v4.3.1_src/build/_deps/portable-file-dialogs-subbuild/portable-file-dialogs-populate-prefix/src/portable-file-dialogs-populate-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "D:/Fiverr/MMW4A_v4.3.1_src/build/_deps/portable-file-dialogs-subbuild/portable-file-dialogs-populate-prefix/src/portable-file-dialogs-populate-stamp${cfgdir}") # cfgdir has leading slash
endif()
