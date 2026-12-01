# Distributed under the RareVoyager / csylar project.
# Findhiredis-vip.cmake - Locate the hiredis-vip library and headers.
#
# Imported Targets:
#   hiredis-vip::hiredis-vip
#
# Result Variables:
#   hiredis-vip_FOUND / HIREDIS_VIP_FOUND
#   HIREDIS_VIP_INCLUDE_DIRS
#   HIREDIS_VIP_LIBRARIES
#   HIREDIS_VIP_VERSION

find_package(PkgConfig QUIET)
set(_pc_hv_inc_parent "")
if(PkgConfig_FOUND)
    pkg_check_modules(PC_HIREDIS_VIP QUIET hiredis_vip hiredis-vip)
    if(PC_HIREDIS_VIP_INCLUDEDIR)
        get_filename_component(_pc_hv_inc_parent "${PC_HIREDIS_VIP_INCLUDEDIR}" DIRECTORY)
    endif()
endif()

find_path(HIREDIS_VIP_INCLUDE_DIR
    NAMES
        hiredis-vip/hiredis.h
        hiredis-vip/hircluster.h
    HINTS
        ${HIREDIS_VIP_ROOT}
        $ENV{HIREDIS_VIP_ROOT}
        ${_pc_hv_inc_parent}
        ${PC_HIREDIS_VIP_PREFIX}
    PATHS
        /usr/local
        /usr
    PATH_SUFFIXES
        include
)
unset(_pc_hv_inc_parent)

find_library(HIREDIS_VIP_LIBRARY
    NAMES
        hiredis_vip
        hiredis-vip
    HINTS
        ${HIREDIS_VIP_ROOT}
        $ENV{HIREDIS_VIP_ROOT}
        ${PC_HIREDIS_VIP_LIBDIR}
        ${PC_HIREDIS_VIP_LIBRARY_DIRS}
    PATHS
        /usr/local
        /usr
    PATH_SUFFIXES
        lib
        lib64
        lib/x86_64-linux-gnu
        lib/aarch64-linux-gnu
)

# Extract version from hiredis-vip/hircluster.h if available
set(HIREDIS_VIP_VERSION "")
if(HIREDIS_VIP_INCLUDE_DIR AND EXISTS "${HIREDIS_VIP_INCLUDE_DIR}/hiredis-vip/hircluster.h")
    file(STRINGS "${HIREDIS_VIP_INCLUDE_DIR}/hiredis-vip/hircluster.h" _hiredis_vip_ver_lines
        REGEX "^[ \t]*#[ \t]*define[ \t]+HIREDIS_VIP_(MAJOR|MINOR|PATCH)[ \t]+[0-9]+")
    set(_hv_major "")
    set(_hv_minor "")
    set(_hv_patch "")
    foreach(_line IN LISTS _hiredis_vip_ver_lines)
        if(_line MATCHES "HIREDIS_VIP_MAJOR[ \t]+([0-9]+)")
            set(_hv_major "${CMAKE_MATCH_1}")
        elseif(_line MATCHES "HIREDIS_VIP_MINOR[ \t]+([0-9]+)")
            set(_hv_minor "${CMAKE_MATCH_1}")
        elseif(_line MATCHES "HIREDIS_VIP_PATCH[ \t]+([0-9]+)")
            set(_hv_patch "${CMAKE_MATCH_1}")
        endif()
    endforeach()
    if(NOT _hv_major STREQUAL "" AND NOT _hv_minor STREQUAL "" AND NOT _hv_patch STREQUAL "")
        set(HIREDIS_VIP_VERSION "${_hv_major}.${_hv_minor}.${_hv_patch}")
    endif()
    unset(_hiredis_vip_ver_lines)
    unset(_hv_major)
    unset(_hv_minor)
    unset(_hv_patch)
elseif(PC_HIREDIS_VIP_VERSION)
    set(HIREDIS_VIP_VERSION "${PC_HIREDIS_VIP_VERSION}")
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(hiredis-vip
    REQUIRED_VARS
        HIREDIS_VIP_LIBRARY
        HIREDIS_VIP_INCLUDE_DIR
    VERSION_VAR
        HIREDIS_VIP_VERSION
)

if(hiredis-vip_FOUND)
    set(HIREDIS_VIP_FOUND TRUE)
    set(HIREDIS_VIP_INCLUDE_DIRS "${HIREDIS_VIP_INCLUDE_DIR}")
    set(HIREDIS_VIP_LIBRARIES "${HIREDIS_VIP_LIBRARY}")

    if(NOT TARGET hiredis-vip::hiredis-vip)
        add_library(hiredis-vip::hiredis-vip UNKNOWN IMPORTED)
        set_target_properties(hiredis-vip::hiredis-vip PROPERTIES
            IMPORTED_LOCATION "${HIREDIS_VIP_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${HIREDIS_VIP_INCLUDE_DIR}"
        )
        if(UNIX AND NOT APPLE AND HIREDIS_VIP_LIBRARY MATCHES "\\.so(\\.[0-9]+)*$")
            get_filename_component(_hiredis_vip_lib_dir "${HIREDIS_VIP_LIBRARY}" DIRECTORY)
            set_property(TARGET hiredis-vip::hiredis-vip APPEND PROPERTY
                INTERFACE_LINK_OPTIONS "-Wl,-rpath,${_hiredis_vip_lib_dir}")
            unset(_hiredis_vip_lib_dir)
        endif()
    endif()
endif()

mark_as_advanced(HIREDIS_VIP_INCLUDE_DIR HIREDIS_VIP_LIBRARY)
