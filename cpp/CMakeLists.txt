cmake_minimum_required(VERSION 3.25.0)

project(goldsrc_dsp VERSION 2026.12.27 LANGUAGES CXX)

# VSTGUI enables Objective-C++ down in its own subdirectory, which leaves the SDK targets next to it with .mm
# sources and no rule to compile them ("Missing variable is: CMAKE_OBJCXX_COMPILE_OBJECT") under every macOS
# generator but Xcode. Enabled here, at the top, all of them inherit it.
if(APPLE)
    enable_language(OBJCXX)
endif()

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
# and the bundle already carries the same version in moduleinfo.json and in the class factory. The same goes
# for macOS, where Info.plist is the version resource.
if(SMTG_WIN)
    list(APPEND hldsp_sources resource/info.rc)
endif()

smtg_add_vst3plugin(goldsrc_dsp ${hldsp_sources})

# Info.plist of the macOS bundle. The SDK's smtg_target_set_bundle fills these for the Xcode generator only,
# and build-mac.sh uses makefiles, so the properties CMake writes the file from are set here directly.
if(SMTG_MAC)
    set_target_properties(goldsrc_dsp PROPERTIES
        MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.chelovek-jpeg.goldsrc-dsp"
        MACOSX_BUNDLE_BUNDLE_NAME "GoldSrc DSP"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )
endif()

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
# before it resolves a name (vstgui/lib/platform/linux/cairofont.cpp), and its macOS backend registers the
# same Fonts folder of the bundle (vstgui/lib/platform/mac/cfontmac.mm), so the fonts travel in both.
if(SMTG_LINUX OR SMTG_MAC)
    smtg_target_add_plugin_resources(goldsrc_dsp
        OUTPUT_SUBDIRECTORY Fonts
        RESOURCES
            resource/Fonts/Inconsolata-Regular.otf
            resource/Fonts/Inconsolata-Bold.otf
            resource/Fonts/OFL.txt
    )
endif()

