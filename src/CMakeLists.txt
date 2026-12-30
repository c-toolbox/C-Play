#
# Copyright: 2021-2026 Erik Sunden <eriksunden85@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
#

set(TARGET_NAME C-Play)
set(CPLAY_VERSION_MAJOR 2)
set(CPLAY_VERSION_MINOR 5)
set(CPLAY_VERSION_PATCH 0)
set(CPLAY_VERSION_PR_NAME "Beta")
set(CPLAY_VERSION_PR_VERS 28)

qt_add_executable(${TARGET_NAME})
set_compile_options(${TARGET_NAME})

if (MSVC)
    add_compile_options("$<$<C_COMPILER_ID:MSVC>:/utf-8>")
    add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
endif()

set(SOURCE_FILES
    application.cpp
    application.h
    qmlsingletons.h
    configmodel.cpp
    configmodel.h
    cplayfiledialog.cpp
    cplayfiledialog.h
    haction.cpp
    haction.h
    httpserverthread.cpp
    httpserverthread.h
    httpclientmodel.cpp
    httpclientmodel.h
    tcp/tcpcontrolclient.cpp
    tcp/tcpcontrolclient.h
    tcp/tcpcontrolcommandadapter.cpp
    tcp/tcpcontrolcommandadapter.h
    tcp/tcpcontrolserver.cpp
    tcp/tcpcontrolserver.h
    tcp/tcpcontrolmanager.cpp
    tcp/tcpcontrolmanager.h
    tcp/tcpcontrolrestapi.cpp
    tcp/tcpcontrolrestapi.h
    controleventfeed.cpp
    controleventfeed.h
    animation/easing.cpp
    animation/easing.h
    animation/layeranimstate.h
    animation/layereffects.cpp
    animation/layereffects.h
    animation/effectpaste.h
    animation/maskglsl.h
    animation/particlecompositor.cpp
    animation/particlecompositor.h
    animation/posteffects.h
    audio/audiomappingmodel.cpp
    audio/audiomappingmodel.h
    audio/audiomixer.cpp
    audio/audiomixer.h
    audio/jackaudioinput.cpp
    audio/jackaudioinput.h
    audio/jackroutemirror.cpp
    audio/jackroutemirror.h
    audio/outputstream.cpp
    audio/outputstream.h
    audio/portaudiolock.h
    audio/sharedaudiooutput.cpp
    audio/sharedaudiooutput.h
    audio/soundanalyser.cpp
    audio/soundanalyser.h
    audio/soundfeatures.cpp
    audio/soundfeatures.h
    audio/speakersettings.h
    audio/speakertest.cpp
    audio/speakertest.h
    wwsclientmodel.cpp
    wwsclientmodel.h
    layers/audiolayer.cpp
    layers/audiolayer.h
    layers/baselayer.cpp
    layers/baselayer.h
    layers/domepointerlayer.cpp
    layers/domepointerlayer.h
    layers/layergraveyard.cpp
    layers/layergraveyard.h
    layers/controllayer.cpp
    layers/controllayer.h
    layers/restlayer.cpp
    layers/restlayer.h
    layers/tcplayer.cpp
    layers/tcplayer.h
    layers/imagelayer.cpp
    layers/imagelayer.h
    layers/mpvlayer.cpp
    layers/mpvlayer.h
    layers/mpvoptionsmodel.cpp
    layers/mpvoptionsmodel.h
    layers/streamlayer.cpp
    layers/streamlayer.h
    layers/youtubelayer.cpp
    layers/youtubelayer.h
    layers/streammodel.cpp
    layers/streammodel.h
    layers/textlayer.cpp
    layers/textlayer.h
    layers/shaderlayer.cpp
    layers/shaderlayer.h
    layers/texturelayer.cpp
    layers/texturelayer.h
    layers/videolayer.cpp
    layers/videolayer.h
    layers/multivideolayer.cpp
    layers/multivideolayer.h
    layerqtitem.cpp
    layerqtitem.h
    layerarranger.cpp
    layerarranger.h
    utils/layerarrangement.cpp
    utils/layerarrangement.h
    shaderlibrarymodel.cpp
    shaderlibrarymodel.h
    shaderpreview.cpp
    shaderpreview.h
    layersmodel.cpp
    layersmodel.h
    layersrenderer.cpp
    layersrenderer.h
    layersrendererqtitem.cpp
    layersrendererqtitem.h
    main.cpp    
    mpvobject.cpp
    mpvobject.h
    ndi/ndisender.cpp
    ndi/ndisender.h
    ndi/ndisendermodel.cpp
    ndi/ndisendermodel.h
    qthelper.h
    playercontroller.cpp
    playercontroller.h
    playlist/playlistitem.cpp
    playlist/playlistitem.h
    playlist/playlistmodel.cpp
    playlist/playlistmodel.h
    renderthread.cpp
    renderthread.h
    screensmodel.cpp
    screensmodel.h
    presentationtimelinemodel.cpp
    presentationtimelinemodel.h
    utils/showrehearsal.cpp
    utils/showrehearsal.h
    slidesmodel.cpp
    slidesmodel.h
    slidesqtitem.cpp
    slidesqtitem.h
    telemetry/nodetelemetry.cpp
    telemetry/nodetelemetry.h
    telemetry/nodeloaderverifier.cpp
    telemetry/nodeloaderverifier.h
    telemetry/nodeshutdowncoordinator.cpp
    telemetry/nodeshutdowncoordinator.h
    telemetry/preshowcheck.cpp
    telemetry/preshowcheck.h
    telemetry/displaysync.cpp
    telemetry/displaysync.h
    track.cpp
    track.h
    tracksmodel.cpp
    tracksmodel.h
    worker.cpp
    worker.h
    utils/autosave.cpp
    utils/autosave.h
    utils/documenttypes.h
    utils/effecttexture.cpp
    utils/effecttexture.h
    utils/glstateguard.h
    utils/glyphfont.cpp
    utils/glyphfont.h
    utils/isfshader.cpp
    utils/isfshader.h
    utils/controlnumbers.h
    utils/listtext.h
    utils/documentvalidation.h
    utils/jsonfile.h
    utils/rowmove.h
    utils/stereotag.h
    utils/domegrid.cpp
    utils/domepointer.cpp
    utils/domepointer.h
    utils/domegrid.h
    utils/synctestpattern.cpp
    utils/catchup.h
    utils/mainvideomix.h
    utils/noderejoin.h
    utils/syncframe.h
    utils/syncversion.h
    utils/sharedvalue.h
    utils/syncrequest.h
    utils/synctestpattern.h
    utils/dividetexturehandler.cpp
    utils/dividetexturehandler.h
    utils/diskload.cpp
    utils/diskload.h
    utils/gpuload.cpp
    utils/gpuload.h
    utils/framesynccontroller.cpp
    utils/framesynccontroller.h
    utils/planegrid.cpp
    utils/circularplane.h
    utils/planegrid.h
    utils/seekpreview.cpp
    utils/seekpreview.h
    utils/seekpreviewimageprovider.cpp
    utils/seekpreviewimageprovider.h
    utils/mpvglsync.cpp
    utils/mpvglsync.h
    utils/qrcodereader.cpp
    utils/qrcodereader.h
    utils/qrcommandprocessor.cpp
    utils/qrcommandprocessor.h
    utils/qroperationconfig.cpp
    utils/qroperationconfig.h
    utils/qroperationhandler.cpp
    utils/qroperationhandler.h
    utils/texturesubdivision.cpp
    utils/texturesubdivision.h
    utils/spheregrid.cpp
    utils/spheregrid.h
    utils/fisheyecrop.cpp
    utils/fisheyecrop.h
    utils/imagesequenceutils.cpp
    utils/imagesequenceutils.h
    utils/backgroundtasks.cpp
    utils/backgroundtasks.h
    utils/crashhandler.cpp
    utils/crashhandler.h
    utils/engineloop.cpp
    utils/engineloop.h
    utils/driverthread.cpp
    utils/driverthread.h
    utils/gpuplayerslots.cpp
    utils/gpuplayerslots.h
    utils/pixelbuffercopy.cpp
    utils/pixelbuffercopy.h
    utils/separatecopy.h
    utils/mainvideoclock.cpp
    utils/mainvideoclock.h
    utils/guardedthread.h
    utils/logfilewriter.cpp
    utils/logfilewriter.h
    utils/mediasizeprobe.cpp
    utils/mediasizeprobe.h
    utils/multivideoconfig.cpp
    utils/multivideoconfig.h
    utils/multivideocomposer.cpp
    utils/multivideocomposer.h
    utils/nodeidentityconfig.cpp
    utils/nodeidentityconfig.h
    utils/nodemediafolder.cpp
    utils/nodemediafiles.cpp
    utils/nodemediafolder.h
    utils/pathutils.cpp
    utils/pathutils.h
    utils/showpackage.cpp
    utils/showpackage.h
    showpackager.cpp
    showpackager.h
    utils/textencoding.cpp
    utils/textencoding.h
    utils/utf8path.h
    utils/streampathsconfig.cpp
    utils/streampathsconfig.h
    utils/streampathresolver.cpp
    utils/streampathresolver.h
    utils/streampageresolver.cpp
    utils/streampageresolver.h
    utils/ytdlpresolver.cpp
    utils/ytdlpresolver.h
    utils/ytdlpmetadata.cpp
    utils/ytdlpmetadata.h
    utils/multivideohandler.cpp
    utils/multivideohandler.h
)

if(BUILD_CPLAY_WITH_WUFFS)
    list(APPEND SOURCE_FILES
        utils/wuffsimage.cpp
        utils/wuffsimage.h
    )
endif()

