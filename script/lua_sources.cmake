# The parts of Lua (the lua/ submodule, pinned to a release tag) that scripts
# use: the core, and the base, coroutine, table, string, math and utf8
# libraries.  io, os, package and debug, the standalone programs and linit.c
# (which would pull them in) are left out.  Sets COYOTE_LUA_SOURCES.
set(COYOTE_LUA_DIR "${CMAKE_CURRENT_LIST_DIR}/../lua")
set(COYOTE_LUA_SOURCES)
foreach(name lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser
             lstate lstring ltable ltm lundump lvm lzio
             lauxlib lbaselib lcorolib ltablib lstrlib lmathlib lutf8lib)
    list(APPEND COYOTE_LUA_SOURCES "${COYOTE_LUA_DIR}/${name}.c")
endforeach()
