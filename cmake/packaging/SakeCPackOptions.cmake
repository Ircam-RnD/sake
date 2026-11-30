# Options of CPack read when the packages are built (CPACK_PROJECT_CONFIG_FILE), rather than when the project is
# configured: the release workflow gives the identity of its installer certificate to cpack only (macOS), so that the
# packages are signed (they are not signed without it)
if(CPACK_GENERATOR STREQUAL "productbuild" AND DEFINED ENV{SAKE_INSTALLER_IDENTITY})
    set(CPACK_PRODUCTBUILD_IDENTITY_NAME "$ENV{SAKE_INSTALLER_IDENTITY}")
    set(CPACK_PKGBUILD_IDENTITY_NAME "$ENV{SAKE_INSTALLER_IDENTITY}")
endif()