# ---------------------------------------------------------------------------
# The Audio Unit build, for Logic Pro and any other macOS Audio Unit host. Not one file in cpp/ is compiled
# into it: this is Steinberg's own VST3 -> AU wrapper (public.sdk/source/vst/auwrapper, described as
# "VST 3 -> AU Wrapper" and documented by the SDK's tutorials/audiounit-tutorial), and it is a *host* of the
# bundle the target above built. It reads plugin.vst3 out of its own Contents/Resources, calls bundleEntry
# and GetPluginFactory on it, and translates the AudioUnit calls into IAudioProcessor and IEditController
# ones - so the room, the parameters, the saved state and the VSTGUI editor are the same code, and the same
# resources, as the VST3. Nothing in this repository was written for it.
#
# The SDK spells the same target in cmake/modules/SMTG_AddVST3AuV2.cmake, but its whole body sits behind
# if(XCODE AND SMTG_ENABLE_AUV2_BUILDS) and build-mac.sh configures with makefiles, so it is written out
# here instead. The sources, the defines and the frameworks below are that helper's.
if(SMTG_MAC)
    # The wrapper derives from ausdk::MusicDeviceBase, and those base classes are Apple's, in a repository
    # that ships an Xcode project and no CMake file - its readme names adding these sources to your own
    # target the supported alternative. SMTG_CoreAudioSupport.cmake looks for it next to the VST3 SDK.
    set(AUNITSDK_DIR "${SDK_DIR}/../AudioUnitSDK" CACHE PATH "Path to Apple's AudioUnitSDK")
    if(NOT EXISTS "${AUNITSDK_DIR}/include/AudioUnitSDK/AUBase.h")
        message(FATAL_ERROR
            "The Audio Unit target needs Apple's AudioUnitSDK, which is not at ${AUNITSDK_DIR}. Clone it"
            " into the repository root next to vst3sdk with:\n"
            "  git clone --depth 1 https://github.com/apple/AudioUnitSDK.git AudioUnitSDK")
    endif()

    configure_file(resource/au-info.plist.in "${CMAKE_CURRENT_BINARY_DIR}/au/Info.plist" @ONLY)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/au/PkgInfo" CONTENT "BNDL????")

    add_library(goldsrc_dsp_au MODULE
        "${SDK_DIR}/public.sdk/source/vst/auwrapper/auwrapper.mm"
        "${SDK_DIR}/public.sdk/source/vst/auwrapper/aucocoaview.mm"
        "${SDK_DIR}/public.sdk/source/vst/auwrapper/NSDataIBStream.mm"
        "${AUNITSDK_DIR}/src/AudioUnitSDK/ComponentBase.cpp"
        "${AUNITSDK_DIR}/src/AudioUnitSDK/AUScopeElement.cpp"
        "${AUNITSDK_DIR}/src/AudioUnitSDK/AUInputElement.cpp"
        "${AUNITSDK_DIR}/src/AudioUnitSDK/AUOutputElement.cpp"
        "${AUNITSDK_DIR}/src/AudioUnitSDK/AUBase.cpp"
        "${AUNITSDK_DIR}/src/AudioUnitSDK/AUPlugInDispatch.cpp"
        "${AUNITSDK_DIR}/src/AudioUnitSDK/AUBuffer.cpp"
        "${AUNITSDK_DIR}/src/AudioUnitSDK/AUBufferAllocator.cpp"
        "${AUNITSDK_DIR}/src/AudioUnitSDK/MusicDeviceBase.cpp"
        "${AUNITSDK_DIR}/src/AudioUnitSDK/AUMIDIBase.cpp"
    )

    # A bundle whose folder is .component and whose binary is Contents/MacOS/goldsrc_dsp, the name
    # CFBundleExecutable in the plist above points at. The folder is named by BUNDLE_EXTENSION and not by
    # SUFFIX: asked the other way round, the link line came out as
    # "lib/Release/goldsrc_dsp.bundle/Contents/MacOS/goldsrc_dsp" - the extension was ignored and CMake used
    # its own default. PREFIX stays empty because a MODULE library would otherwise be
    # Contents/MacOS/libgoldsrc_dsp, which no host looks up.
    set_target_properties(goldsrc_dsp_au PROPERTIES
        OUTPUT_NAME goldsrc_dsp
        PREFIX ""
        BUNDLE_EXTENSION "component"
        BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/au/Info.plist"
        POSITION_INDEPENDENT_CODE ON
    )

    # C++23 is Apple's demand, not ours: AudioUnitSDK 1.4.0 lists the raise in its own changelog, "C++
    # language version to C++23 for std::expected", and AUUtility.h:785 names that type unconditionally -
    # Unexpected, and ExpectedPtr's base class - so every declaration built on them, down to AUBuffer.h,
    # fails without it. AUBase.cpp sorts with std::ranges and AUUtility.h declares a concept on top.
    # auwrapper.mm reaches the same header through MusicDeviceBase.h, so the Objective-C++ half needs the same
    # standard, and CMake only takes the ObjC++ standard from a variable this project never sets - hence the
    # explicit flag. AppleClang still spells C++23 by the name clang 15 gave it.
    target_compile_features(goldsrc_dsp_au PRIVATE cxx_std_23)
    target_compile_options(goldsrc_dsp_au PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-std=gnu++2b>)

    # SMTG_AUWRAPPER_USES_AUSDK switches the wrapper from the retired CoreAudio sample tree to Apple's
    # headers (auwrapper.h:21). CA_USE_AUDIO_PLUGIN_ONLY=0 is the helper's own value, with its note that 1
    # makes instruments fail validation; it puts the base class at MusicDeviceBase, so the two MIDI sources
    # above are compiled too even though this effect takes no MIDI.
    #
    # SMTG_AUCocoaUIBase_CLASS_NAME is the Objective-C class aucocoaview.mm implements and auwrapper.mm then
    # looks up by name with objc_getClass (auwrapper.mm:1959). The helper generates a random suffix so that
    # two wrapped plug-ins on one machine cannot collide; this one is fixed and distinct by its prefix.
    target_compile_definitions(goldsrc_dsp_au PRIVATE
        SMTG_AUWRAPPER_USES_AUSDK
        CA_USE_AUDIO_PLUGIN_ONLY=0
        SMTG_AUCocoaUIBase_CLASS_NAME=SMTG_AUCocoaUIBase_goldsrc_dsp
    )

    target_include_directories(goldsrc_dsp_au PRIVATE "${AUNITSDK_DIR}/include")

    # sdk_hosting is the library the wrapper was written against - Module, ProcessData, ParameterChanges,
    # and it brings base and pluginterfaces with it. Deliberately absent: macmain.cpp, which would put
    # bundleEntry in *this* binary, where that entry point belongs to plugin.vst3; and VSTGUI, because the
    # editor arrives with the bundle that gets loaded.
    target_link_libraries(goldsrc_dsp_au
        PRIVATE
            sdk_hosting
            "-framework AudioUnit"
            "-framework AudioToolbox"
            "-framework CoreAudio"
            "-framework CoreMIDI"
            "-framework CoreFoundation"
            "-framework Cocoa"
            "-framework Carbon"
    )

    add_dependencies(goldsrc_dsp_au goldsrc_dsp)

    # The VST3 bundle travels inside the component under the one name the wrapper resolves
    # (CFBundleCopyResourceURL for "plugin.vst3", auwrapper.mm:733). A copy and not the symlink the SDK build
    # leaves there: an archive of a symlink arrives as a broken bundle. PkgInfo is the Carbon-era half of the
    # same identification and CMake only writes it for application bundles.
    set(au_contents "$<TARGET_BUNDLE_CONTENT_DIR:goldsrc_dsp_au>")
    add_custom_command(TARGET goldsrc_dsp_au POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${au_contents}/Resources/plugin.vst3"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_BUNDLE_DIR:goldsrc_dsp>"
            "${au_contents}/Resources/plugin.vst3"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_BINARY_DIR}/au/PkgInfo"
            "${au_contents}/PkgInfo"
    )

    # The validator the SDK runs at the end of the VST3 build inspects a VST3, and Logic validates an AU with
    # auvaltool of its own; ci/mac-checks.sh is where auval is called for this component.
