#
# Copyright (c) 2026 Telink Semiconductor
#
# SPDX-License-Identifier: Apache-2.0
#

if (CONFIG_M24SR)

zephyr_library()

zephyr_include_directories(
	${CMAKE_CURRENT_SOURCE_DIR}/inc
)

zephyr_library_sources(
	${CMAKE_CURRENT_SOURCE_DIR}/../m24sr.c
	${CMAKE_CURRENT_SOURCE_DIR}/src/m24sr_nfc_io.c
	${CMAKE_CURRENT_SOURCE_DIR}/src/m24sr_mbox.c
)

zephyr_library_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

zephyr_library_link_libraries_ifdef(CONFIG_MBEDTLS mbedTLS)

endif() # CONFIG_M24SR
