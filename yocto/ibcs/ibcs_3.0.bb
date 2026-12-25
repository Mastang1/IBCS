SUMMARY = "IBCS V3 shared library and examples"
LICENSE = "CLOSED & MPL-2.0 & MIT"
LIC_FILES_CHKSUM = "file://third_party/licenses/libzmq.LICENSE;md5=9741c346eef56131163e13b9db1241b3 \
                    file://third_party/licenses/cppzmq.LICENSE;md5=db174eaf7b55a34a7c89551197f66e94"
SRC_URI = "file://${BP}.tar.gz"

inherit cmake

EXTRA_OECMAKE += "-DIBCS_DEPS_PREFIX:STRING= -DCMAKE_SKIP_RPATH=ON"
CXXFLAGS:append = " -fmacro-prefix-map=${B}/_deps=./_deps"

do_compile:append() {
    for name in rpc_client rpc_server stream_tx stream_rx; do
        ${CC} ${CPPFLAGS} ${CFLAGS} -std=c11 -I${S}/include ${S}/sdk/examples/$name.c \
            ${LDFLAGS} -L${B} -libcs_v3 -Wl,-rpath-link,${B}/_deps/prefix/lib -o ${B}/ibcs_$name
    done
}

do_install:append() {
    # Upstream installs the library and its CMake export under lib/.
    if [ "${baselib}" != "lib" ]; then
        mv ${D}${prefix}/lib ${D}${libdir}
        sed -i "s|/lib/libibcs_v3.so|/${baselib}/libibcs_v3.so|g" ${D}${libdir}/cmake/IBCS/IBCSTargets-*.cmake
    fi
    cp -P ${B}/_deps/prefix/lib/libzmq.so.5* ${D}${libdir}/
    install -Dm755 -t ${D}${bindir} ${B}/ibcs_*
}

# libibcs_v3.so is a runtime ELF, not a development symlink.
FILES_SOLIBSDEV = ""
FILES:${PN} += "${libdir}/libibcs_v3.so"
PACKAGES =+ "${PN}-examples"
FILES:${PN}-examples = "${bindir}/ibcs_*"
