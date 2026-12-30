# Keep the product copy consistent in both languages and in the published
# documentation. Deliberately exclude dependencies, private files and builds.
get_filename_component(project "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
file(GLOB_RECURSE files
    "${project}/docs/README*" "${project}/examples/README*"
    "${project}/src/*.cpp" "${project}/src/*.hpp" "${project}/src/*.rc"
    "${project}/tools/*.html" "${project}/tools/report-*.py")
list(APPEND files "${project}/README.md")
string(ASCII 226 128 148 dash)
foreach(path IN LISTS files)
    file(READ "${path}" contents)
    if(contents MATCHES "${dash}|&mdash;|&#(8212|[xX]2014);" OR
       contents MATCHES [[\\(u2014|U00002014|x[Ee]2\\x80\\x94)]])
        message(FATAL_ERROR "Remove U+2014 from ${path}")
    endif()
endforeach()