if(BUILD_CPLAY_WITH_NDI)
    list(APPEND SOURCE_FILES ndi/ndigpuconversion.cpp ndi/ndigpuconversion.h)
    list(APPEND SOURCE_FILES ndi/ndilayer.cpp)
    list(APPEND SOURCE_FILES ndi/ndilayer.h)
    list(APPEND SOURCE_FILES ndi/ndimodel.cpp)
    list(APPEND SOURCE_FILES ndi/ndimodel.h)
    set(OFX_NDI_FILES
        ndi/ofxNDI/ofxNDIdynloader.cpp
        ndi/ofxNDI/ofxNDIdynloader.h
        ndi/ofxNDI/ofxNDIplatforms.h
        ndi/ofxNDI/ofxNDIreceive.cpp
        ndi/ofxNDI/ofxNDIreceive.h
        ndi/ofxNDI/ofxNDIsend.cpp
        ndi/ofxNDI/ofxNDIsend.h
        ndi/ofxNDI/ofxNDIutils.cpp
        ndi/ofxNDI/ofxNDIutils.h
    )
    list(APPEND SOURCE_FILES ${OFX_NDI_FILES})
    target_include_directories(${TARGET_NAME} PRIVATE ndi)
endif()

if(BUILD_CPLAY_WITH_SPOUT)
    list(APPEND SOURCE_FILES layers/spoutlayer.cpp)
    list(APPEND SOURCE_FILES layers/spoutlayer.h)
    list(APPEND SOURCE_FILES layers/spoutmodel.cpp)
    list(APPEND SOURCE_FILES layers/spoutmodel.h)
endif()

if(BUILD_CPLAY_WITH_DIRECTSHOW)
    list(APPEND SOURCE_FILES layers/directshowlayer.cpp)
    list(APPEND SOURCE_FILES layers/directshowlayer.h)
    list(APPEND SOURCE_FILES layers/directshowmodel.cpp)
    list(APPEND SOURCE_FILES layers/directshowmodel.h)
    list(APPEND SOURCE_FILES layers/directshowpresetsmodel.cpp)
    list(APPEND SOURCE_FILES layers/directshowpresetsmodel.h)
    list(APPEND SOURCE_FILES utils/directshowpathsconfig.cpp)
    list(APPEND SOURCE_FILES utils/directshowpathsconfig.h)
    list(APPEND SOURCE_FILES utils/directshowpathresolver.cpp)
    list(APPEND SOURCE_FILES utils/directshowpathresolver.h)
    if(DATAPATH_DSHOW_INCLUDE_DIR)
        list(APPEND SOURCE_FILES layers/datapathdshowsignal.cpp)
        list(APPEND SOURCE_FILES layers/datapathdshowsignal.h)
    endif()
endif()

list(APPEND SOURCE_FILES capture/nodecaptureinventory.cpp capture/nodecaptureinventory.h)

# Audio to master: audio captured on a node, sent back to the master in sync with the node's video.
list(APPEND SOURCE_FILES
    nodeaudio/clusterclock.cpp
    nodeaudio/clusterclock.h
    nodeaudio/layeraudiorelay.cpp
    nodeaudio/layeraudiorelay.h
    nodeaudio/nodeaudioplayer.cpp
    nodeaudio/nodeaudioplayer.h
    nodeaudio/nodeaudioprotocol.h
    nodeaudio/nodeaudioreceiver.cpp
    nodeaudio/nodeaudioreceiver.h
    nodeaudio/nodeaudiosender.cpp
    nodeaudio/nodeaudiosender.h
    nodeaudio/nodeaudiosocket.cpp
    nodeaudio/nodeaudiosocket.h
)

if(BUILD_CPLAY_WITH_CAPTURE)
    list(APPEND SOURCE_FILES capture/capturebackend.cpp)
    list(APPEND SOURCE_FILES capture/capturebackend.h)
    list(APPEND SOURCE_FILES capture/capturelayer.cpp)
    list(APPEND SOURCE_FILES capture/capturelayer.h)
    list(APPEND SOURCE_FILES capture/capturemodel.cpp)
    list(APPEND SOURCE_FILES capture/capturemodel.h)
    list(APPEND SOURCE_FILES capture/capturepresets.cpp)
    list(APPEND SOURCE_FILES capture/capturepresets.h)
    if(BUILD_CPLAY_WITH_CAPTURE_DATAPATH)
        list(APPEND SOURCE_FILES capture/datapathcapture.cpp)
        list(APPEND SOURCE_FILES capture/datapathcapture.h)
    endif()
    if(BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC)
        list(APPEND SOURCE_FILES capture/blackmagiccapture.cpp)
        list(APPEND SOURCE_FILES capture/blackmagiccapture.h)
        # YCbCr 4:2:2 frames are converted to RGB on the GPU by the NDI layer's compute shaders.
        if(NOT BUILD_CPLAY_WITH_NDI)
            list(APPEND SOURCE_FILES ndi/ndigpuconversion.cpp ndi/ndigpuconversion.h)
        endif()
    endif()
endif()

if(BUILD_CPLAY_WITH_OMT)
    list(APPEND SOURCE_FILES omt/omtlayer.cpp)
    list(APPEND SOURCE_FILES omt/omtlayer.h)
    list(APPEND SOURCE_FILES omt/omtmodel.cpp)
    list(APPEND SOURCE_FILES omt/omtmodel.h)
    target_include_directories(${TARGET_NAME} PRIVATE omt)
endif()

if(BUILD_CPLAY_WITH_WEB_LAYER AND TARGET Qt6::WebEngineQuick)
    list(APPEND SOURCE_FILES layers/weblayer.cpp)
    list(APPEND SOURCE_FILES layers/weblayer.h)
    list(APPEND SOURCE_FILES layers/webframeexchange.h)
    list(APPEND SOURCE_FILES layers/webpagerenderer.cpp)
    list(APPEND SOURCE_FILES layers/webpagerenderer.h)
endif()

if(BUILD_CPLAY_WITH_WEBRTC)
    list(APPEND SOURCE_FILES webrtc/webrtctypes.h)
    list(APPEND SOURCE_FILES webrtc/whepclient.cpp)
    list(APPEND SOURCE_FILES webrtc/whepclient.h)
    list(APPEND SOURCE_FILES webrtc/webrtcmediasource.cpp)
    list(APPEND SOURCE_FILES webrtc/webrtcmediasource.h)
    list(APPEND SOURCE_FILES webrtc/webrtchub.cpp)
    list(APPEND SOURCE_FILES webrtc/webrtchub.h)
    list(APPEND SOURCE_FILES webrtc/webrtcplayoutclock.cpp)
    list(APPEND SOURCE_FILES webrtc/webrtcplayoutclock.h)
    list(APPEND SOURCE_FILES webrtc/webrtcrelayclient.cpp)
    list(APPEND SOURCE_FILES webrtc/webrtcrelayclient.h)
    list(APPEND SOURCE_FILES webrtc/webrtcsource.cpp)
    list(APPEND SOURCE_FILES webrtc/webrtcsource.h)
    list(APPEND SOURCE_FILES webrtc/opusaudiodepacketizer.cpp)
    list(APPEND SOURCE_FILES webrtc/opusaudiodepacketizer.h)
    list(APPEND SOURCE_FILES webrtc/videodecoder.cpp)
    list(APPEND SOURCE_FILES webrtc/videodecoder.h)
    list(APPEND SOURCE_FILES webrtc/audiodecoder.cpp)
    list(APPEND SOURCE_FILES webrtc/audiodecoder.h)
    list(APPEND SOURCE_FILES webrtc/webrtclayer.cpp)
    list(APPEND SOURCE_FILES webrtc/webrtclayer.h)
    list(APPEND SOURCE_FILES vdoninjaroommodel.cpp)
    list(APPEND SOURCE_FILES vdoninjaroommodel.h)
    target_include_directories(${TARGET_NAME} PRIVATE webrtc)
endif()

if(BUILD_CPLAY_WITH_VULKAN_ENGINE)
    # The engine DLL is a separate target that sees only the Vulkan/libplacebo FFmpeg tree.
    # C-Play itself includes no FFmpeg header of that tree: it loads the DLL at runtime.
    add_subdirectory(vkengine)
    list(APPEND SOURCE_FILES layers/vulkanvideolayer.cpp)
    list(APPEND SOURCE_FILES layers/vulkanvideolayer.h)
    list(APPEND SOURCE_FILES vkengine/vkengineloader.cpp)
    list(APPEND SOURCE_FILES vkengine/vkengineloader.h)
    list(APPEND SOURCE_FILES vkengine/cplay_vkengine.h)
    list(APPEND SOURCE_FILES vkengine/glinterop.h)
    if(BUILD_CPLAY_WITH_MDK)
        message(WARNING "BUILD_CPLAY_WITH_VULKAN_ENGINE: slide video layers use the Vulkan/mpv routing instead of the MDK adaptive layer")
    endif()
endif()

if(BUILD_CPLAY_WITH_MEDIA_MTX)
    list(APPEND SOURCE_FILES mediamtxmodel.cpp)
    list(APPEND SOURCE_FILES mediamtxmodel.h)
    list(APPEND SOURCE_FILES mediamtxcredentials.cpp)
    list(APPEND SOURCE_FILES mediamtxcredentials.h)
endif()

if(BUILD_CPLAY_WITH_CLUX)
    list(APPEND SOURCE_FILES clux/cluxclient.cpp)
    list(APPEND SOURCE_FILES clux/cluxclient.h)
    list(APPEND SOURCE_FILES clux/cluxpatterns.cpp)
    list(APPEND SOURCE_FILES clux/cluxpatterns.h)
    list(APPEND SOURCE_FILES clux/cluxpreviewrenderer.cpp)
    list(APPEND SOURCE_FILES clux/cluxpreviewrenderer.h)
    target_include_directories(${TARGET_NAME} PRIVATE clux)
endif()

