# Programs on Wagner's graph library (see README.md). Built with
# -DNATIVEGUI_BUILD_EXAMPLES=ON.
add_executable(bouncing_box bouncing_box.c)
target_link_libraries(bouncing_box PRIVATE nativegui)
