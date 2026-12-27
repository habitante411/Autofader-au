# Letra Inter dentro del plugin (licencia OFL en fonts/). Uso: include(.../shared/Look.cmake) y enlazar LookFonts.
if(NOT TARGET LookFonts)
    juce_add_binary_data(LookFonts HEADER_NAME "LookFonts.h" NAMESPACE lookfonts
        SOURCES ${CMAKE_CURRENT_LIST_DIR}/fonts/Inter-Medium.ttf ${CMAKE_CURRENT_LIST_DIR}/fonts/Inter-SemiBold.ttf)
    set_target_properties(LookFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
endif()
