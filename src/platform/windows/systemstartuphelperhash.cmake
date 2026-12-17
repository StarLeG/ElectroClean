# SPDX-License-Identifier: GPL-3.0-or-later

file(SHA256 "${HELPER}" helperSha256)
get_filename_component(outputDirectory "${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${outputDirectory}")
configure_file("${CMAKE_CURRENT_LIST_DIR}/systemstartuphelperhash.h.in" "${OUTPUT}" @ONLY)
