# Boost.Locale 1.84 passes include/boost/locale.hpp to
#   source_group(TREE .../include/boost/locale ...)
# which is not inside of that directory. CMake 4.5 reports it as an error, older versions let it pass.
# Runs in the source directory of Boost. The groups only sort files in an IDE.
set(_file "libs/locale/CMakeLists.txt")
file(READ "${_file}" _content)
string(REPLACE
    "source_group(TREE \"\${CMAKE_CURRENT_SOURCE_DIR}/include/boost/locale\" PREFIX"
    "source_group(TREE \"\${CMAKE_CURRENT_SOURCE_DIR}/include/boost\" PREFIX"
    _fixed "${_content}")
if (NOT _fixed STREQUAL _content)
    file(WRITE "${_file}" "${_fixed}")
    message(STATUS "Boost.Locale: source_group fixed")
elseif (NOT _content MATCHES "/include/boost\" PREFIX")
    message(WARNING "Boost.Locale: source_group was not found, fix-source-group.cmake may be obsolete")
endif ()
