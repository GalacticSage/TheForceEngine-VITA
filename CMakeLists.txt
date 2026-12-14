cmake_minimum_required(VERSION 3.12 FATAL_ERROR)

option(TFE_VITA "Build for the PSVita" OFF)

if(TFE_VITA AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
	if(NOT DEFINED ENV{VITASDK})
		message(FATAL_ERROR "Set VITASDK")
	endif()
	set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE FILEPATH "VitaSDK toolchain")
endif()

include(CheckCXXCompilerFlag)

set(CMAKE_DISABLE_SOURCE_CHANGES ON)
set(CMAKE_DISABLE_IN_SOURCE_BUILD ON)

# force Release by default.
if(NOT DEFINED CMAKE_BUILD_TYPE)
       set(CMAKE_BUILD_TYPE "Release" CACHE STRING "" FORCE)
endif()

project(TheForceEngine
	HOMEPAGE_URL "https://theforceengine.github.io"
	DESCRIPTION "Modern 'Jedi Engine' replacement supporting Dark Forces, mods, and in the future Outlaws."
	LANGUAGES C CXX ASM
	)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

## gcc-12+ and clang-15+ have a feature to automatically zero all variables/members/...
## this mimics what modern MSVC does.  Enable it for release builds (i.e.
## when not debugging to not hide any real bugs).
if(CMAKE_BUILD_TYPE STREQUAL "Release")
	check_cxx_compiler_flag("-ftrivial-auto-var-init=zero" COMPILER_ENABLE_AUTOZERO)
endif()

# disable Clangs excessive warnings about unhandled switch values
if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-switch")
endif()

if (UNIX AND NOT APPLE)
	set(LINUX ON)
endif()

if(WIN32)
	# windows: drop everything into one folder
        set(CMAKE_INSTALL_BINDIR ".")
        set(CMAKE_INSTALL_LIBDIR ".")
        set(CMAKE_INSTALL_DATADIR ".")
else()
	set(TFE_ICONDIR "share/icons/hicolor")
	# tweak DATADIR to end up with ./share/TheForceEngine/
        set(CMAKE_INSTALL_DATADIR "share/${PROJECT_NAME}"
                CACHE PATH "Read-only architecture-independent data"
        )
endif()
include(GNUInstallDirs)

## Options
option(ENABLE_TFE "Enable building “The Force Engine”" ON)

if(TFE_VITA)
	set(ENABLE_SYSMIDI OFF)
else()
	option(ENABLE_SYSMIDI "Enable System-MIDI Output if RTMidi is available" ON)
endif()

option(ENABLE_EDITOR "Enable TFE Editor" OFF)
option(ENABLE_OGV_CUTSCENES "Enable OGV (Ogg Theora) video cutscene support" OFF)
option(ENABLE_ADJUSTABLEHUD_MOD "Install the build‑in 'AdjustableHud mod' with TFE" ON)

