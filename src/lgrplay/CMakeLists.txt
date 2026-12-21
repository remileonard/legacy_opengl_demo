# lgrplay, the playback of a recorded DIS exercise (.lgr) on the Performer
# layer of src/porting/performer: its scene graph and its OpenFlight loader
set(PFC_DIR ${CMAKE_SOURCE_DIR}/src/porting/performer)
set(LGRPLAY_SOURCES lgrplay.c
    ${PFC_DIR}/pf_runtime.c ${PFC_DIR}/pf_scene.c ${PFC_DIR}/pfd_util.c ${PFC_DIR}/pfd_flt.c
    ${PFC_DIR}/pfu_util.c ${PFC_DIR}/pfu_gui.c ${PFC_DIR}/pfu_path.c ${PFC_DIR}/pfu_config.c ${PFC_DIR}/pfu_face.c ${PFC_DIR}/pfi_xformer.c
    ${PFC_DIR}/pf.c ${PFC_DIR}/pfb.c ${PFC_DIR}/dwb.c)

if(NOT WIN32)
    add_executable(lgrplay ${LGRPLAY_SOURCES})
else()
    add_executable(lgrplay WIN32 ${LGRPLAY_SOURCES})
    set_target_properties(lgrplay PROPERTIES LINK_FLAGS "/ENTRY:\"mainCRTStartup\"")
endif()
if (WIN32)
    target_link_libraries(lgrplay OpenGL::GL OpenGL::GLU $<IF:$<TARGET_EXISTS:FreeGLUT::freeglut>,FreeGLUT::freeglut,FreeGLUT::freeglut_static>)
    target_include_directories(lgrplay PRIVATE ${PFC_DIR}/win32)
    target_compile_definitions(lgrplay PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
else()
    target_link_libraries(lgrplay $<IF:$<TARGET_EXISTS:FreeGLUT::freeglut>,FreeGLUT::freeglut,FreeGLUT::freeglut_static> OpenGL::GLU OpenGL::GL m)
endif()
# the headers of Performer come before those of the system
target_include_directories(lgrplay BEFORE PRIVATE ${PFC_DIR}/include)
target_include_directories(lgrplay PRIVATE ${PFC_DIR} ${OPENGL_INCLUDE_DIRS} ${GLUT_INCLUDE_DIRS})
target_compile_options(lgrplay PRIVATE ${OPENGL_CFLAGS} ${GLUT_CFLAGS})
target_link_options(lgrplay PRIVATE ${OPENGL_LDFLAGS} ${GLUT_LDFLAGS})