if(BUILD_CPLAY_WITH_NODE_STREAM)
    list(APPEND SOURCE_FILES nodestream/nodestreamprotocol.h)
    list(APPEND SOURCE_FILES nodestream/nodestreamsocket.cpp)
    list(APPEND SOURCE_FILES nodestream/nodestreamsocket.h)
    list(APPEND SOURCE_FILES nodestream/nodestreamglcontext.cpp)
    list(APPEND SOURCE_FILES nodestream/nodestreamglcontext.h)
    list(APPEND SOURCE_FILES nodestream/nodestreamencoder.cpp)
    list(APPEND SOURCE_FILES nodestream/nodestreamencoder.h)
    list(APPEND SOURCE_FILES nodestream/nodestreamsender.cpp)
    list(APPEND SOURCE_FILES nodestream/nodestreamsender.h)
    list(APPEND SOURCE_FILES nodestream/nodestreamreceiver.cpp)
    list(APPEND SOURCE_FILES nodestream/nodestreamreceiver.h)
    list(APPEND SOURCE_FILES nodestream/nodestreamlayer.cpp)
    list(APPEND SOURCE_FILES nodestream/nodestreamlayer.h)
    list(APPEND SOURCE_FILES nodestream/lz4/lz4.c)
    list(APPEND SOURCE_FILES nodestream/lz4/lz4.h)
endif()

if(BUILD_CPLAY_WITH_MDK)
    list(APPEND SOURCE_FILES layers/adaptivevideolayer.cpp)
    list(APPEND SOURCE_FILES layers/adaptivevideolayer.h)
    list(APPEND SOURCE_FILES layers/mdklayer.cpp)
    list(APPEND SOURCE_FILES layers/mdklayer.h)
endif()

if(BUILD_CPLAY_WITH_POPPLER)
    list(APPEND SOURCE_FILES layers/pdflayer.cpp)
    list(APPEND SOURCE_FILES layers/pdflayer.h)
endif()

target_sources(${TARGET_NAME} 
    PRIVATE 
    ${SOURCE_FILES}
    ../data/tcp-control-actions.qrc
    ../data/images/images.qrc
)
if(WIN32)
    set(CPLAY_ASSOCIATION_SOURCES utils/windowsfileassociations.cpp utils/windowsfileassociations.h)
    target_sources(${TARGET_NAME} PRIVATE ../data/images/player.rc
        utils/windowsfileopen.cpp utils/windowsfileopen.h ${CPLAY_ASSOCIATION_SOURCES})
    # This utility only needs Qt Core and Windows. It also works when the player
    # and its graphics or media dependencies cannot start.
    set(CPLAY_ASSOCIATION_TOOL file-associations)
    qt_add_executable(${CPLAY_ASSOCIATION_TOOL} WIN32
        fileassociations.cpp ../data/images/icon.rc ../data/windows/file-associations.rc
        ${CPLAY_ASSOCIATION_SOURCES})
    set_target_properties(${CPLAY_ASSOCIATION_TOOL} PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_link_libraries(${CPLAY_ASSOCIATION_TOOL} PRIVATE Qt6::Core comctl32 shell32 shlwapi user32)
    if(MSVC)
        target_sources(${CPLAY_ASSOCIATION_TOOL} PRIVATE ../data/windows/file-associations.manifest)
    else()
        target_sources(${CPLAY_ASSOCIATION_TOOL} PRIVATE ../data/windows/file-associations-manifest.rc)
    endif()
    # UTF-8 as the process code page (Windows 10 1903 and later): narrow-string Windows and
    # C runtime calls in C-Play and its libraries (SGCT mesh, blend and overlay paths among
    # them) then accept paths with characters such as å, ä and ö.
    if(MSVC)
        # The linker merges it with the manifest it writes itself.
        target_sources(${TARGET_NAME} PRIVATE ../data/windows/C-Play.manifest)
    else()
        target_sources(${TARGET_NAME} PRIVATE ../data/windows/manifest.rc)
    endif()
endif()

# Build date and git branch/commit, shown in the About dialog on beta branches. Regenerated
# on every build (not only at configure time); the file only changes when the values do.
find_package(Git QUIET)
set(CPLAY_BUILDINFO_CPP "${CMAKE_CURRENT_BINARY_DIR}/buildinfo.cpp")
add_custom_target(${TARGET_NAME}-buildinfo
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/..
        -DOUTPUT=${CPLAY_BUILDINFO_CPP}
        -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/../cmake/CPlayBuildInfo.cmake
    BYPRODUCTS ${CPLAY_BUILDINFO_CPP}
    COMMENT "Updating C-Play build info"
    VERBATIM)
target_sources(${TARGET_NAME} PRIVATE buildinfo.h ${CPLAY_BUILDINFO_CPP})
add_dependencies(${TARGET_NAME} ${TARGET_NAME}-buildinfo)

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} PREFIX "Cpp" FILES ${SOURCE_FILES}) 

find_package(QT NAMES Qt6)
if(${QT_VERSION_MAJOR} GREATER_EQUAL 6 AND ${QT_VERSION_MINOR} GREATER_EQUAL 8)
    qt_standard_project_setup(REQUIRES 6.8)
else()
    qt_standard_project_setup(REQUIRES 6.5)
endif()
qt_policy(SET QTP0001 NEW)
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.8.0)
    qt_policy(SET QTP0004 NEW)
endif()

set(QML_SRC_FILES
    qml/qt6/Components/DecimalSpinBoxHelpers.js
    qml/qt6/Components/DeferredSpinBox.qml
    qml/qt6/Components/EasingCurveThumb.qml
    qml/qt6/Components/EffectPreviewTile.qml
    qml/qt6/Components/FisheyeCropEditor.qml
    qml/qt6/Components/GpuTimelineChart.qml
    qml/qt6/Components/ImageAdjustmentSlider.qml
    qml/qt6/Components/LabelWithTooltip.qml
    qml/qt6/Components/LayerCoreProperties.qml
    qml/qt6/Components/WindowHelpers.js
    qml/qt6/Components/SelectActionPopup.qml
    qml/qt6/Components/SettingsBasePage.qml
    qml/qt6/Components/SettingsHeader.qml
    qml/qt6/Components/SpinBoxTextField.qml
    qml/qt6/Menus/AudioMenu.qml
    qml/qt6/Menus/FileMenu.qml
    qml/qt6/Menus/HelpMenu.qml
    qml/qt6/Menus/MasterViewMenu.qml
    qml/qt6/Menus/PlaybackMenu.qml
    qml/qt6/Menus/SettingsMenu.qml
    qml/qt6/Menus/SubtitleMenu.qml
    qml/qt6/Menus/ViewsMenu.qml
    qml/qt6/Settings/AudioSettings.qml
    qml/qt6/Settings/GridSettings.qml
    qml/qt6/Settings/ImageSettings.qml
    qml/qt6/Settings/LocationSettings.qml
    qml/qt6/Settings/MouseSettings.qml
    qml/qt6/Settings/Navigation.qml
    qml/qt6/Settings/PlaybackSettings.qml
    qml/qt6/Settings/PlaylistSettings.qml
    qml/qt6/Settings/PresentationSettings.qml
    qml/qt6/Settings/StreamingSettings.qml
    qml/qt6/Settings/SubtitleSettings.qml
    qml/qt6/Settings/TcpControlSettingsPage.qml
    qml/qt6/Settings/UserInterfaceSettings.qml
    qml/qt6/Settings/SettingsEditor.qml
    qml/qt6/Actions.qml
    qml/qt6/Footer.qml
    qml/qt6/HProgressBar.qml
    qml/qt6/Header.qml
    qml/qt6/LoadNotice.qml
    qml/qt6/NavigationHint.qml
    qml/qt6/MainVideoResetButton.qml
    qml/qt6/NodeShutdownNotice.qml
    qml/qt6/MpvVideo.qml
    qml/qt6/Osd.qml
    qml/qt6/PlayList.qml
    qml/qt6/PreparedVideo.qml
    qml/qt6/PlayListItemCompact.qml
    qml/qt6/VolumeSlider.qml
    qml/qt6/SlideVolumeParameter.qml
    qml/qt6/Main.qml
    qml/qt6/PlaySections.qml
    qml/qt6/PlaySectionsItemCompact.qml
    qml/qt6/VisibilitySlider.qml
    qml/qt6/VisibilityToggle.qml
    qml/qt6/Layers.qml
    qml/qt6/ArrangeLayersDialog.qml
    qml/qt6/PasteEffectsDialog.qml
    qml/qt6/ArrangementPreview.qml
    qml/qt6/LayersAddNew.qml
    qml/qt6/LayersItemCompact.qml
    qml/qt6/LayerView.qml
    qml/qt6/LayerViewGridParams.qml
    qml/qt6/MainVideoFisheyeCrop.qml
    qml/qt6/MediaMTXEditor.qml
    qml/qt6/VdoNinjaRoomsEditor.qml
    qml/qt6/AudioMappingDialog.qml
    qml/qt6/RestCommandsEditor.qml
    qml/qt6/CLuxEditor.qml
    qml/qt6/CLuxPreview.qml
    qml/qt6/LoggingWindow.qml
    qml/qt6/Slides.qml
    qml/qt6/StartPresentationDialog.qml
    qml/qt6/SlideTransitionDialog.qml
    qml/qt6/SlidesItemCompact.qml
    qml/qt6/SlidesVisibilityView.qml
    qml/qt6/PresentationTimeline.qml
    qml/qt6/ShowRehearsal.qml
    qml/qt6/SlideTimeline.qml
    qml/qt6/LayerEffectsPane.qml
    qml/qt6/ShaderBrowser.qml
    qml/qt6/ShaderControls.qml
    qml/qt6/BackgroundImage.qml
    qml/qt6/ForegroundImage.qml
    qml/qt6/SaveAsCPlayFile.qml
    qml/qt6/PdfImportDialog.qml
    qml/qt6/PreShowCheckWindow.qml
    qml/qt6/ShowPackageDialog.qml
    qml/qt6/MultiVideoComposer.qml
    qml/qt6/NodeConfiguration.qml
    qml/qt6/ViewPlaylistItem.qml
    qml/qt6/WorkingIndicator.qml
)
# DoubleSpinBox was introduced in Qt 6.11; older Qt gets an int-based DecimalSpinBox with the same interface
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.11.0)
    list(APPEND QML_SRC_FILES qml/qt6/Components/DecimalSpinBox.qml)