if(ENABLE_TFE)
	add_executable(tfe)

	if(APPLE)
		# cant have executable have the same name as the cmake working dir
		set_target_properties(tfe PROPERTIES OUTPUT_NAME "theforceengine_osx")
	else()
		set_target_properties(tfe PROPERTIES OUTPUT_NAME "theforceengine")
	endif()

	if(TFE_VITA)
		find_package(SDL2 REQUIRED)
		find_package(SDL2_image CONFIG REQUIRED)

		target_include_directories(tfe PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

		target_link_libraries(tfe PRIVATE SDL2::SDL2 SDL2_image::SDL2_image-static "-Wl,--whole-archive" pthread SceShaccCgExt "-Wl,--no-whole-archive" taihen_stub vitaGL vitashark mathneon SceShaccCg_stub SceKernelDmacMgr_stub SceIme_stub SceGxm_stub SceDisplay_stub SceCtrl_stub SceAppMgr_stub SceAppUtil_stub SceAudio_stub SceAudioIn_stub SceSysmodule_stub SceIofilemgr_stub SceCommonDialog_stub SceTouch_stub SceHid_stub SceMotion_stub ScePower_stub SceProcessmgr_stub jpeg png webp webpdemux z m)
	elseif(UNIX)
		set(THREADS_PREFER_PTHREAD_FLAG ON)
		find_package(Threads REQUIRED)
		find_package(PkgConfig REQUIRED)
		pkg_check_modules(SDL2 REQUIRED sdl2)
		pkg_check_modules(SDL2_IMAGE REQUIRED SDL2_image)

		target_include_directories(tfe PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

		target_include_directories(tfe PRIVATE ${SDL2_INCLUDE_DIRS})
		target_include_directories(tfe PRIVATE ${SDL2_IMAGE_INCLUDE_DIRS})
		target_link_libraries(tfe PRIVATE ${SDL2_LIBRARIES}
					${SDL2_IMAGE_LIBRARIES}
					${CMAKE_DL_LIBS}
					Threads::Threads
		)
		
		target_link_directories(tfe PRIVATE ${SDL2_LIBRARY_DIRS} ${SDL2_IMAGE_LIBRARY_DIRS})		

		# set up build directory to be able to run TFE immediately: symlink
		# the necessary support file directories into the build env.
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/Captions)
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/Documentation)
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/ExternalData)
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/Fonts)
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/Mods)
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/Shaders)
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/SoundFonts)
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/UI_Images)
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/UI_Text)
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/EditorDef)
		execute_process(COMMAND ln -sf ${CMAKE_SOURCE_DIR}/TheForceEngine/Tests)
		include(CreateGitVersionH.cmake)
		create_git_version_h()
	endif()

	if(COMPILER_ENABLE_AUTOZERO)
		message(STATUS "enabled -ftrivial-auto-var-init=zero")
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -ftrivial-auto-var-init=zero")
	endif()

	if(ENABLE_SYSMIDI)
		pkg_check_modules(RTMIDI rtmidi>=5.0.0)
		if(RTMIDI_FOUND)
			add_definitions("-DBUILD_SYSMIDI")
			target_link_libraries(tfe PRIVATE ${RTMIDI_LIBRARIES})
		else()
			set(ENABLE_SYSMIDI 0)
			message(STATUS "System MIDI Disabled")
		endif()
	endif()
	if(ENABLE_EDITOR)
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DBUILD_EDITOR")
	endif()
	if(ENABLE_OGV_CUTSCENES)
		if(UNIX)
			pkg_check_modules(THEORA REQUIRED theoradec)
			pkg_check_modules(OGG REQUIRED ogg)
			pkg_check_modules(VORBIS REQUIRED vorbis vorbisfile)
			target_include_directories(tfe PRIVATE ${THEORA_INCLUDE_DIRS} ${OGG_INCLUDE_DIRS} ${VORBIS_INCLUDE_DIRS})
			target_link_libraries(tfe PRIVATE ${THEORA_LIBRARIES} ${OGG_LIBRARIES} ${VORBIS_LIBRARIES})
			target_link_directories(tfe PRIVATE ${THEORA_LIBRARY_DIRS} ${OGG_LIBRARY_DIRS} ${VORBIS_LIBRARY_DIRS})
		endif()
		add_definitions("-DENABLE_OGV_CUTSCENES")
	endif()
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DBUILD_FORCE_SCRIPT")


	target_include_directories(tfe PRIVATE "TheForceEngine/TFE_ForceScript/Angelscript/angelscript/include")
	target_include_directories(tfe PRIVATE "TheForceEngine/TFE_ForceScript/Angelscript/add_on")
	target_include_directories(tfe PRIVATE TheForceEngine)
if(TFE_VITA)
	add_compile_definitions(TFE_VITA=1)
	# Vita port version: shown on the main menu under the TFE version, and the VPK app version (XX.YY).
	set(TFE_VITA_PORT_LABEL "Playtest 2")
	set(TFE_VITA_PORT_VERSION "00.02")
	target_compile_definitions(tfe PRIVATE
		TFE_VITA_PORT_LABEL="${TFE_VITA_PORT_LABEL}"
		TFE_VITA_PORT_VERSION="${TFE_VITA_PORT_VERSION}")
	# The VitaSDK toolchain only sets -mfpu=neon; tune code generation for the Vita's Cortex-A9.
	target_compile_options(tfe PRIVATE -mcpu=cortex-a9 -mtune=cortex-a9)
	# vita-elf-create appends ~4.5 KB of import/export data right after the code segment and fails
	# ("segment 1 overlaps") when the data segment happens to start closer; reserve a fixed gap.
	target_link_options(tfe PRIVATE "-Wl,-T,${CMAKE_CURRENT_SOURCE_DIR}/vita_gap.ld")
endif()	
	add_subdirectory(TheForceEngine/)
