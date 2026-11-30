# The following lines of boilerplate have to be in your project's CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

# The app's version, shown on its web page and in idf.py airflash-info. Bump it, run idf.py airflash-flash, reload the page.
set(PROJECT_VER "1.0.0")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(airflash_demo)
