cmake_minimum_required(VERSION 3.16)
file(STRINGS VERSION LR_VERSION LIMIT_COUNT 1)
project(LotRadio VERSION ${LR_VERSION} LANGUAGES C CXX)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS VERSION)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra)

# Built by scripts/build-deps.sh
if(NOT BA_DEPS)
	set(BA_DEPS ${CMAKE_SOURCE_DIR}/.deps/${CMAKE_SYSTEM_PROCESSOR})
endif()
find_package(Threads REQUIRED)
find_program(PYTHON3 python3 REQUIRED)

add_library(core STATIC src/core/accent.cpp src/core/bluetooth.cpp src/core/json.cpp src/core/library.cpp src/core/index.cpp src/core/lot.cpp src/core/receiver.cpp src/core/sound.cpp src/core/stream.cpp src/core/visuals.cpp)
target_include_directories(core PUBLIC src)
find_library(BA_Z NAMES z libz.so.1 REQUIRED)
target_link_libraries(core ${BA_Z})
add_executable(core-test tests/core_test.cpp)
target_link_libraries(core-test core)
add_executable(sound-test tests/sound_test.cpp)
target_link_libraries(sound-test core)

# Jeff Minter's light synths. Their code is kept as it is in the Apple TV app, so its warnings are not looked at
file(GLOB_RECURSE SYNTHS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/synths/*.cpp ${CMAKE_SOURCE_DIR}/src/synths/*.c)
add_library(synths STATIC ${SYNTHS})
target_include_directories(synths PUBLIC src PRIVATE src/synths src/synths/vlm src/synths/vlm2 src/synths/neon src/synths/old src/synths/st src/synths/st/musashi)
target_compile_features(synths PRIVATE cxx_std_20)
target_compile_options(synths PRIVATE -w -fno-math-errno -ffp-contract=off)
target_compile_definitions(synths PRIVATE MINIZ_NO_TIME NDEBUG)
target_link_libraries(synths GLESv2 Threads::Threads)
add_executable(visuals-test tests/visuals_test.cpp)
target_link_libraries(visuals-test core)
add_executable(synth-bench tests/synth_bench.cpp)
target_link_libraries(synth-bench synths EGL GLESv2)
target_link_options(synth-bench PRIVATE -static-libstdc++ -static-libgcc)

add_executable(lot-radio src/main.cpp src/app/app.cpp src/app/loading.cpp src/app/sound_view.cpp src/app/views.cpp src/app/visual_page.cpp src/app/visual_show.cpp src/app/visual_view.cpp src/platform/platform.cpp src/player/airplay.cpp src/player/bluetooth.cpp src/player/ffplayer.cpp src/player/mdns.cpp src/player/net.cpp src/player/outputs.cpp src/player/site.cpp src/player/speaker.cpp src/player/wifi.cpp src/ui/canvas.cpp src/ui/visualizer.cpp)
target_compile_definitions(lot-radio PRIVATE LR_VERSION="${LR_VERSION}")
target_include_directories(lot-radio PRIVATE ${BA_DEPS}/include ${BA_DEPS}/include/SDL2 /usr/include/freetype2)
# SDL2 and FreeType are BananaOS's own, FFmpeg is shipped with the app
if(NOT BA_SDL)
	set(BA_SDL ${BA_DEPS}/lib/libSDL2-2.0.so.0)
endif()
if(NOT BA_FREETYPE)
	find_library(BA_FREETYPE NAMES freetype libfreetype.so.6 REQUIRED)
endif()
target_link_libraries(lot-radio core synths ${BA_DEPS}/lib/libavformat.so.61 ${BA_DEPS}/lib/libavcodec.so.61 ${BA_DEPS}/lib/libswscale.so.8
	${BA_DEPS}/lib/libswresample.so.5 ${BA_DEPS}/lib/libavutil.so.59 ${BA_DEPS}/lib/libprojectM-4.so.4 EGL GLESv2 ${BA_SDL} ${BA_FREETYPE} Threads::Threads ${CMAKE_DL_LIBS})
target_link_options(lot-radio PRIVATE -static-libstdc++ -static-libgcc -Wl,--allow-shlib-undefined)
set_target_properties(lot-radio PROPERTIES BUILD_RPATH "${BA_DEPS}/lib" RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

file(GLOB VISUALS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/assets/visuals/*)
file(GLOB_RECURSE FONTS ${CMAKE_SOURCE_DIR}/assets/fonts/*)
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/share/.stamp
	COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/share/images
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/fonts ${CMAKE_BINARY_DIR}/share/fonts
	COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_BINARY_DIR}/share/presets
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets/visuals ${CMAKE_BINARY_DIR}/share/visuals
	COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_SOURCE_DIR}/assets/index.json ${CMAKE_BINARY_DIR}/share/index.json
	COMMAND ${PYTHON3} ${CMAKE_SOURCE_DIR}/tools/pack_assets.py ${CMAKE_BINARY_DIR}/share/images modern=${CMAKE_SOURCE_DIR}/assets/modern.png
	COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_BINARY_DIR}/share/.stamp
	DEPENDS tools/pack_assets.py assets/modern.png ${FONTS} ${VISUALS} VERBATIM)
add_custom_target(assets ALL DEPENDS ${CMAKE_BINARY_DIR}/share/.stamp)
add_dependencies(lot-radio assets)

# Measures picture against sound, see tests/sync_test.cpp
add_executable(sync-test EXCLUDE_FROM_ALL tests/sync_test.cpp src/player/airplay.cpp src/player/ffplayer.cpp src/player/mdns.cpp src/player/net.cpp src/player/outputs.cpp src/player/speaker.cpp src/player/wifi.cpp)
target_include_directories(sync-test PRIVATE ${BA_DEPS}/include ${BA_DEPS}/include/SDL2)
target_link_libraries(sync-test core ${BA_DEPS}/lib/libavformat.so.61 ${BA_DEPS}/lib/libavcodec.so.61 ${BA_DEPS}/lib/libswscale.so.8
	${BA_DEPS}/lib/libswresample.so.5 ${BA_DEPS}/lib/libavutil.so.59 ${BA_SDL} Threads::Threads ${CMAKE_DL_LIBS})
target_link_options(sync-test PRIVATE -static-libstdc++ -static-libgcc -Wl,--allow-shlib-undefined)
target_compile_definitions(sync-test PRIVATE LR_VERSION="${LR_VERSION}")