if(TFE_VITA)
	target_compile_definitions(tfe PRIVATE TFE_VITA=1 AS_PSVITA=1 AS_ARM=1)
	include("${VITASDK}/share/vita.cmake")
	set_target_properties(tfe PROPERTIES OUTPUT_NAME "tfe")
	vita_create_self(eboot.bin tfe)
	# Game data: by default the VPK contains no game files; players copy the files of their own copy of
	# Dark Forces to ux0:/data/TheForceEngine/Game/. TFE_VITA_BUNDLE_GAME_DATA=ON packs the files from
	# TFE_VITA_GAME_DATA_DIR into the VPK - for private test builds only, never distribute those.
	option(TFE_VITA_BUNDLE_GAME_DATA "Pack the Dark Forces game data into the VPK (private builds only)" OFF)
	set(TFE_VITA_GAME_DATA_DIR "" CACHE PATH "Dark Forces game data dir (with TFE_VITA_BUNDLE_GAME_DATA)")
	if(TFE_VITA_BUNDLE_GAME_DATA)
		# Everything Dark Forces needs from the original game folder (the "Game" folder of the
		# Steam/GOG release): the GOBs, LOCAL.MSG and the LFD/ folder (menus, briefings, cutscenes).
		set(_required_game_files DARK.GOB SOUNDS.GOB SPRITES.GOB TEXTURES.GOB LOCAL.MSG
			LFD/AGENTMNU.LFD LFD/MENU.LFD LFD/DFBRIEF.LFD LFD/JEDISFX.LFD LFD/FTEXTCRA.LFD)
		foreach(_file IN LISTS _required_game_files)
			if(NOT EXISTS "${TFE_VITA_GAME_DATA_DIR}/${_file}")
				message(FATAL_ERROR "TFE_VITA_GAME_DATA_DIR (${TFE_VITA_GAME_DATA_DIR}) is missing ${_file}. "
					"Copy the GOB files, LOCAL.MSG and the LFD folder from the Dark Forces 'Game' folder.")
			endif()
		endforeach()

	endif()

	set(_vpk_args)
	set(_vpk_inputs)
	set(_tfe_assets "${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine")

	foreach(_dir Captions ExternalData UI_Text UI_Images Shaders SoundFonts Fonts Mods)
		file(GLOB_RECURSE _files CONFIGURE_DEPENDS LIST_DIRECTORIES FALSE RELATIVE "${_tfe_assets}" "${_tfe_assets}/${_dir}/*")
		foreach(_file IN LISTS _files)
			list(APPEND _vpk_args -a "${_tfe_assets}/${_file}=${_file}")
			list(APPEND _vpk_inputs "${_tfe_assets}/${_file}")
		endforeach()
	endforeach()

	if(TFE_VITA_BUNDLE_GAME_DATA)
		file(GLOB_RECURSE _game_files CONFIGURE_DEPENDS LIST_DIRECTORIES FALSE RELATIVE "${TFE_VITA_GAME_DATA_DIR}"
			"${TFE_VITA_GAME_DATA_DIR}/*.GOB"
			"${TFE_VITA_GAME_DATA_DIR}/*.gob"
			"${TFE_VITA_GAME_DATA_DIR}/*.LFD"
			"${TFE_VITA_GAME_DATA_DIR}/*.lfd"
			"${TFE_VITA_GAME_DATA_DIR}/*.MSG"
			"${TFE_VITA_GAME_DATA_DIR}/*.msg")
		foreach(_file IN LISTS _game_files)
			list(APPEND _vpk_args -a "${TFE_VITA_GAME_DATA_DIR}/${_file}=${_file}")
			list(APPEND _vpk_inputs "${TFE_VITA_GAME_DATA_DIR}/${_file}")
		endforeach()
		message(WARNING "TFE_VITA_BUNDLE_GAME_DATA is ON: the VPK contains copyrighted game files, do not share it.")
	endif()

	file(GLOB_RECURSE _livearea_files CONFIGURE_DEPENDS LIST_DIRECTORIES FALSE
		RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/sce_sys"
		"${CMAKE_CURRENT_SOURCE_DIR}/sce_sys/*")
	foreach(_file IN LISTS _livearea_files)
		list(APPEND _vpk_args -a "${CMAKE_CURRENT_SOURCE_DIR}/sce_sys/${_file}=sce_sys/${_file}")
		list(APPEND _vpk_inputs "${CMAKE_CURRENT_SOURCE_DIR}/sce_sys/${_file}")
	endforeach()

	add_custom_command(
		OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/tfe.vpk"
		COMMAND "${VITASDK}/bin/vita-mksfoex"
		-s TITLE_ID=TFEVITA01 -s APP_VER=${TFE_VITA_PORT_VERSION}
		-d ATTRIBUTE2=12 # Extended memory mode, needed for the heap size set in main.cpp.
		"The Force Engine" "${CMAKE_CURRENT_BINARY_DIR}/tfe_param.sfo"
		COMMAND "${VITASDK}/bin/vita-pack-vpk"
		-s "${CMAKE_CURRENT_BINARY_DIR}/tfe_param.sfo"
		-b "${CMAKE_CURRENT_BINARY_DIR}/eboot.bin"
		${_vpk_args} "${CMAKE_CURRENT_BINARY_DIR}/tfe.vpk"
		DEPENDS eboot.bin-self "${CMAKE_CURRENT_BINARY_DIR}/eboot.bin" ${_vpk_inputs}
		COMMAND_EXPAND_LISTS VERBATIM
	)
	add_custom_target(tfe_vpk DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/tfe.vpk")

	# Catch shader identifiers that break the vitaGL GLSL -> Cg translation (only visible on device otherwise).
	find_package(Python3 COMPONENTS Interpreter)
	if(Python3_Interpreter_FOUND)
		file(GLOB _vita_shader_files CONFIGURE_DEPENDS
			"${_tfe_assets}/Shaders/*_vita.*" "${_tfe_assets}/Shaders/vita_common.h"
			"${_tfe_assets}/Shaders/curve.h" "${_tfe_assets}/Shaders/line2d.*" "${_tfe_assets}/Shaders/quad2d.*"
			"${_tfe_assets}/Shaders/blit.*" "${_tfe_assets}/Shaders/overlay.*" "${_tfe_assets}/Shaders/gpu_render_quad.vert")
		add_custom_target(check_vita_shaders
			COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_vita_shaders.py" ${_vita_shader_files}
			COMMENT "Checking Vita shaders for reserved identifiers"
			VERBATIM)
		add_dependencies(tfe_vpk check_vita_shaders)
	endif()

endif()
if(TFE_VITA)
        set_source_files_properties(
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/TFE_Ui/imGUI/imgui.cpp"
                PROPERTIES COMPILE_DEFINITIONS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS
        )
endif()
endif()

### installation ###

if(ENABLE_TFE)
	# Main binary
	install(TARGETS tfe
		RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
		BUNDLE  DESTINATION "${CMAKE_INSTALL_BINDIR}"
	)

	# Support data
	install(DIRECTORY
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/Captions"
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/Documentation"
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/ExternalData"
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/UI_Text"
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/UI_Images"
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/EditorDef"
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/Shaders"
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/SoundFonts"
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/Fonts"
		"${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/Tests"
		DESTINATION "${CMAKE_INSTALL_DATADIR}"
		    FILE_PERMISSIONS
		      OWNER_READ OWNER_WRITE
		      GROUP_READ
		      WORLD_READ
		    DIRECTORY_PERMISSIONS
		      OWNER_READ OWNER_EXECUTE OWNER_WRITE
		      GROUP_READ GROUP_EXECUTE GROUP_WRITE
		      WORLD_READ WORLD_EXECUTE
	)
	# Always install the “Mods” directory but not always the “AdjustableHud” mod
	install(DIRECTORY
		DESTINATION "${CMAKE_INSTALL_DATADIR}/TheForceEngine/Mods"
		DIRECTORY_PERMISSIONS
			OWNER_READ OWNER_EXECUTE OWNER_WRITE
			GROUP_READ GROUP_EXECUTE GROUP_WRITE
			WORLD_READ WORLD_EXECUTE
	)

	# Linux .desktop files
	if(LINUX)
		install(
			FILES "${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/io.github.theforceengine.tfe.desktop" DESTINATION "share/applications"
		)
		install(
			FILES "${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/TheForceEngine.svg" DESTINATION "${TFE_ICONDIR}/scalable/apps"
   			RENAME "io.github.theforceengine.tfe.svg"
		)
		install(
			FILES "${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/io.github.theforceengine.tfe.metainfo.xml"
			DESTINATION "share/metainfo"
		)
	endif()
endif()

if(ENABLE_ADJUSTABLEHUD_MOD)
	add_subdirectory(TheForceEngine/Mods/TFE/AdjustableHud)

	if(LINUX)
		install(
			FILES "${CMAKE_CURRENT_SOURCE_DIR}/TheForceEngine/io.github.theforceengine.tfe.Mod.AdjustableHud.metainfo.xml"
			DESTINATION "share/metainfo"
		)
	endif()
endif()