else()
    list(APPEND QML_SRC_FILES qml/qt6/Components/Legacy/DecimalSpinBox.qml)
endif()
if(BUILD_CPLAY_WEB_VIEWS)
    target_sources(${TARGET_NAME} PRIVATE presentercontroller.cpp presentercontroller.h moviecontroller.cpp moviecontroller.h
        layerviewcontroller.cpp layerviewcontroller.h)
    list(APPEND QML_SRC_FILES qml/qt6/Menus/WebViewMenu.qml qml/qt6/PresenterWindow.qml)
    if(BUILD_CPLAY_WITH_WEBRTC)
        # Live and prepared pictures in the movie view, sent over WebRTC (encoded by ffmpeg.exe).
        target_sources(${TARGET_NAME} PRIVATE webrtc/moviepreviewstreamer.cpp webrtc/moviepreviewstreamer.h)
        target_compile_definitions(${TARGET_NAME} PUBLIC MOVIE_PREVIEW_SUPPORT)
    endif()
endif()
if(BUILD_CPLAY_WITH_WEBVIEW)
    list(APPEND QML_SRC_FILES qml/qt6/PresenterWebView.qml)
endif()
# These pages are loaded by URL. Exporting them would shadow the KConfig singletons.
set_source_files_properties(
    qml/qt6/Settings/AudioSettings.qml
    qml/qt6/Settings/GridSettings.qml
    qml/qt6/Settings/ImageSettings.qml
    qml/qt6/Settings/LocationSettings.qml
    qml/qt6/Settings/MouseSettings.qml
    qml/qt6/Settings/PlaybackSettings.qml
    qml/qt6/Settings/PlaylistSettings.qml
    qml/qt6/Settings/PresentationSettings.qml
    qml/qt6/Settings/SubtitleSettings.qml
    qml/qt6/Settings/UserInterfaceSettings.qml
    PROPERTIES QT_QML_SKIP_QMLDIR_ENTRY TRUE
)
set_source_files_properties(qml/qt6/Components/WindowHelpers.js PROPERTIES QT_QML_SKIP_QMLDIR_ENTRY TRUE)
set_source_files_properties(qml/qt6/Components/DecimalSpinBoxHelpers.js PROPERTIES QT_QML_SKIP_QMLDIR_ENTRY TRUE)

option(CPLAY_FAST_QML_BUILD "Skip QmlLint and QmlCacheGen. Should be OFF for release build." OFF)   
if(CPLAY_FAST_QML_BUILD)
    foreach(QML_FILE ${QML_SRC_FILES})
        set_source_files_properties(${QML_FILE} PROPERTIES
            QT_QML_SKIP_QMLLINT TRUE
            QT_QML_SKIP_CACHEGEN TRUE
        )
    endforeach()
endif()

qt_add_qml_module(${TARGET_NAME}
    URI org.ctoolbox.cplay
    QML_FILES
    ${QML_SRC_FILES}
)
get_target_property(_qt_core_target_type Qt6::Core TYPE)
if(_qt_core_target_type STREQUAL "STATIC_LIBRARY")
    qt_import_qml_plugins(${TARGET_NAME})