endif()

# The CLAP side only knows how to embed into Win32 and X11 windows and how to find its skin on those two
# systems (cpp/clap/clapgui.cpp, cpp/clap/entry.cpp), so macOS gets no CLAP build.
if(SMTG_MAC)
    return()
endif()

# ---------------------------------------------------------------------------
# The CLAP build of the same plug-in: one file with a resource folder beside it, over the identical DSP,
# processor, controller and skin. Everything CLAP needs lives in cpp/clap, and no file in cpp/plugin or
# cpp/dsp differs between the two targets - plugin/entry.cpp is compiled here too, though a CLAP host never
# asks for the factory it defines. The SDK's own module initializer asks for it: vstguieditor.cpp:48, inside
# its Linux branch, takes GetPluginFactory() to reach IPluginFactoryInternal::addHostContextCallback, and
# only the macro in pluginfactory_constexpr.h:194 defines that name. Windows never compiles that call, which
# is why this file linked without entry.cpp there, and on Linux the .clap carried an unresolved symbol.
add_library(goldsrc_dsp_clap SHARED
    clap/clapgui.cpp
    clap/claploop.cpp
    clap/clapproduct.cpp
    clap/entry.cpp
    plugin/entry.cpp
    dsp/alpha_room.cpp
    dsp/alpha_stages.cpp
    dsp/delay_line.cpp
    dsp/resampler.cpp
    dsp/room_amod.cpp
    dsp/room_delay.cpp
    dsp/room_dsp.cpp
    dsp/room_reverb.cpp
    params.cpp
    plugin/hldspcontroller.cpp
    plugin/hldspprocessor.cpp
    plugin/statestream.cpp
    preset_state.cpp
    # The SDK's IBStream over a buffer, which the CLAP state extension needs and no SDK library contains:
    # it is listed only by the validator target, so the VST3 build never sees it (it gets the host's stream).
    ${SDK_DIR}/public.sdk/source/common/memorystream.cpp
)

# A plain shared library, not a bundle: CLAP is one file ending in .clap, and a host reads its descriptor
# through the clap_entry symbol rather than through moduleinfo.json, so there is no version resource and
# no Contents tree to make.
set_target_properties(goldsrc_dsp_clap PROPERTIES
    OUTPUT_NAME goldsrc_dsp
    PREFIX ""
    SUFFIX ".clap"
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(goldsrc_dsp_clap PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../clap")

# Same order as the VST3 target, for the same reason spelled out above it.
target_link_libraries(goldsrc_dsp_clap
    PRIVATE
        vstgui_support
        sdk
)

# The module entry of the SDK: dllmain.cpp on Windows, linuxmain.cpp on Linux. It is what defines the
# module handle that Steinberg::getPlatformModuleHandle() reads, and vstguieditor.cpp hands exactly that to
# VSTGUI::init from its own module initializer - a file this target pulls in through the controller's
# editor. smtg_add_vst3plugin adds it to the VST3 target by itself; a plain shared library has to ask.
smtg_target_add_library_main(goldsrc_dsp_clap)

# The skin and the pictures are loaded at run time, and a single-file plug-in has no Contents/Resources to
# be handed, so they are staged next to the .clap under the folder name the CLAP entry points the host
# gives it, and the entry passes that directory to VSTGUI's platform factory. Both platforms with an editor
# need it: the Windows one and the Linux one, whose run loop is in cpp/clap/claploop.cpp.
set(clap_resources "$<TARGET_FILE_DIR:goldsrc_dsp_clap>/goldsrc_dsp.clap.resources")
add_custom_command(TARGET goldsrc_dsp_clap POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${clap_resources}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/resource/hldsp.uidesc" "${clap_resources}"
)
# The same 29 pictures the bundle carries, under the names the uidesc's <bitmaps> table binds.
set(clap_pictures "")
foreach(index RANGE 0 28)
    if(index LESS 10)
        list(APPEND clap_pictures "0${index}")
    else()
        list(APPEND clap_pictures "${index}")
    endif()
endforeach()
foreach(picture IN LISTS clap_pictures)
    add_custom_command(TARGET goldsrc_dsp_clap POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/../assets/${picture}.png" "${clap_resources}"
    )
endforeach()

# On Linux the same directory is also where the fonts are looked for: cairofont.cpp:90 hands
# "<resource path>Fonts/" to fontconfig, which is why the bundle gets them under Contents/Resources/Fonts
# above. The CLAP build has no Contents, so the folder is staged beside its pictures.
if(SMTG_LINUX)
    add_custom_command(TARGET goldsrc_dsp_clap POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${clap_resources}/Fonts"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/resource/Fonts/Inconsolata-Regular.otf"
            "${clap_resources}/Fonts"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/resource/Fonts/Inconsolata-Bold.otf"
            "${clap_resources}/Fonts"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/resource/Fonts/OFL.txt" "${clap_resources}/Fonts"
    )
endif()
