# cmake -DFROM=<this folder> -DTO=<folder> -P unpack.cmake
file(REMOVE_RECURSE "${TO}")
file(GLOB WHEELS "${FROM}/*.whl")
foreach(WHEEL IN LISTS WHEELS)
    file(ARCHIVE_EXTRACT INPUT "${WHEEL}" DESTINATION "${TO}")
endforeach()
# Type descriptions of web frameworks and the like: thousands of files that scripts here have no use for.
file(REMOVE_RECURSE "${TO}/jedi/third_party/django-stubs" "${TO}/jedi/third_party/typeshed/stubs")
file(MAKE_DIRECTORY "${TO}/jedi/third_party/typeshed/stubs")
file(WRITE "${TO}/unpacked" "")
