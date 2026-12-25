file(SHA256 "${libdir}/libzmq.so.5" digest)
file(WRITE "${libdir}/ibcs-libzmq.sha256" "${digest}\n")
