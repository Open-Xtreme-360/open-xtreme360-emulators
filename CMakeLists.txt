# On a PC this builds the tests; with xsdk's toolchain file, as tools/build.sh does, the console's .xex files.
cmake_minimum_required(VERSION 3.25)
project(xtreme360-emulators VERSION 0.1.0 LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 17)
set(warnings -Wall -Wextra -Werror)
option(PLAYER_DEV "Plays alone when the launch data asks for it" OFF)
find_package(Threads REQUIRED)

# Cores, as their own Makefile.common lists their files. Each has the parts of libretro-common it was made with.
set(FCEUMM third_party/libretro-fceumm/src)
set(common ${FCEUMM}/drivers/libretro/libretro-common)
file(GLOB fceumm_sources ${FCEUMM}/boards/*.c ${FCEUMM}/input/*.c)
foreach(name cart cheat crc32 fceu-endian fceu-memory fceu fds fds_apu file filter general input md5 nsf palette ppu sound
		state video vsuni ines unif x6502 drivers/libretro/libretro drivers/libretro/libretro_dipswitch)
	list(APPEND fceumm_sources ${FCEUMM}/${name}.c)
endforeach()
foreach(name compat/compat_posix_string compat/compat_snprintf compat/compat_strcasestr compat/compat_strl compat/fopen_utf8
		encodings/encoding_crc32 encodings/encoding_utf features/features_cpu file/file_path file/file_path_io
		streams/file_stream string/rstrtod string/stdstring time/rtime vfs/vfs_implementation)
	list(APPEND fceumm_sources ${common}/${name}.c)
endforeach()
# Its own sync, which the C library has too.
set_source_files_properties(${FCEUMM}/boards/jyasic.c PROPERTIES COMPILE_DEFINITIONS sync=jyasic_sync)
add_library(fceumm STATIC ${fceumm_sources})
target_include_directories(fceumm PRIVATE ${FCEUMM} PUBLIC ${common}/include)
target_include_directories(fceumm PRIVATE ${FCEUMM}/drivers/libretro)
target_compile_definitions(fceumm PRIVATE __LIBRETRO__ PATH_MAX=1024 FCEU_VERSION_NUMERIC=9901 FRONTEND_SUPPORTS_RGB565
	$<$<BOOL:${XSDK}>:MSB_FIRST>)

set(GAMBATTE third_party/gambatte-libretro/libgambatte)
set(common ${GAMBATTE}/libretro-common)
file(GLOB gambatte_sources ${GAMBATTE}/src/*.cpp ${GAMBATTE}/src/mem/*.cpp ${GAMBATTE}/src/sound/*.cpp ${GAMBATTE}/src/video/*.cpp)
foreach(name libretro.cpp gambatte_log.c blipper.c cc_resampler.c)
	list(APPEND gambatte_sources ${GAMBATTE}/libretro/${name})
endforeach()
foreach(name compat/compat_posix_string compat/compat_snprintf compat/compat_strcasestr compat/compat_strl compat/fopen_utf8
		encodings/encoding_utf file/file_path file/file_path_io streams/file_stream streams/file_stream_transforms
		string/stdstring time/rtime vfs/vfs_implementation)
	list(APPEND gambatte_sources ${common}/${name}.c)
endforeach()
add_library(gambatte STATIC ${gambatte_sources})
target_include_directories(gambatte PRIVATE ${GAMBATTE}/src ${GAMBATTE}/include ${GAMBATTE}/../common ${GAMBATTE}/../common/resample
	${GAMBATTE}/libretro PUBLIC ${common}/include)
target_compile_definitions(gambatte PRIVATE HAVE_STDINT_H HAVE_INTTYPES_H __LIBRETRO__ VIDEO_RGB565 CC_RESAMPLER CC_RESAMPLER_NO_HIGHPASS
	$<$<BOOL:${XSDK}>:MSB_FIRST>)
target_compile_features(gambatte PRIVATE cxx_std_11)
set_target_properties(fceumm gambatte PROPERTIES C_STANDARD 99 CXX_STANDARD 14 CXX_STANDARD_REQUIRED OFF)

set(MGBA third_party/mgba/src)
set(mgba_sources ${MGBA}/platform/libretro/libretro.c ${MGBA}/platform/libretro/libretro-audio.c ${MGBA}/platform/libretro/libretro-vfs.c
	${MGBA}/third-party/inih/ini.c)
foreach(name core/bitmap-cache core/cache-set core/cheats core/config core/core core/directories core/interface core/lockstep core/log
		core/map-cache core/serialize core/sync core/thread core/tile-cache core/timing
		util/audio-buffer util/circle-buffer util/configuration util/convolve util/crc32 util/elf-read util/formatting util/gbk-table
		util/geometry util/gui util/hash util/image util/image/export util/image/font util/image/png-io util/md5 util/memory util/patch util/patch-fast
		util/patch-ips util/patch-ups util/ring-fifo util/sfo util/sha1 util/string util/table util/text-codec util/vector util/vfs
		util/vfs/vfs-mem util/vfs/vfs-fifo util/vfs/vfs-file util/vfs/vfs-dirent)
	if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${MGBA}/${name}.c)
		list(APPEND mgba_sources ${MGBA}/${name}.c)
	endif()
endforeach()
file(GLOB mgba_arm ${MGBA}/arm/*.c ${MGBA}/gba/*.c ${MGBA}/gba/cart/*.c ${MGBA}/gba/cheats/*.c ${MGBA}/gba/renderers/*.c ${MGBA}/gba/sio/gbp.c
	${MGBA}/sm83/*.c ${MGBA}/gb/*.c ${MGBA}/gb/mbc/*.c ${MGBA}/gb/renderers/*.c)
list(FILTER mgba_arm EXCLUDE REGEX "/(debugger|renderers/gl\\.c)")
set(projectName mGBA)
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mgba_version.c CONTENT "#include <mgba/core/version.h>
const char* const gitCommit = \"\";
const char* const gitCommitShort = \"\";
const char* const gitBranch = \"\";
const int gitRevision = 0;
const char* const binaryName = \"mgba\";
const char* const projectName = \"mGBA\";
const char* const projectVersion = \"libretro\";
")
add_library(mgba STATIC ${mgba_sources} ${mgba_arm} ${CMAKE_CURRENT_BINARY_DIR}/mgba_version.c)
target_include_directories(mgba PRIVATE ${MGBA} ${MGBA}/../include PUBLIC ${MGBA}/platform/libretro)
target_compile_definitions(mgba PRIVATE __LIBRETRO__ MINIMAL_CORE=2 M_CORE_GBA M_CORE_GB ENABLE_VFS ENABLE_VFS_FILE ENABLE_DIRECTORIES DISABLE_THREADING
	COLOR_16_BIT COLOR_5_6_5 HAVE_STRDUP HAVE_STRNDUP HAVE_LOCALE HAVE_LOCALTIME_R M_PI=3.14159265358979323846
	"$<$<BOOL:${XSDK}>:PATH_MAX=1024;HAVE_STRTOF_L;_GNU_SOURCE>")
set_target_properties(mgba PROPERTIES C_STANDARD 11)

foreach(core fceumm gambatte mgba)
	# Theirs to mind, not ours.
	target_compile_options(${core} PRIVATE -w -O2)
	add_library(player_${core} STATIC src/core.cpp src/request.cpp src/saves.cpp src/sound.cpp)
	target_include_directories(player_${core} PUBLIC src)
	target_link_libraries(player_${core} PUBLIC ${core} Threads::Threads)
	target_compile_options(player_${core} PRIVATE ${warnings})
endforeach()

if(NOT XSDK)
	enable_testing()
	foreach(core fceumm gambatte mgba)
		add_executable(test_${core} tests/test_player.cpp)
		target_link_libraries(test_${core} PRIVATE player_${core})
		target_compile_options(test_${core} PRIVATE ${warnings})
	endforeach()
	add_test(NAME nes COMMAND test_fceumm ${CMAKE_BINARY_DIR}/nes)
	add_test(NAME gameboy COMMAND test_gambatte ${CMAKE_BINARY_DIR}/gb)
	add_test(NAME gba COMMAND test_mgba ${CMAKE_BINARY_DIR}/gba)
	return()
endif()

set(IMGUI third_party/imgui-xenon)
add_library(imgui STATIC ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
	${IMGUI}/backends/imgui_impl_xsdk.cpp)
target_include_directories(imgui SYSTEM PUBLIC ${IMGUI})
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS)
file(GLOB assets assets/*.ttf)
set_source_files_properties(src/assets.S PROPERTIES OBJECT_DEPENDS "${assets}" COMPILE_OPTIONS "-Wa,-I,${CMAKE_CURRENT_SOURCE_DIR}")
# Shared by the players, whose shaders' header has one name.
add_library(player OBJECT src/menu.cpp src/assets.S)
target_link_libraries(player PUBLIC imgui)
xsdk_add_shaders(player src/frame.vert src/frame.frag)

function(add_player name core title_id title)
	add_executable(${name} src/main.cpp)
	target_link_libraries(${name} PRIVATE player player_${core} imgui)
	target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
	add_dependencies(${name} player)
	target_compile_options(${name} PRIVATE ${warnings})
	target_compile_definitions(${name} PRIVATE PLAYER_TWO_BUTTONS $<$<BOOL:${PLAYER_DEV}>:PLAYER_DEV>)
	xsdk_add_xex(${name} TITLE_ID ${title_id} NAME ${title} VERSION ${PROJECT_VERSION}.0)
endfunction()
add_player(nes fceumm 0x58334E45 "Xtreme360 NES")
add_player(gameboy gambatte 0x58334742 "Xtreme360 Game Boy")
add_player(gba mgba 0x58334741 "Xtreme360 GBA")
