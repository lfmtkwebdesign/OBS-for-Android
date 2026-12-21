target_sources(
  obs-studio
  PRIVATE
    oauth/Auth.cpp
    oauth/Auth.hpp
    oauth/AuthListener.cpp
    oauth/AuthListener.hpp
    oauth/OAuth.cpp
    oauth/OAuth.hpp
    oauth/RestreamOAuth.cpp
    oauth/RestreamOAuth.hpp
    docks/RestreamChatDock.cpp
    docks/RestreamChatDock.hpp
)

if(OS_ANDROID)
  # Qt's OpenSSL TLS backend dlopen()s libssl_3.so / libcrypto_3.so on Android.
  # The Android deps ship OpenSSL as static archives, so repackage them as the
  # shared libraries Qt expects.
  find_package(OpenSSL REQUIRED CONFIG)

  get_target_property(_restream_crypto_lib OpenSSL::Crypto IMPORTED_LOCATION)
  if(NOT _restream_crypto_lib)
    get_target_property(_restream_crypto_lib OpenSSL::Crypto IMPORTED_IMPLIB)
  endif()
  get_target_property(_restream_ssl_lib OpenSSL::SSL IMPORTED_LOCATION)
  if(NOT _restream_ssl_lib)
    get_target_property(_restream_ssl_lib OpenSSL::SSL IMPORTED_IMPLIB)
  endif()

  add_library(restream-crypto SHARED oauth/openssl-shim.c)
  target_link_libraries(restream-crypto PRIVATE "-Wl,--whole-archive" "${_restream_crypto_lib}" "-Wl,--no-whole-archive")
  set_target_properties(restream-crypto PROPERTIES OUTPUT_NAME "crypto_3")

  add_library(restream-ssl SHARED oauth/openssl-shim.c)
  target_link_libraries(restream-ssl PRIVATE "-Wl,--whole-archive" "${_restream_ssl_lib}" "-Wl,--no-whole-archive" restream-crypto)
  set_target_properties(restream-ssl PROPERTIES OUTPUT_NAME "ssl_3")

  find_package(ZLIB QUIET)
  if(ZLIB_FOUND)
    target_link_libraries(restream-crypto PRIVATE ZLIB::ZLIB)
    target_link_libraries(restream-ssl PRIVATE ZLIB::ZLIB)
  endif()
endif()
