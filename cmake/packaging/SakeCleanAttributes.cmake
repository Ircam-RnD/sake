# Removes the extended attributes of the files to package (macOS), so that the package does not contain AppleDouble
# files (._*): run by CPack before it builds the packages (CPACK_PRE_BUILD_SCRIPTS)
if(APPLE AND CPACK_TEMPORARY_INSTALL_DIRECTORY)
    execute_process(COMMAND xattr -cr "${CPACK_TEMPORARY_INSTALL_DIRECTORY}")
endif()
