project(org_custusx_fraxinus_widgets)

#if(CX_LINUX)
#    cx_initialize_FAST()
#endif()

#### Enable C++11
set (CMAKE_CXX_STANDARD 11)

set(PLUGIN_export_directive "${PROJECT_NAME}_EXPORT")

qt5_add_resources(fraxinus_widgets_resources
    cxFraxinusWidgets.qrc
)

set(PLUGIN_SRCS
    ${fraxinus_widgets_resources}
    cxFraxinusWidgetsPluginActivator.cpp
    cxFraxinusWidgetsGUIExtenderService.cpp
    cxFraxinusWidgetsGUIExtenderService.h
    cxPinpointWidget.cpp
    cxNewLoadPatientWidget.cpp
    cxFraxinusVBWidget.cpp
    cxProcedurePlanningWidget.cpp
    cxStructuresSelectionWidget.cpp
    cxFraxinusPatientOrientationWidget.cpp
    cxViewSelectionWidget.cpp
    cxFraxinusVideoGeneratorWidget.cpp
    cxFraxinusVideoRecorderWidget.cpp
    cxTumorInformationWidget.cpp
    cxFraxinusEBUSSimulatorImplWidget.h
    cxFraxinusEBUSSimulatorImplWidget.cpp
    cxFraxinusTrackingWidget.cpp
    cxTrackingToolConfigurer.cpp
)

#if(CX_LINUX)
    # Make sure OpenCL kernel files are copied to the installer
    # Install OpenCL kernels
#    install(DIRECTORY ${FAST_SOURCE_DIR}
#            DESTINATION ${CX_INSTALL_CONFIG_DIR}/FAST/
#            FILES_MATCHING PATTERN "*.cl"
#    )
#endif()

#Compute the plugin dependencies
ctkFunctionGetTargetLibraries(PLUGIN_target_libraries)
# Z lib comes with many names, needed for FAST atm
if(WIN32)
    set(ZLIB zlib.lib)
elseif(APPLE)
    set(ZLIB libz.dylib)
else()
    set(ZLIB libz.so)
endif(WIN32)

# Files which should be processed by Qts moc
set(PLUGIN_MOC_SRCS
    cxFraxinusWidgetsPluginActivator.h
    cxPinpointWidget.h
    cxNewLoadPatientWidget.h
    cxFraxinusVBWidget.h
    cxProcedurePlanningWidget.h
    cxStructuresSelectionWidget.h
    cxFraxinusPatientOrientationWidget.h
    cxFraxinusTrackingWidget.h
    cxTrackingToolConfigurer.h
    cxFraxinusRegistrationWidget.h
    cxFraxinusNavigationWidget.h
    cxFraxinusSimulatorWidget.h
    cxFraxinusEBUSSimulatorWidget.h
    cxFraxinusEBUSSimulatorImplWidget.h
    cxFraxinusRobotWidget.h
    cxFraxinusMDTWidget.h
    cxViewSelectionWidget.h
    cxFraxinusSettingKeys.h
    cxFraxinusVideoGeneratorWidget.h
    cxFraxinusVideoRecorderWidget.h
    cxTumorInformationWidget.h
)

# Qt Designer files which should be processed by Qts uic
set(PLUGIN_UI_FORMS
)

# QRC Files which should be compiled into the plugin
set(PLUGIN_resources
)


#Compute the plugin dependencies
ctkFunctionGetTargetLibraries(PLUGIN_target_libraries)
set(PLUGIN_target_libraries 
    ${PLUGIN_target_libraries}   
    cxGUIExtenderService
    cxPluginUtilities
    Qt5::Widgets
    #FAST
    cxResourceVisualization #todo: remove (for VisServices, for FilterSetupWidget)
    cxGui #todo: remove (for FilterSetupWidget)
    cxResourceWidgets
    cxResource #todo: remove?
    cxResourceFilter
    org_custusx_filter_routetotarget
    org_custusx_virtualbronchoscopy
    org_custusx_registration
    org_custusx_registration_method_bronchoscopy
    org_custusx_bronchoscopynavigation
    org_custusx_acquisition
    cxLogicManager
    cxGrabber
    org_custusx_core_video
    )

#if(CX_LINUX)
#  set(PLUGIN_target_libraries
#    ${PLUGIN_target_libraries}
#    FAST
#    org_custusx_filter_airways
#    )
#endif()

set(PLUGIN_OUTPUT_DIR "")
if(CX_WINDOWS)
    #on windows we want dlls to be placed with the executables
    set(PLUGIN_OUTPUT_DIR "../")
endif(CX_WINDOWS)

ctkMacroBuildPlugin(
  NAME ${PROJECT_NAME}
  EXPORT_DIRECTIVE ${PLUGIN_export_directive}
  SRCS ${PLUGIN_SRCS} ${PLUGIN_MOC_SRCS}
  MOC_SRCS ${PLUGIN_MOC_SRCS}
  UI_FORMS ${PLUGIN_UI_FORMS}
  RESOURCES ${PLUGIN_resources}
  TARGET_LIBRARIES ${PLUGIN_target_libraries}
  OUTPUT_DIR ${PLUGIN_OUTPUT_DIR}
  ${CX_CTK_PLUGIN_NO_INSTALL}
)

target_include_directories(${PROJECT_NAME}
    PUBLIC
    .
    ${CMAKE_CURRENT_BINARY_DIR}
)


add_subdirectory(testing)

