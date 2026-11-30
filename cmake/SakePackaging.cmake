# The installers of Sake (CPack): a package (productbuild) that installs Sake.app in /Applications on macOS, an MSI
# package (WiX) that installs Sake in Program Files on Windows, and a Debian package and an archive that install Sake in
# /opt/Sake on Linux. The application contains the command line, the extension of Claude Desktop, the documentation
# shipped with it, and the licenses. The signature of the application and of the packages is done by the release
# workflow (.github/workflows/release.yml) with the certificates of its secrets.

set(CPACK_PACKAGE_NAME "Sake")
set(CPACK_PACKAGE_VENDOR "Ircam")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Local documentation server for language models (MCP)")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/Ircam-RnD/sake")
set(CPACK_PACKAGE_CONTACT "Ircam")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Sake")
set(CPACK_RESOURCE_FILE_LICENSE ${SAKE_LICENSES_DIR}/LICENSE.txt)
set(CPACK_PACKAGE_EXECUTABLES "Sake" "Sake")
# Only the files of Sake are packaged (the dependencies, such as llama.cpp, have their own install rules)
set(CPACK_COMPONENTS_ALL Sake)
set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)
set(CPACK_DEB_COMPONENT_INSTALL ON)
set(CPACK_COMPONENTS_GROUPING ALL_COMPONENTS_IN_ONE)

if(APPLE)
    set(CPACK_SYSTEM_NAME "macOS")
    install(TARGETS Sake BUNDLE DESTINATION . COMPONENT Sake)
    set(CPACK_GENERATOR "productbuild")
    set(CPACK_PRE_BUILD_SCRIPTS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/packaging/SakeCleanAttributes.cmake)
    set(CPACK_PACKAGING_INSTALL_PREFIX "/Applications")
    set(CPACK_PRODUCTBUILD_IDENTIFIER "fr.ircam.sake")
    set(CPACK_PRODUCTBUILD_DOMAINS ON)
    set(CPACK_PRODUCTBUILD_DOMAINS_USER OFF)
    set(CPACK_PRODUCTBUILD_DOMAINS_ROOT ON)
    # The identity of the installer certificate of the release workflow (SAKE_INSTALLER_IDENTITY), read by cpack
    set(CPACK_PROJECT_CONFIG_FILE ${CMAKE_CURRENT_SOURCE_DIR}/cmake/packaging/SakeCPackOptions.cmake)
elseif(WIN32)
    set(CPACK_SYSTEM_NAME "Windows")
    # JUCE adds the icon to the resource files of the target, whereas the icon is embedded in the executable (resource
    # script): the property is cleared so that install() does not expect a destination for it
    set_property(TARGET Sake PROPERTY RESOURCE)
    install(TARGETS Sake sake-cli RUNTIME DESTINATION . COMPONENT Sake)
    install(FILES ${SAKE_MCPB_FILE} DESTINATION . COMPONENT Sake)
    install(DIRECTORY ${SAKE_COLLECTIONS_DIR}/ DESTINATION Collections COMPONENT Sake)
    install(DIRECTORY ${SAKE_LICENSES_DIR}/ DESTINATION Licenses COMPONENT Sake)
    # Windows Installer (MSI), with the WiX Toolset: the upgrade code identifies Sake across the versions, so that a new
    # version replaces the previous one
    set(CPACK_GENERATOR "WIX")
    set(CPACK_WIX_UPGRADE_GUID "6B3E1C1A-5D0A-4E43-9C9B-3F2A8E5B7D41")
    set(CPACK_WIX_PROGRAM_MENU_FOLDER "Sake")
    set(CPACK_WIX_PROPERTY_ARPURLINFOABOUT ${CPACK_PACKAGE_HOMEPAGE_URL})
else()
    set(CPACK_SYSTEM_NAME "Linux")
    install(TARGETS Sake sake-cli RUNTIME DESTINATION . COMPONENT Sake)
    install(FILES ${SAKE_MCPB_FILE} DESTINATION . COMPONENT Sake)
    install(DIRECTORY ${SAKE_COLLECTIONS_DIR}/ DESTINATION Collections COMPONENT Sake)
    install(DIRECTORY ${SAKE_LICENSES_DIR}/ DESTINATION Licenses COMPONENT Sake)
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/cmake/packaging/sake.desktop DESTINATION . COMPONENT Sake)
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/resources/icon-512.png DESTINATION . RENAME sake.png COMPONENT Sake)
    set(CPACK_GENERATOR "DEB;TGZ")
    set(CPACK_STRIP_FILES ON)
    set(CPACK_PACKAGING_INSTALL_PREFIX "/opt/Sake")
    set(CPACK_DEBIAN_PACKAGE_NAME "sake")
    set(CPACK_DEBIAN_FILE_NAME "Sake-Linux.deb")
    set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${CMAKE_CURRENT_SOURCE_DIR}/cmake/packaging/postinst;${CMAKE_CURRENT_SOURCE_DIR}/cmake/packaging/prerm")
    set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION ON)
endif()

# The names of the installers do not contain the version (Sake-macOS.pkg, Sake-Windows.msi, Sake-Linux.deb, and
# Sake-Linux.tar.gz), like Partiels, so that the links of the website and of the release notes
# (releases/latest/download/<name>) do not change from one release to the next
set(CPACK_PACKAGE_FILE_NAME "Sake-${CPACK_SYSTEM_NAME}")

include(CPack)