else()
    set_target_properties(${TARGET_NAME} PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
endif()
ecm_find_qmlmodule(org.kde.kirigami REQUIRED)

source_group(Qml FILES ${QML_SRC_FILES})

set(KCFCG_FILE_NAMES
    audiosettings
    gridsettings
    imagesettings
    loggingsettings
    locationsettings
    mousesettings
    playbacksettings
    playlistsettings
    presentationsettings
    streamsettings
    subtitlesettings
    tcpcontrolsettings
    userinterfacesettings
)
set(KCFCG_MOC_FILES "")
set(KCFCG_FILES "")
foreach(KCFCG_NAME ${KCFCG_FILE_NAMES})
    set(KCFCG_FILE settings/${KCFCG_NAME}.kcfgc)
    kconfig_add_kcfg_files(${TARGET_NAME} GENERATE_MOC ${KCFCG_FILE})
    list(APPEND KCFCG_FILES ${KCFCG_FILE})
    list(APPEND KCFCG_MOC_FILES ${CMAKE_CURRENT_BINARY_DIR}/${KCFCG_NAME}.moc)
endforeach()
source_group(${AUTO_SOURCE_NAME} FILES ${KCFCG_MOC_FILES})

set(RCC_FILE_DIR ${CMAKE_CURRENT_BINARY_DIR}/.rcc)
set(QMLCACHE_FILE_DIR ${RCC_FILE_DIR}/qmlcache)
set(QMLCACHE_FILES "")
foreach(QML_SRC_FILE ${QML_SRC_FILES})
    string(REPLACE ".qml" "_qml.cpp" QML_CACHE_FILE ${QML_SRC_FILE})
    list(APPEND QMLCACHE_FILES ${QMLCACHE_FILE_DIR}/C-Play_${QML_CACHE_FILE})
endforeach()
list(APPEND QMLCACHE_FILES ${RCC_FILE_DIR}/qrc_cplay_raw_qml_0.cpp)
list(APPEND QMLCACHE_FILES ${RCC_FILE_DIR}/qrc_C-Play_raw_qml_0.cpp)
list(APPEND QMLCACHE_FILES ${RCC_FILE_DIR}/qrc_qmake_org_ctoolbox_cplay.cpp)
list(APPEND QMLCACHE_FILES ${QMLCACHE_FILE_DIR}/C-Play_qml_loader_file_list.cpp)
list(APPEND QMLCACHE_FILES ${QMLCACHE_FILE_DIR}/C-Play_qmlcache_loader.cpp)
list(APPEND QMLCACHE_FILES ${CMAKE_CURRENT_BINARY_DIR}/C-play_qmltyperegistrations.cpp)
source_group(${AUTO_SOURCE_NAME} FILES ${QMLCACHE_FILES})

set(TARGET_LIBRARIES
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Quick3D
    Qt6::WebSockets

    KF6::ColorScheme
    KF6::ConfigCore
    KF6::ConfigGui
    KF6::CoreAddons
    KF6::FileMetaData
    KF6::I18n
    KF6::IconThemes
    KF6::KIOWidgets
    KF6::Kirigami
    KF6::WindowSystem
    KF6::XmlGui

    Libmpv::Libmpv
    sgct
    glm::glm
    nlohmann_json::nlohmann_json
)

if (MSVC)
    target_compile_options(${TARGET_NAME} PRIVATE
    /wd26439
    /wd26444
    /wd26495
    /wd26813 
    /wd4702 # unreachable code
    /wd4828 # illegal character
    /experimental:external /external:anglebrackets /external:templates- /external:W0)

    # Helper targets created by Qt/CMake. Which ones exist depends on the Qt and CMake versions
    # (e.g. CMake 4.4+ extracts the automoc metatypes itself, so Qt no longer adds
    # <target>_automoc_json_extraction), so only group the ones that are there.
    foreach(_generated_target
            ${TARGET_NAME}_copy_qml
            ${TARGET_NAME}_copy_res
            all_qmltyperegistrations
            ${TARGET_NAME}_automoc_json_extraction
            ${TARGET_NAME}_qmltyperegistration
            ${TARGET_NAME}_tooling)
        if(TARGET ${_generated_target})
            set_target_properties(${_generated_target} PROPERTIES FOLDER ${AUTO_TARGET_NAME})
        endif()
    endforeach()
    if(TARGET fetch-translations)
        set_target_properties(fetch-translations PROPERTIES FOLDER "External")
    endif()
endif()

target_include_directories(${TARGET_NAME} PRIVATE layers)
target_include_directories(${TARGET_NAME} PRIVATE playlist)
target_compile_definitions(${TARGET_NAME} PRIVATE $<$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>:QT_QML_DEBUG>)
target_compile_definitions(${TARGET_NAME} PRIVATE
    IMAGE_LAYER
    VIDEO_LAYER
    MULTI_VIDEO_LAYER
    AUDIO_LAYER
    STREAM_LAYER
    YOUTUBE_LAYER
    CONTROL_LAYER
    TEXT_LAYER
    SHADER_LAYER
    REST_LAYER
    NETWORK_SYNC_SETTINGS
    IMAGE_SETTINGS
)
set(TARGET_NAME "C-Play" CACHE STRING "Target name")
set(CMAKE_CXX_STANDARD 23 CACHE STRING "C++ standard")
set(CMAKE_C_STANDARD 11 CACHE STRING "C standard")
set(CMAKE_CXX_EXTENSIONS OFF CACHE BOOL "Disable compiler extensions")

if(WIN32)
    set_target_properties(${TARGET_NAME} PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if(BUILD_CPLAY_WITH_JACK)
    list(APPEND TARGET_LIBRARIES Jack2::Jack)
    target_compile_definitions(${TARGET_NAME} PUBLIC JACK_SUPPORT)
endif()

if(BUILD_CPLAY_WITH_MDK)
    list(APPEND TARGET_LIBRARIES mdk)
    target_compile_definitions(${TARGET_NAME} PUBLIC MDK_SUPPORT)
endif()

if(BUILD_CPLAY_WITH_NDI)
    list(APPEND TARGET_LIBRARIES NDI::NDI)
    target_compile_definitions(${TARGET_NAME} PUBLIC NDI_SUPPORT NDI_LAYER)

    list(APPEND TARGET_LIBRARIES PortAudio::PortAudio)
endif()

if(BUILD_CPLAY_WITH_ZXING)
    list(APPEND TARGET_LIBRARIES ZXing::ZXing)
    target_compile_definitions(${TARGET_NAME} PUBLIC ZXING_SUPPORT)
endif()

if(BUILD_CPLAY_WITH_SPOUT)
    list(APPEND TARGET_LIBRARIES Spout2::SpoutLibrary)
    target_compile_definitions(${TARGET_NAME} PUBLIC SPOUT_SUPPORT SPOUT_LAYER)

    get_target_property(SPOUT_INCLUDE_DIRS Spout2::SpoutLibrary INTERFACE_INCLUDE_DIRECTORIES)
    target_include_directories(${TARGET_NAME} PRIVATE ${SPOUT_INCLUDE_DIRS})
endif()

if(BUILD_CPLAY_WITH_DIRECTSHOW)
    list(APPEND TARGET_LIBRARIES quartz ole32 strmiids PortAudio::PortAudio)
    target_compile_definitions(${TARGET_NAME} PUBLIC DIRECTSHOW_SUPPORT DIRECTSHOW_LAYER)
    if(DATAPATH_DSHOW_INCLUDE_DIR)
        target_compile_definitions(${TARGET_NAME} PUBLIC DIRECTSHOW_DATAPATH)
        set_source_files_properties(layers/datapathdshowsignal.cpp PROPERTIES INCLUDE_DIRECTORIES "${DATAPATH_DSHOW_INCLUDE_DIR}")
    endif()
endif()

if(BUILD_CPLAY_WITH_CAPTURE)
    target_compile_definitions(${TARGET_NAME} PUBLIC CAPTURE_SUPPORT CAPTURE_LAYER)
    # DXGI adapter enumeration for the professional GPU check.
    list(APPEND TARGET_LIBRARIES dxgi)
    if(BUILD_CPLAY_WITH_CAPTURE_DATAPATH)
        target_compile_definitions(${TARGET_NAME} PUBLIC CAPTURE_DATAPATH)
        list(APPEND TARGET_LIBRARIES RGBEasy::RGBEasy delayimp PortAudio::PortAudio)
        # RGBEasy.dll comes with the Datapath driver; delay-load it so machines without it still start.
        target_link_options(${TARGET_NAME} PRIVATE "/DELAYLOAD:RGBEasy.dll")
    endif()
    if(BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC)
        target_compile_definitions(${TARGET_NAME} PUBLIC CAPTURE_BLACKMAGIC)
        # COM only: DeckLinkAPI64.dll is registered by the Blackmagic Desktop Video driver.
        list(APPEND TARGET_LIBRARIES DeckLink::DeckLink PortAudio::PortAudio)
        if(BUILD_CPLAY_WITH_CAPTURE_BLACKMAGIC_GPUDIRECT)
            target_compile_definitions(${TARGET_NAME} PUBLIC CAPTURE_BLACKMAGIC_GPUDIRECT)
            # DVP headers for this one source only (the folder also holds GL/glew headers).
            set_property(SOURCE capture/blackmagiccapture.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${DeckLink_DVP_INCLUDE_DIR}")
            # dvp.dll is delay-loaded and only loaded on NVIDIA GPUs; copy it next to the executable.
            list(APPEND TARGET_LIBRARIES DeckLink::DVP)
            add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DeckLink_DVP_DLL}" "$<TARGET_FILE_DIR:${TARGET_NAME}>")
            install(FILES "${DeckLink_DVP_DLL}" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin")
        endif()
    endif()
endif()

if(BUILD_CPLAY_WITH_OMT)
    list(APPEND TARGET_LIBRARIES OMT::OMT)
    list(APPEND TARGET_LIBRARIES PortAudio::PortAudio)
    target_compile_definitions(${TARGET_NAME} PUBLIC OMT_SUPPORT OMT_LAYER)
    target_include_directories(${TARGET_NAME} PRIVATE ${OMT_INCLUDE_DIRS})
endif()

if(BUILD_CPLAY_WITH_WEBRTC)
    list(APPEND TARGET_LIBRARIES LibDataChannel::LibDataChannel FFmpegPinned::FFmpeg Qt6::Network PortAudio::PortAudio)
    target_compile_definitions(${TARGET_NAME} PUBLIC WEBRTC_SUPPORT WEBRTC_LAYER)
    # The WebRTC layer must decode with exactly the FFmpeg headers mpv was built
    # against. Add the pinned include dir to the target itself so it precedes any
    # environment (e.g. vcpkg) paths that other linked libraries contribute via
    # their interface includes.
    if(FFmpegPinned_INCLUDE_DIR)
        target_include_directories(${TARGET_NAME} BEFORE PRIVATE ${FFmpegPinned_INCLUDE_DIR})
    endif()
    # libdatachannel declares `struct RTC_CPP_EXPORT Message : binary` where
    # binary = std::vector<std::byte>. On MSVC the dllimport decoration then
    # propagates to the STL base class, so every TU that includes the rtc
    # headers references vector<byte> methods through __imp_ imports while all
    # other TUs define them locally as COMDATs -> LNK2005 multiply defined.
    # Defining RTC_STATIC makes RTC_CPP_EXPORT/RTC_C_EXPORT empty; calls to the
    # DLL's functions still resolve through its import library, so linking is
    # unaffected and all STL symbols stay local.
    target_compile_definitions(${TARGET_NAME} PUBLIC RTC_STATIC)
endif()

if(BUILD_CPLAY_WITH_VULKAN_ENGINE)
    target_compile_definitions(${TARGET_NAME} PUBLIC VULKAN_ENGINE_SUPPORT)
    add_dependencies(${TARGET_NAME} cplay_vkengine)
    # <bin>/vkengine/: the engine and its FFmpeg DLLs, apart from mpv's FFmpeg in <bin>.
    add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${TARGET_NAME}>/vkengine"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:cplay_vkengine>" ${CPLAY_VULKAN_FFMPEG_DLLS}
                "$<TARGET_FILE_DIR:${TARGET_NAME}>/vkengine"
        COMMAND_EXPAND_LISTS)
    install(FILES "$<TARGET_FILE:cplay_vkengine>" ${CPLAY_VULKAN_FFMPEG_DLLS} DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/vkengine")
endif()

if(BUILD_CPLAY_WITH_MEDIA_MTX)
    # cpp-httplib (vendored, header-only) is used for the MediaMTX control API; no extra libraries.
    target_compile_definitions(${TARGET_NAME} PUBLIC MEDIA_MTX_SUPPORT)
endif()

if(BUILD_CPLAY_WITH_CLUX)
    # Qt WebSockets/Network are already required; no extra libraries.
    target_compile_definitions(${TARGET_NAME} PUBLIC CLUX_SUPPORT)
endif()

if(BUILD_CPLAY_WEB_VIEWS)
    target_compile_definitions(${TARGET_NAME} PUBLIC WEB_VIEWS_SUPPORT)
endif()

if(BUILD_CPLAY_WITH_WEBVIEW)
    list(APPEND TARGET_LIBRARIES Qt6::WebView)
    target_compile_definitions(${TARGET_NAME} PUBLIC WEBVIEW_SUPPORT)
endif()

if(BUILD_CPLAY_WITH_WEB_LAYER AND TARGET Qt6::WebEngineQuick)
    # GuiPrivate: the offscreen window of the web renderer is marked visible like QQuickWidget does.
    list(APPEND TARGET_LIBRARIES Qt6::WebEngineQuick Qt6::GuiPrivate)
    # dlsym() finds the node's EGL/GLX context to share web pages with (webpagerenderer.cpp).
    list(APPEND TARGET_LIBRARIES ${CMAKE_DL_LIBS})
    target_compile_definitions(${TARGET_NAME} PUBLIC WEB_LAYER)
endif()

if(BUILD_CPLAY_WITH_NODE_STREAM)
    target_compile_definitions(${TARGET_NAME} PUBLIC NODE_STREAM_SUPPORT NODE_STREAM_LAYER)
    list(APPEND TARGET_LIBRARIES PortAudio::PortAudio)
    if(WIN32)
        list(APPEND TARGET_LIBRARIES ws2_32 iphlpapi opengl32)
    endif()
endif()

if(BUILD_CPLAY_WITH_POPPLER)
    list(APPEND TARGET_LIBRARIES Poppler::Cpp)
    target_compile_definitions(${TARGET_NAME} PUBLIC PDF_SUPPORT PDF_LAYER)

    get_target_property(POPPLER_INCLUDE_DIRS Poppler::Cpp INTERFACE_INCLUDE_DIRECTORIES)
    target_include_directories(${TARGET_NAME} PRIVATE ${POPPLER_INCLUDE_DIRS})
endif()

if(BUILD_CPLAY_WITH_SAIL)
    list(APPEND TARGET_LIBRARIES SAIL::sail-c++)
    target_compile_definitions(${TARGET_NAME} PUBLIC SAIL_SUPPORT)
endif()

if(BUILD_CPLAY_WITH_WUFFS)
    target_include_directories(${TARGET_NAME} PRIVATE ${CPLAY_WUFFS_RELEASE_DIR})
    target_compile_definitions(${TARGET_NAME} PUBLIC WUFFS_SUPPORT)
endif()

# Any PortAudio layer: the Audio mapping dialog can also play a test signal per speaker.
if("PortAudio::PortAudio" IN_LIST TARGET_LIBRARIES)
    target_compile_definitions(${TARGET_NAME} PUBLIC CPLAY_PORTAUDIO)
endif()

find_package(OpenGL REQUIRED)
if(WIN32)
    list(APPEND TARGET_LIBRARIES opengl32 shell32)
    # Audio to master (nodeaudio/): UDP sockets.
    list(APPEND TARGET_LIBRARIES ws2_32)
    # Node telemetry: GPU Engine utilization and disk read counters (GpuLoadProbe,
    # DiskReadProbe), and the shares behind mapped network drives and DFS paths
    # (WNetGetConnectionW, NetDfsGetClientInfo).
    list(APPEND TARGET_LIBRARIES pdh mpr netapi32)
    # Node telemetry display and sync check (DisplaySyncProbe): GPU names and driver versions.
    # NVAPI and ADL are loaded from the drivers at runtime (headers in ext/).
    list(APPEND TARGET_LIBRARIES dxgi)
    if(BUILD_CPLAY_WITH_MEDIA_MTX)
        # Windows Credential Manager lookups for MediaMTX server passwords (CredReadW).
        list(APPEND TARGET_LIBRARIES advapi32)
    endif()
else()
    list(APPEND TARGET_LIBRARIES OpenGL::GL)
endif()

if(BUILD_CPLAY_WITH_OPENSSL)
    list(APPEND TARGET_LIBRARIES OpenSSL::SSL OpenSSL::Crypto)
    target_compile_definitions(${TARGET_NAME} PUBLIC OPENSSL_SUPPORT)
endif()

# SGCT gets all of its dependencies (GLFW, glad, FreeType, OpenXR, ...) from vcpkg and
# only installs anything when it is the top-level project, so it is added as-is.
option(SGCT_BUILD_TESTS "Build SGCT tests" OFF)
option(SGCT_BUILD_CALIBRATOR "Build SGCT calibrator application" OFF)
if(WIN32)
    # SGCT defaults these proprietary SDKs to OFF; C-Play has always shipped with them.
    option(SGCT_SCALABLE_SUPPORT "SGCT Scalable SDK support" ON)
    option(SGCT_NDI_SUPPORT "SGCT NDI Support" ON)
endif()
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build shared libraries" FORCE)
# Build trees configured with the old, vendored SGCT have <pkg>_DIR cached to fake config files
# it wrote to ${CMAKE_BINARY_DIR}/pkg, which hides the real packages. Drop those entries.
foreach(_sgct_pkg glad glfw3 glm minizip nlohmann_json nlohmann_json_schema_validator scn stb)
    string(FIND "${${_sgct_pkg}_DIR}" "${CMAKE_BINARY_DIR}/pkg/" _sgct_pkg_pos)
    if(_sgct_pkg_pos EQUAL 0)
        message(STATUS "Dropping stale ${_sgct_pkg}_DIR from the old vendored SGCT: ${${_sgct_pkg}_DIR}")
        unset(${_sgct_pkg}_DIR CACHE)
        unset(${_sgct_pkg}_DIR)
    endif()
endforeach()
if(BUILD_WITH_VCPKG_SUPPORT)
    # SGCT links MINIZIP::minizip, which older vcpkg minizip installs do not export (they only
    # have unofficial::minizip::minizip). Provide it so both old and new installs work, and only
    # touch the deprecated unofficial-minizip package when the official targets are missing.
    find_package(minizip CONFIG QUIET)
    if(NOT TARGET MINIZIP::minizip AND NOT TARGET MINIZIP::minizipstatic)
        find_package(unofficial-minizip CONFIG REQUIRED)
        add_library(MINIZIP::minizip INTERFACE IMPORTED)
        target_link_libraries(MINIZIP::minizip INTERFACE unofficial::minizip::minizip)
    endif()

    if(WIN32 AND NOT TARGET Vulkan::Vulkan)
        # SGCT links Vulkan::Vulkan from FindVulkan, which creates a config-less imported target
        # (from vcpkg's debug library with multi-config generators) that the
        # CMAKE_MAP_IMPORTED_CONFIG_* mapping in the root CMakeLists.txt cannot resolve. Define it
        # from vcpkg's per-config VulkanLoader package instead; FindVulkan then reuses it.
        # With MSYS2 (tools/windows), Qt has already found the MSYS2 Vulkan loader through FindVulkan.
        find_package(VulkanLoader CONFIG REQUIRED)
        add_library(Vulkan::Vulkan INTERFACE IMPORTED)
        target_link_libraries(Vulkan::Vulkan INTERFACE Vulkan::Loader)
        target_include_directories(Vulkan::Vulkan INTERFACE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")
    endif()
endif()
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/sgct)

if(BUILD_TESTING)
    add_executable(cplay-sync-test ../tests/syncframe.cpp)
    set_target_properties(cplay-sync-test PROPERTIES
        WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(cplay-sync-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(cplay-sync-test PRIVATE sgct)
    add_test(NAME cplay-sync-test COMMAND cplay-sync-test)

    add_executable(cplay-pointer-test ../tests/pointer.cpp utils/domepointer.cpp)
    set_target_properties(cplay-pointer-test PROPERTIES
        WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(cplay-pointer-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(cplay-pointer-test PRIVATE sgct Qt6::Gui)
    add_test(NAME cplay-pointer-test COMMAND cplay-pointer-test)
    set_tests_properties(cplay-pointer-test PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    add_executable(cplay-package-test ../tests/package.cpp utils/showpackage.cpp utils/pathutils.cpp
        utils/textencoding.cpp utils/nodemediafiles.cpp)
    set_target_properties(cplay-package-test PROPERTIES
        WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(cplay-package-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(cplay-package-test PRIVATE Qt6::Core)
    add_test(NAME cplay-package-test COMMAND cplay-package-test)
    set_tests_properties(cplay-package-test PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    add_executable(cplay-isf-test ../tests/isfshader.cpp utils/isfshader.cpp utils/isfshader.h)
    set_target_properties(cplay-isf-test PROPERTIES
        WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(cplay-isf-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(cplay-isf-test PRIVATE nlohmann_json::nlohmann_json)
    # Also reads the shaders that are installed with C-Play.
    add_test(NAME cplay-isf-test COMMAND cplay-isf-test "${PROJECT_SOURCE_DIR}/data/shaders")

    add_executable(cplay-arrangement-test ../tests/layerarrangement.cpp utils/layerarrangement.cpp utils/layerarrangement.h)
    set_target_properties(cplay-arrangement-test PROPERTIES
        WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(cplay-arrangement-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME cplay-arrangement-test COMMAND cplay-arrangement-test)

    add_executable(cplay-spatial-test ../tests/spatialeffects.cpp animation/layereffects.cpp animation/easing.cpp)
    set_target_properties(cplay-spatial-test PROPERTIES
        WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(cplay-spatial-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(cplay-spatial-test PRIVATE glm::glm)
    add_test(NAME cplay-spatial-test COMMAND cplay-spatial-test)

    add_executable(cplay-effectpaste-test ../tests/effectpaste.cpp animation/effectpaste.h)
    set_target_properties(cplay-effectpaste-test PROPERTIES
        WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(cplay-effectpaste-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(cplay-effectpaste-test PRIVATE glm::glm Qt6::Core)
    add_test(NAME cplay-effectpaste-test COMMAND cplay-effectpaste-test)
    set_tests_properties(cplay-effectpaste-test PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    add_executable(cplay-rehearsal-test ../tests/showrehearsal.cpp utils/showrehearsal.cpp)
    set_target_properties(cplay-rehearsal-test PROPERTIES
        WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(cplay-rehearsal-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(cplay-rehearsal-test PRIVATE Qt6::Core)
    if(BUILD_CPLAY_WITH_CLUX)
        set_target_properties(cplay-rehearsal-test PROPERTIES AUTOMOC ON)
        target_sources(cplay-rehearsal-test PRIVATE clux/cluxpreviewrenderer.cpp clux/cluxpatterns.cpp)
        target_compile_definitions(cplay-rehearsal-test PRIVATE CLUX_SUPPORT)
    endif()
    add_test(NAME cplay-rehearsal-test COMMAND cplay-rehearsal-test)
    set_tests_properties(cplay-rehearsal-test PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    add_executable(cplay-sound-test ../tests/soundfeatures.cpp audio/soundfeatures.cpp audio/soundfeatures.h)
    set_target_properties(cplay-sound-test PROPERTIES
        WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(cplay-sound-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME cplay-sound-test COMMAND cplay-sound-test)

    if(WIN32)
        add_executable(cplay-file-open-test ../tests/windowsfileopen.cpp
            ../data/images/player.rc ../data/images/images.qrc
            utils/windowsfileopen.cpp ${CPLAY_ASSOCIATION_SOURCES})
        set_target_properties(cplay-file-open-test PROPERTIES
            WIN32_EXECUTABLE FALSE AUTOMOC OFF AUTOUIC OFF AUTORCC ON)
        target_include_directories(cplay-file-open-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(cplay-file-open-test PRIVATE Qt6::Core shell32 user32)
        add_test(NAME cplay-file-open-test COMMAND cplay-file-open-test)
        set_tests_properties(cplay-file-open-test PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
endif()

# Used directly by C-Play; SGCT links them privately so they are not propagated.
find_package(glm CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
# A static SGCT only links the stb_image declarations; the executable provides the
# implementation exactly once.
find_package(stbimage CONFIG REQUIRED)
list(APPEND TARGET_LIBRARIES unofficial::stbimage::stbimage-read-impl)
# Text layers draw their letters with FreeType (utils/glyphfont.cpp).
find_package(Freetype REQUIRED)
list(APPEND TARGET_LIBRARIES Freetype::Freetype)

target_link_libraries(${TARGET_NAME} PRIVATE ${TARGET_LIBRARIES})
target_compile_features(${TARGET_NAME} PRIVATE cxx_std_23)
if(DEFINED CPLAY_VERSION_PR_NAME AND DEFINED CPLAY_VERSION_PR_VERS)
  target_compile_definitions(${TARGET_NAME} PUBLIC CPLAY_VERSION="${CPLAY_VERSION_MAJOR}.${CPLAY_VERSION_MINOR}.${CPLAY_VERSION_PATCH} ${CPLAY_VERSION_PR_NAME} ${CPLAY_VERSION_PR_VERS}")
  set(CPLAY_PACKNAME "${TARGET_NAME}_${CPLAY_VERSION_MAJOR}_${CPLAY_VERSION_MINOR}_${CPLAY_VERSION_PATCH}_${CPLAY_VERSION_PR_NAME}_${CPLAY_VERSION_PR_VERS}")
else()
  target_compile_definitions(${TARGET_NAME} PUBLIC CPLAY_VERSION="${CPLAY_VERSION_MAJOR}.${CPLAY_VERSION_MINOR}.${CPLAY_VERSION_PATCH}")
  set(CPLAY_PACKNAME "${TARGET_NAME}_${CPLAY_VERSION_MAJOR}_${CPLAY_VERSION_MINOR}_${CPLAY_VERSION_PATCH}")
endif()

if(WIN32)
    configure_file(../help/CPlay_Pack_Installer.nsi.in ../help/CPlay_Pack_Installer.nsi @ONLY)
    configure_file(../help/CPlay_Pack_Zip.bat.in ../help/CPlay_Pack_Zip.bat @ONLY)
endif()

target_compile_definitions(${TARGET_NAME} PUBLIC CPLAY_VERSION_MAJOR=${CPLAY_VERSION_MAJOR})
target_compile_definitions(${TARGET_NAME} PUBLIC CPLAY_VERSION_MINOR=${CPLAY_VERSION_MINOR})
target_compile_definitions(${TARGET_NAME} PUBLIC CPLAY_VERSION_PATCH=${CPLAY_VERSION_PATCH})

install(TARGETS ${TARGET_NAME} ${CPLAY_ASSOCIATION_TOOL} DESTINATION ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})

if(CPLAY_INSTALL_DEPENDENCIES)
    get_target_property(_qmake_executable Qt6::qmake IMPORTED_LOCATION)

    get_filename_component(_qt_bin_dir "${_qmake_executable}" DIRECTORY)
    get_filename_component(_qt_dir "${_qt_bin_dir}" DIRECTORY)
    get_filename_component(_mpv_bin_dir "${Libmpv_LIBRARIES}" DIRECTORY)
    if(MINGW AND NOT EXISTS "${_mpv_bin_dir}/mpv.exe" AND EXISTS "${_mpv_bin_dir}/../bin/mpv.exe")
        # MinGW links the import library in <prefix>/lib; the DLLs and executables are in <prefix>/bin.
        get_filename_component(_mpv_bin_dir "${_mpv_bin_dir}/../bin" ABSOLUTE)
    endif()

    if(MINGW)
        # MSYS2's Qt keeps plugins and QML modules under share/qt6, not next to bin.
        set(_qt_plugins_dir "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}")
        set(_qt_qml_dir "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}")
    else()
        set(_qt_plugins_dir "${_qt_dir}/plugins")
        set(_qt_qml_dir "${_qt_dir}/qml")
    endif()

    # Copy mpv.exe and ffmpeg.exe from the mpv build directory (where libmpv was found) to bin.
    if(EXISTS "${_mpv_bin_dir}/mpv.exe")
        install(FILES "${_mpv_bin_dir}/mpv.exe" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin")
    endif()
    if(EXISTS "${_mpv_bin_dir}/ffmpeg.exe")
        install(FILES "${_mpv_bin_dir}/ffmpeg.exe" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin")
    endif()

    # Copy yt-dlp (and its PyInstaller _internal folder, when present) to bin/plugins/yt-dlp so
    # the runtime resolver finds it next to C-Play.exe.
    if(YtDlp_EXECUTABLE AND MINGW AND YtDlp_DIR STREQUAL _qt_bin_dir)
        # MSYS2's yt-dlp.exe is a launcher for MSYS2's Python, which is not deployed.
        message(STATUS "Not deploying MSYS2's yt-dlp (needs MSYS2's Python): set YTDLP_ROOT to a standalone yt-dlp to include one")
    elseif(YtDlp_EXECUTABLE)
        install(FILES "${YtDlp_EXECUTABLE}" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/plugins/yt-dlp")
        if(EXISTS "${YtDlp_DIR}/_internal")
            install(DIRECTORY "${YtDlp_DIR}/_internal" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/plugins/yt-dlp")
        endif()
    endif()

    # The web views open in a C-Play window through Qt WebView, which runs on Qt WebEngine on
    # Windows, and the Web layer renders with Qt WebEngine: both need its helper process,
    # resources and locales next to C-Play. Not installed without either of them.
    if(BUILD_CPLAY_WITH_WEBVIEW OR BUILD_CPLAY_WITH_WEB_LAYER)
        if(WIN32)
            # These libraries are loaded through QML/backend plugins, so scanning
            # C-Play.exe alone misses them. Some only exist in newer Qt versions.
            foreach(_webview_library Qt6WebView Qt6WebViewQuick Qt6WebEngineCore Qt6WebEngineQuick
                    Qt6WebEngineQuickDelegatesQml Qt6WebChannel Qt6WebChannelQuick Qt6Positioning)
                if(EXISTS "${_qt_bin_dir}/${_webview_library}.dll")
                    install(FILES "${_qt_bin_dir}/${_webview_library}.dll" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
                        CONFIGURATIONS Release RelWithDebInfo MinSizeRel)
                endif()
                if(EXISTS "${_qt_bin_dir}/${_webview_library}d.dll")
                    install(FILES "${_qt_bin_dir}/${_webview_library}d.dll" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
                        CONFIGURATIONS Debug)
                endif()
            endforeach()
        endif()
        if(EXISTS "${_qt_bin_dir}/QtWebEngineProcess.exe")
            install(FILES "${_qt_bin_dir}/QtWebEngineProcess.exe" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
                CONFIGURATIONS Release RelWithDebInfo MinSizeRel)
        endif()
        if(EXISTS "${_qt_bin_dir}/QtWebEngineProcessd.exe")
            install(FILES "${_qt_bin_dir}/QtWebEngineProcessd.exe" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
                CONFIGURATIONS Debug)
        endif()
        # In <qt>/resources in Qt installers, in <qt>/bin in Craft. Without v8_context_snapshot.bin
        # every page crashes its renderer process (a black view).
        foreach(_resource qtwebengine_resources.pak qtwebengine_resources_100p.pak qtwebengine_resources_200p.pak
                qtwebengine_devtools_resources.pak icudtl.dat v8_context_snapshot.bin)
            foreach(_resource_dir "${_qt_dir}/resources" "${_qt_bin_dir}")
                if(EXISTS "${_resource_dir}/${_resource}")
                    install(FILES "${_resource_dir}/${_resource}" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/resources")
                    break()
                endif()
            endforeach()
        endforeach()
        install(DIRECTORY "${_qt_dir}/translations/qtwebengine_locales"
            DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/translations" OPTIONAL)
    endif()

    install(CODE "set(QT_BIN_DIR \"${_qt_bin_dir}\")")

    option(CPLAY_INSTALL_PLUGINS_FROM_CRAFT "Copy complete plugins folder for Qt/KDE" ON)   
    if(CPLAY_INSTALL_PLUGINS_FROM_CRAFT)
        install(CODE [[
            message("Copying Qt/KDE plugins folder")
        ]])
        if(MINGW)
            # Qt Designer and QML tooling plugins, not used by C-Play.
            set(_qt_plugin_excludes PATTERN "designer" EXCLUDE PATTERN "qmllint" EXCLUDE PATTERN "qmlls" EXCLUDE)
        endif()
        install(DIRECTORY "${_qt_plugins_dir}" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin" FILES_MATCHING PATTERN "*.dll"
            ${_qt_plugin_excludes})
    endif()

    option(CPLAY_INSTALL_QML_FROM_CRAFT "Copy complete qml folder for Qt/KDE" ON)
    if(CPLAY_INSTALL_QML_FROM_CRAFT)
        install(CODE [[
            message("Copying KDE qml folder")
        ]])
        #
        install(DIRECTORY "${_qt_qml_dir}" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
            FILES_MATCHING PATTERN "*.dll")
        install(DIRECTORY "${_qt_qml_dir}" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
            FILES_MATCHING PATTERN "*.qmltypes")
        install(DIRECTORY "${_qt_qml_dir}" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
            FILES_MATCHING PATTERN "qmldir")
        install(DIRECTORY "${_qt_qml_dir}/org" DESTINATION "${CMAKE_INSTALL_PREFIX}/bin/qml")
    endif()

    if(MINGW)
        # MSYS2's Qt looks for its plugins and QML modules in ../share/qt6 from its DLLs; point it at
        # the folders next to C-Play.exe, as Craft's qt.conf does.
        install(CODE [[
            file(WRITE "${CMAKE_INSTALL_PREFIX}/bin/qt.conf"
                "[Paths]\nPrefix = .\nBinaries = .\nLibraries = .\nLibraryExecutables = .\nPlugins = plugins\nQmlImports = qml\nData = .\nTranslations = translations\n")
        ]])
    endif()

    # Check if we are on Windows 11 (Build number 22000 or higher) or Windows 10 (Build number 10240 or higher)
    # Windows 11 still reports itself as version 10.0, so compare the build number (10.0.<build>).
    string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.([0-9]+)" _os_version_match "${CMAKE_HOST_SYSTEM_VERSION}")
    set(OS_BUILD_NUM "${CMAKE_MATCH_1}")

    if(MINGW)
        # Copying all DLLs from the MSYS2 bin folder would take every installed package along, so
        # the dependencies of C-Play, mpv, ffmpeg and the deployed plugins are looked up instead.
        set(INSTALL_GRP TRUE)
        set(INSTALL_DFP FALSE)
    elseif(OS_BUILD_NUM AND OS_BUILD_NUM GREATER_EQUAL 22000)
        message("Windows 11 or above detected, recommended to copy all DLLS from path instead of using GET_RUNTIME_DEPENDENCIES")
        set(INSTALL_GRP FALSE)
        set(INSTALL_DFP TRUE)
    else()
        message("Windows 10 or below detected, recommended to use GET_RUNTIME_DEPENDENCIES instead of copying all DLLS from path")
        set(INSTALL_GRP TRUE)
        set(INSTALL_DFP FALSE)
    endif()

    option(CPLAY_INSTALL_GET_RUNTIME_DEPENDENCIES "When running INSTALL, look for dependencies with GET_RUNTIME_DEPENDENCIES and copy them" ${INSTALL_GRP})
    if(CPLAY_INSTALL_GET_RUNTIME_DEPENDENCIES)
        if(SGCT_SCALABLE_SUPPORT)
            set(_scalable_dir ${CMAKE_CURRENT_SOURCE_DIR}/sgct/ext/scalable)
        endif()

        set(MY_DEPENDENCY_PATHS ${_mpv_bin_dir} ${_qt_bin_dir} ${_scalable_dir})
        if(BUILD_WITH_VCPKG_SUPPORT)
            # SGCT's dependencies (glfw3, freetype, openxr_loader, vulkan-1, ...) and datachannel.dll.
            list(APPEND MY_DEPENDENCY_PATHS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin")
        endif()
        if(BUILD_CPLAY_WITH_WEBRTC)
            # FFmpeg runtime DLLs (same tree as mpv).
            list(APPEND MY_DEPENDENCY_PATHS ${FFmpegPinned_RUNTIME_DIR})
        endif()
        # Transfer the values into the install script
        install(CODE "set(MY_DEPENDENCY_PATHS \"${MY_DEPENDENCY_PATHS}\")")
        install(CODE "set(target \"$<TARGET_FILE:${TARGET_NAME}>\")")
        if(BUILD_CPLAY_WITH_MDK)
            install(CODE "set(_mdk_dll \"${MDK_RUNTIME}\")")
            install(CODE "set(_mdk_dlls \"${MDK_RUNTIMES}\")")
        endif()
        if(BUILD_CPLAY_WITH_NDI)
            install(CODE "set(_ndi_dll \"${NDI_BINARY_DIR}/${NDI_LIBS}.dll\")")
        endif()
        if(BUILD_CPLAY_WITH_OMT)
            install(CODE "set(_omt_dlls \"${OMT_BINARY_DIR}/libomt.dll;${OMT_BINARY_DIR}/libvmx.dll\")")
        endif()
        if(MINGW)
            # Read the imports with MinGW's objdump (no dumpbin), and also scan the deployed Qt/KF
            # plugins and QML modules, mpv.exe and ffmpeg.exe, whose DLLs C-Play.exe does not import.
            install(CODE "set(_cplay_objdump \"${CMAKE_OBJDUMP}\")")
        endif()
        # Install dependencies
        install(CODE [[
            set(_executables ${target})
            set(_modules_args "")
            if(DEFINED _cplay_objdump)
                set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM windows+pe)
                set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL objdump)
                set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${_cplay_objdump}")
                foreach(_exe mpv.exe ffmpeg.exe)
                    if(EXISTS "${CMAKE_INSTALL_PREFIX}/bin/${_exe}")
                        list(APPEND _executables "${CMAKE_INSTALL_PREFIX}/bin/${_exe}")
                    endif()
                endforeach()
                file(GLOB_RECURSE _modules "${CMAKE_INSTALL_PREFIX}/bin/plugins/*.dll" "${CMAKE_INSTALL_PREFIX}/bin/qml/*.dll")
                if(_modules)
                    set(_modules_args MODULES ${_modules})
                endif()
            endif()
            if(POLICY CMP0207)
                cmake_policy(SET CMP0207 NEW)
            endif()
            message("Looking for direct dependencies for C-Play.exe (In Qt and MPV build directories)")
            # System DLLs resolve to C:/WINDOWS/system32 as well as C:/Windows/System32: the
            # exclusion has to ignore case.
            file(GET_RUNTIME_DEPENDENCIES
                EXECUTABLES ${_executables}
                ${_modules_args}
                PRE_EXCLUDE_REGEXES api-ms ext-ms msvcp vcruntime kernel32
                POST_EXCLUDE_REGEXES [Cc]:[/\\][Ww][Ii][Nn][Dd][Oo][Ww][Ss][/\\]
                CONFLICTING_DEPENDENCIES_PREFIX CONFLICTING_DEPENDENCIES
                RESOLVED_DEPENDENCIES_VAR RESOLVED_DEPENDENCIES
                UNRESOLVED_DEPENDENCIES_VAR UNRESOLVED_DEPENDENCIES
                DIRECTORIES ${MY_DEPENDENCY_PATHS}
            )
            # The same DLL name found in more than one folder (a DLL's own folder is searched first):
            # take the copy from the first folder of MY_DEPENDENCY_PATHS that has it.
            foreach(_conflict ${CONFLICTING_DEPENDENCIES_FILENAMES})
                set(_chosen "")
                foreach(_dir ${MY_DEPENDENCY_PATHS})
                    foreach(_candidate ${CONFLICTING_DEPENDENCIES_${_conflict}})
                        get_filename_component(_candidate_dir "${_candidate}" DIRECTORY)
                        string(TOLOWER "${_candidate_dir}" _candidate_dir)
                        string(TOLOWER "${_dir}" _dir_lower)
                        if(NOT _chosen AND _candidate_dir STREQUAL _dir_lower)
                            set(_chosen "${_candidate}")
                        endif()
                    endforeach()
                endforeach()
                if(NOT _chosen)
                    list(GET CONFLICTING_DEPENDENCIES_${_conflict} 0 _chosen)
                endif()
                message(WARNING "Conflicting dependency ${_conflict} (${CONFLICTING_DEPENDENCIES_${_conflict}}), using ${_chosen}")
                list(APPEND RESOLVED_DEPENDENCIES "${_chosen}")
            endforeach()
            message("Copying detected dependencies")
            foreach(DEPENDENCY ${RESOLVED_DEPENDENCIES})
                message("Copying ${DEPENDENCY}")
                file(INSTALL
                    DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
                    FILES "${DEPENDENCY}"
                )
            endforeach()
            message("Trying to fix unresolved dependencies")
            foreach(DEPENDENCY ${UNRESOLVED_DEPENDENCIES})
                if(DEFINED _ndi_dll AND "${_ndi_dll}" MATCHES "${DEPENDENCY}$")
                    message("Copying ${_ndi_dll}")
                    file(INSTALL
                        DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
                        FILES "${_ndi_dll}"
                    )
                elseif(DEFINED _mdk_dll AND "${_mdk_dll}" MATCHES "${DEPENDENCY}$")
                    foreach(_mdk_dep_dll ${_mdk_dlls})
                        message("Copying ${_mdk_dep_dll}")
                        file(INSTALL
                            DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
                            FILES "${_mdk_dep_dll}"
                        )
                    endforeach()
                elseif(DEFINED _omt_dlls)
                    foreach(_omt_dep_dll ${_omt_dlls})
                        if("${_omt_dep_dll}" MATCHES "${DEPENDENCY}$")
                            message("Copying ${_omt_dep_dll}")
                            file(INSTALL
                                DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
                                FILES "${_omt_dep_dll}"
                            )
                        endif()
                    endforeach()
                else()
                    message(WARNING "Unable to resolve dependency ${DEPENDENCY}")
                endif()
            endforeach()
        ]])
    endif()

    option(CPLAY_INSTALL_DLLS_FROM_PATHS "When running INSTALL, copy all DLLS from CPLAY_INSTALL_DLLS_FROM_PATH_LIST to the INSTALL/bin folder" ${INSTALL_DFP})
    if(CPLAY_INSTALL_DLLS_FROM_PATHS)
        set(CIDFPL ${_qt_bin_dir} ${_mpv_bin_dir})

        if(BUILD_WITH_VCPKG_SUPPORT)
            list(APPEND CIDFPL "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin")
        endif()
        if(BUILD_CPLAY_WITH_WEBRTC)
            # FFmpeg runtime DLLs (same tree as mpv). datachannel.dll comes from the vcpkg bin above.
            list(APPEND CIDFPL ${FFmpegPinned_RUNTIME_DIR})
        endif()
        if(BUILD_CPLAY_WITH_MDK)
            list(APPEND CIDFPL ${MDK_SDK_ROOT})
        endif()
        if(BUILD_CPLAY_WITH_NDI)
            list(APPEND CIDFPL ${NDI_BINARY_DIR})
        endif()
        if(BUILD_CPLAY_WITH_OMT)
            list(APPEND CIDFPL ${OMT_BINARY_DIR})
        endif()
        if(SGCT_SCALABLE_SUPPORT)
            list(APPEND CIDFPL ${CMAKE_CURRENT_SOURCE_DIR}/sgct/ext/scalable)
        endif()

        set(CPLAY_INSTALL_DLLS_FROM_PATH_LIST ${CIDFPL} CACHE STRING "The paths where to look for DLL:s")

        # Install dependencies
        install(CODE "set(_all_dll_copy_paths \"${CPLAY_INSTALL_DLLS_FROM_PATH_LIST}\")")
        install(CODE [[
                message("Copying all DLL:s from CPLAY_INSTALL_DLLS_FROM_PATH_LIST to install folder")
                foreach(DLL_DIR ${_all_dll_copy_paths})
                    message("Looking for DLL:s in ${DLL_DIR}")
                    if(EXISTS "${DLL_DIR}")
                        file(GLOB DLL_FILES "${DLL_DIR}/*.dll")
                        foreach(DLL_FILE ${DLL_FILES})
                            message("Copying ${DLL_FILE}")
                            file(INSTALL
                                DESTINATION "${CMAKE_INSTALL_PREFIX}/bin"
                                FILES "${DLL_FILE}"
                            )
                        endforeach()
                    else()
                        message("Directory ${DLL_DIR} does not exist")
                    endif()
                endforeach()
            ]])
    endif()


endif()
