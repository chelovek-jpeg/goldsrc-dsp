cmake_minimum_required(VERSION 3.25.0)

project(goldsrc_dsp VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The editor is VSTGUI-based, so the SDK must build the vstgui targets too.
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VSTGUI_SUPPORT ON CACHE BOOL "" FORCE)

# Link the MSVC C/C++ runtime statically (/MT), so the built plug-in does not depend on
# MSVCP140.dll / VCRUNTIME140*.dll and users do not need the VC++ Redistributable.
set(SMTG_USE_STATIC_CRT ON CACHE BOOL "" FORCE)

set(SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../vst3sdk")
list(APPEND CMAKE_MODULE_PATH "${SDK_DIR}/cmake/modules")
include(SMTG_VST3_SDK)

add_subdirectory("${SDK_DIR}" "${CMAKE_BINARY_DIR}/vst3sdk")
smtg_enable_vst3_sdk()

set(hldsp_sources
    dsp/alpha_room.cpp
    dsp/alpha_stages.cpp
    dsp/delay_line.cpp
    dsp/resampler.cpp
    dsp/room_amod.cpp
    dsp/room_delay.cpp
    dsp/room_dsp.cpp
    dsp/room_reverb.cpp
    params.cpp
    plugin/entry.cpp
    plugin/hldspcontroller.cpp
    plugin/hldspprocessor.cpp
    plugin/statestream.cpp
    preset_state.cpp
)

# The version resource is a Windows .rc: a Linux shared object has no resource directory to hold it,
# and the bundle already carries the same version in moduleinfo.json and in the class factory.
if(NOT SMTG_LINUX)
    list(APPEND hldsp_sources resource/info.rc)
endif()

smtg_add_vst3plugin(goldsrc_dsp ${hldsp_sources})

# Order matters here on Linux, where both are static archives that the linker walks once, left to
# right: vstgui_support holds vstguieditor.cpp, which asks for IPluginFactoryInternal::iid
# (vstguieditor.cpp:53), and that definition is in sdk's pluginfactory.cpp (pluginfactory.cpp:30).
# With sdk first, the archive is already behind the linker when the demand appears, and the bundle
# links with the symbol missing - it only surfaces when a host loads the module.
target_link_libraries(goldsrc_dsp
    PRIVATE
        vstgui_support
        sdk
)

# VST3Editor loads the "view" template from Contents/Resources at run time, and the picture names in its
# <bitmaps> table resolve next to it, so the preset pictures have to be copied in there too. They land under
# their own file names: "../assets/NN.png" becomes Contents/Resources/NN.png.
smtg_target_add_plugin_resources(goldsrc_dsp
    RESOURCES
        resource/hldsp.uidesc
        ../assets/00.png
        ../assets/01.png
        ../assets/02.png
        ../assets/03.png
        ../assets/04.png
        ../assets/05.png
        ../assets/06.png
        ../assets/07.png
        ../assets/08.png
        ../assets/09.png
        ../assets/10.png
        ../assets/11.png
        ../assets/12.png
        ../assets/13.png
        ../assets/14.png
        ../assets/15.png
        ../assets/16.png
        ../assets/17.png
        ../assets/18.png
        ../assets/19.png
        ../assets/20.png
        ../assets/21.png
        ../assets/22.png
        ../assets/23.png
        ../assets/24.png
        ../assets/25.png
        ../assets/26.png
        ../assets/27.png
        ../assets/28.png
)

# Consolas ships with Windows and cannot be redistributed here, so the skin names Inconsolata as the
# alternative family (hldsp.uidesc). VSTGUI's Linux backend hands exactly this directory to fontconfig
# before it resolves a name (vstgui/lib/platform/linux/cairofont.cpp), and it reads it only on Linux,
# so the fonts travel in the Linux bundle alone.
if(SMTG_LINUX)
    smtg_target_add_plugin_resources(goldsrc_dsp
        OUTPUT_SUBDIRECTORY Fonts
        RESOURCES
            resource/Fonts/Inconsolata-Regular.otf
            resource/Fonts/Inconsolata-Bold.otf
            resource/Fonts/OFL.txt
    )
endif()
