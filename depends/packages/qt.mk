package=qt
$(package)_version=6.12.1
$(package)_download_path=https://download.qt.io/official_releases/qt/6.12/$($(package)_version)/submodules
$(package)_suffix=everywhere-src-$($(package)_version).tar.xz
$(package)_file_name=qtbase-$($(package)_suffix)
$(package)_sha256_hash=cd837bb9fd631e20439a04eaa0c2f252f19ad92fdf5adf10229d0fbc2fab2d53

# Keep dependencies compatible with packages currently present in this repo.
$(package)_darwin_dependencies=openssl zlib native_qt native_flex native_html5lib
$(package)_mingw32_dependencies=openssl zlib native_qt native_flex native_html5lib
$(package)_linux_dependencies=openssl zlib native_flex native_html5lib dbus nspr nss mesa_headers glproto libglvnd freetype fontconfig libX11 libxcb libxkbcommon libxcb_util libxcb_util_render libxcb_util_keysyms libxcb_util_image libxcb_util_wm libxcb_util_cursor

$(package)_patches += rcc_hardcode_timestamp.patch
$(package)_patches += root_CMakeLists.txt
$(package)_patches += windows_func_fix.patch
$(package)_patches += mingw_thread_power_throttling.patch
$(package)_patches += mingw_network_compat.patch
$(package)_patches += mingw_qtwebengine_default_crt.patch
$(package)_patches += libxau-fix.patch
$(package)_patches += toolchain.cmake
$(package)_patches += fix_static_qt_darwin_camera_permissions.patch
#$(package)_patches += fix-static-fontconfig-static-linking.patch

$(package)_qtsvg_file_name=qtsvg-$($(package)_suffix)
$(package)_qtsvg_sha256_hash=6a7157a9a0556a129ae6582c7fbe57a0d6c0b83083cfcbd38d5d4a93b30c46e1

$(package)_qtwebsockets_file_name=qtwebsockets-$($(package)_suffix)
$(package)_qtwebsockets_sha256_hash=a8d91e4649b22e9f606eb1f363a10f77ac82d1c22945d5ff3c88a8f7410a0d8e

$(package)_qtshadertools_file_name=qtshadertools-$($(package)_suffix)
$(package)_qtshadertools_sha256_hash=f8c5b9c91eca0927198918c537d1b4d515f96dc9a3b178a88a1ff1d2f85c7877

$(package)_qtdeclarative_file_name=qtdeclarative-$($(package)_suffix)
$(package)_qtdeclarative_sha256_hash=91853e52d7ba958bfd85ea46b5efcf4a3b28b02e7bcd0e7c97a7b797ed6d1ecc

ifeq ($(QT_SKIP_WEBENGINE)$(QT_SKIP_QTDECLARATIVE),11)
$(package)_qt_submodules=qtbase;qtsvg;qtwebsockets
else ifeq ($(QT_SKIP_WEBENGINE),1)
$(package)_qt_submodules=qtbase;qtsvg;qtshadertools;qtdeclarative;qtwebsockets
else
$(package)_qt_submodules=qtbase;qtsvg;qtshadertools;qtdeclarative;qtwebsockets;qtwebengine
$(package)_qtwebengine_download_path=https://download.qt.io/official_releases/qtwebengine/6.140/6.140.1/src
$(package)_qtwebengine_file_name=qtwebengine-everywhere-src-6.140.1.tar.xz
$(package)_qtwebengine_sha256_hash=41178e50c07c5c2d33e6852b7eca50a45124a492872fc0cad6ad056cb4e6f9d3
endif

$(package)_extra_sources += $($(package)_qtsvg_file_name)
$(package)_extra_sources += $($(package)_qtwebsockets_file_name)
ifneq ($(QT_SKIP_QTDECLARATIVE),1)
$(package)_extra_sources += $($(package)_qtshadertools_file_name)
$(package)_extra_sources += $($(package)_qtdeclarative_file_name)
endif
ifneq ($(QT_SKIP_WEBENGINE),1)
$(package)_extra_sources += $($(package)_qtwebengine_file_name)
endif

define $(package)_set_vars
$(package)_cmake_system_linux=Linux
$(package)_cmake_system_mingw32=Windows
$(package)_cmake_system_darwin=Darwin

$(package)_config_opts += -DBUILD_SHARED_LIBS=ON
$(package)_config_opts += -DCMAKE_INSTALL_PREFIX=$(host_prefix)
$(package)_config_opts += -DINSTALL_LIBEXECDIR=$(build_prefix)/bin
$(package)_config_opts += -DQT_BUILD_EXAMPLES=FALSE
$(package)_config_opts += -DQT_BUILD_TESTS=FALSE
$(package)_config_opts += -DQT_BUILD_QMLDEVTOOLS=OFF
$(package)_config_opts += -DQT_GENERATE_SBOM=OFF
$(package)_config_opts += -DQT_FEATURE_cups=OFF
$(package)_config_opts += -DQT_FEATURE_qmake=OFF
$(package)_config_opts += -DQT_FEATURE_egl=OFF
$(package)_config_opts += -DQT_FEATURE_egl_x11=OFF
$(package)_config_opts += -DQT_FEATURE_xcb_egl_plugin=OFF
$(package)_config_opts += -DQT_FEATURE_xcb_glx_plugin=OFF
$(package)_config_opts += -DQT_FEATURE_eglfs=OFF
$(package)_config_opts += -DQT_FEATURE_evdev=OFF
$(package)_config_opts += -DQT_FEATURE_gif=OFF
$(package)_config_opts += -DQT_FEATURE_glib=OFF
$(package)_config_opts += -DQT_FEATURE_icu=OFF
$(package)_config_opts += -DQT_FEATURE_ico=OFF
$(package)_config_opts += -DQT_FEATURE_kms=OFF
$(package)_config_opts += -DQT_FEATURE_linuxfb=OFF
$(package)_config_opts += -DQT_FEATURE_libudev=OFF
$(package)_config_opts += -DQT_FEATURE_mtdev=OFF
$(package)_config_opts += $(if $(filter 1,$(QT_DISABLE_OPENSSL)),-DQT_FEATURE_openssl=OFF,-DQT_FEATURE_openssl=ON)
$(package)_config_opts += $(if $(filter 1,$(QT_DISABLE_OPENSSL)),-DQT_FEATURE_openssl_linked=OFF,-DQT_FEATURE_openssl_linked=ON)
$(package)_config_opts += -DQT_FEATURE_openvg=OFF
$(package)_config_opts += -DQT_FEATURE_permissions=ON
$(package)_config_opts += -DQT_FEATURE_reduce_relocations=OFF
$(package)_config_opts += -DQT_FEATURE_schannel=OFF
$(package)_config_opts += -DQT_FEATURE_sctp=OFF
$(package)_config_opts += -DQT_FEATURE_securetransport=OFF
$(package)_config_opts += -DQT_FEATURE_system_proxies=OFF
$(package)_config_opts += -DQT_FEATURE_use_gold_linker_alias=OFF
$(package)_config_opts += -DQT_FEATURE_zstd=OFF
$(package)_config_opts += -DQT_FEATURE_pkg_config=ON
$(package)_config_opts += -DPython3_EXECUTABLE=$(host_prefix)/native/bin/python3
$(package)_config_opts += -DFEATURE_webengine_jumbo_build=8
$(package)_config_opts += -DQT_FEATURE_system_png=OFF
$(package)_config_opts += -DQT_FEATURE_system_pcre2=OFF
$(package)_config_opts += -DQT_FEATURE_system_harfbuzz=OFF
$(package)_config_opts += -DQT_FEATURE_system_zlib=OFF
$(package)_config_opts += -DQT_FEATURE_colordialog=OFF
$(package)_config_opts += -DQT_FEATURE_dial=OFF
$(package)_config_opts += -DQT_FEATURE_fontcombobox=OFF
$(package)_config_opts += -DQT_FEATURE_image_heuristic_mask=OFF
$(package)_config_opts += -DQT_FEATURE_keysequenceedit=OFF
$(package)_config_opts += -DQT_FEATURE_lcdnumber=OFF
$(package)_config_opts += -DQT_FEATURE_networkdiskcache=OFF
$(package)_config_opts += -DQT_FEATURE_pdf=OFF
$(package)_config_opts += -DQT_FEATURE_printdialog=OFF
$(package)_config_opts += -DQT_FEATURE_printer=OFF
$(package)_config_opts += -DQT_FEATURE_printpreviewdialog=OFF
$(package)_config_opts += -DQT_FEATURE_printpreviewwidget=OFF
$(package)_config_opts += -DQT_FEATURE_printsupport=OFF
$(package)_config_opts += -DQT_FEATURE_sessionmanager=OFF
$(package)_config_opts += -DQT_FEATURE_spatialaudio=OFF
$(package)_config_opts += -DQT_FEATURE_sql=OFF
$(package)_config_opts += -DQT_FEATURE_syntaxhighlighter=OFF
$(package)_config_opts += -DQT_FEATURE_tabletevent=OFF
$(package)_config_opts += -DQT_FEATURE_textmarkdownwriter=OFF
$(package)_config_opts += -DQT_FEATURE_textodfwriter=OFF
$(package)_config_opts += -DQT_FEATURE_topleveldomain=OFF
$(package)_config_opts += -DQT_FEATURE_undocommand=OFF
$(package)_config_opts += -DQT_FEATURE_undogroup=OFF
$(package)_config_opts += -DQT_FEATURE_undostack=OFF
$(package)_config_opts += -DQT_FEATURE_undoview=OFF
$(package)_config_opts += -DQT_FEATURE_vnc=OFF

$(package)_config_opts_linux += -DQT_QMAKE_TARGET_MKSPEC=linux-g++
$(package)_config_opts_linux += -DQT_FEATURE_xcb=ON
$(package)_config_opts_linux += -DQT_FEATURE_xcb_xlib=ON
$(package)_config_opts_linux += -DQT_FEATURE_xlib=ON
$(package)_config_opts_linux += -DQT_FEATURE_xkbcommon=ON
$(package)_config_opts_linux += -DQT_FEATURE_xkbcommon_x11=ON
$(package)_config_opts_linux += -DQT_FEATURE_freetype=ON
$(package)_config_opts_linux += -DQT_FEATURE_system_freetype=ON
$(package)_config_opts_linux += -DQT_FEATURE_fontconfig=ON
$(package)_config_opts_linux += -DINPUT_opengl=desktop
$(package)_config_opts_linux += -DQT_FEATURE_opengl=ON
$(package)_config_opts_linux += -DQT_FEATURE_opengles2=OFF
$(package)_config_opts_linux += -DQT_FEATURE_opengles3=OFF
$(package)_config_opts_linux += -DQT_FEATURE_opengles31=OFF
$(package)_config_opts_linux += -DQT_FEATURE_opengles32=OFF
$(package)_config_opts_linux += -DQT_FEATURE_opengl_desktop=ON
$(package)_config_opts_linux += -DQT_FEATURE_vulkan=OFF
$(package)_config_opts_linux += -DQT_FEATURE_backtrace=OFF
$(package)_config_opts_linux += -DQT_FEATURE_dbus=ON
$(package)_config_opts_linux += -DQT_FEATURE_dbus_linked=ON
$(package)_config_opts_linux += -DQT_FEATURE_wayland_client=OFF
$(package)_config_opts_linux += -DQT_FEATURE_wayland_server=OFF
$(package)_config_opts_linux += -DBUILD_WITH_PCH=OFF

$(package)_config_opts_mingw32 += -DQT_QMAKE_TARGET_MKSPEC=win32-g++
$(package)_config_opts_mingw32 += -DQT_HOST_PATH=$(build_prefix)/qt-host
$(package)_config_opts_mingw32 += -DQT_HOST_PATH_CMAKE_DIR=$(build_prefix)/qt-host/lib/cmake
$(package)_config_opts_mingw32 += -DCMAKE_TOOLCHAIN_FILE=toolchain.cmake
$(package)_config_opts_mingw32 += -DGn_EXECUTABLE=$(build_prefix)/qt-host/bin/gn
$(package)_config_opts_mingw32 += -DINPUT_opengl=desktop
$(package)_config_opts_mingw32 += -DQT_FEATURE_opengl=ON
$(package)_config_opts_mingw32 += -DQT_FEATURE_opengles2=OFF
$(package)_config_opts_mingw32 += -DQT_FEATURE_opengles3=OFF
$(package)_config_opts_mingw32 += -DQT_FEATURE_opengles31=OFF
$(package)_config_opts_mingw32 += -DQT_FEATURE_opengles32=OFF
$(package)_config_opts_mingw32 += -DQT_FEATURE_opengl_desktop=ON
$(package)_config_opts_mingw32 += -DQT_FEATURE_dbus=OFF
$(package)_config_opts_mingw32 += -DQT_FEATURE_freetype=OFF
$(package)_config_opts_mingw32 += -DQT_FEATURE_ffmpeg=OFF
$(package)_config_opts_mingw32 += -DQT_FEATURE_wmf=ON
$(package)_config_opts_mingw32 += -DFEATURE_intelcet=OFF
$(package)_config_opts_mingw32 += -DBUILD_WITH_PCH=ON

$(package)_config_opts_darwin += -DQT_QMAKE_TARGET_MKSPEC=macx-clang
$(package)_config_opts_darwin += -DQT_HOST_PATH=$(build_prefix)/qt-host
$(package)_config_opts_darwin += -DQT_HOST_PATH_CMAKE_DIR=$(build_prefix)/qt-host/lib/cmake
$(package)_config_opts_darwin += -DCMAKE_TOOLCHAIN_FILE=toolchain.cmake
$(package)_config_opts_darwin += -DQT_FEATURE_accessibility=OFF
$(package)_config_opts_darwin += -DQT_FEATURE_dbus=OFF
$(package)_config_opts_darwin += -DQT_FEATURE_freetype=OFF
$(package)_config_opts_darwin += -DQT_FEATURE_ffmpeg=OFF
$(package)_config_opts_darwin += -DBUILD_WITH_PCH=OFF
$(package)_config_opts_darwin += '-DQT_QMAKE_DEVICE_OPTIONS=MAC_SDK_PATH=$(host_prefix)/native/SDK;MAC_SDK_VERSION=$(OSX_SDK_VERSION);CROSS_COMPILE=$(host)-;MAC_TARGET=$(host);XCODE_VERSION=$(XCODE_VERSION)'
$(package)_config_opts_darwin += -DQT_NO_APPLE_SDK_AND_XCODE_CHECK=ON
$(package)_config_opts_darwin += -DQT_FEATURE_appstore_compliant=ON

$(package)_config_opts += -G Ninja

$(package)_openssl_flags_$(host_os)="-lssl -lcrypto -lpthread -ldl"
$(package)_openssl_flags_mingw32="-lssl -lcrypto -lws2_32"

endef

define $(package)_fetch_cmds
$(call fetch_file,$(package),$($(package)_download_path),$($(package)_download_file),$($(package)_file_name),$($(package)_sha256_hash)) && \
$(call fetch_file,$(package),$($(package)_download_path),$($(package)_qtsvg_file_name),$($(package)_qtsvg_file_name),$($(package)_qtsvg_sha256_hash)) && \
$(call fetch_file,$(package),$($(package)_download_path),$($(package)_qtwebsockets_file_name),$($(package)_qtwebsockets_file_name),$($(package)_qtwebsockets_sha256_hash)) && \
$(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,$(call fetch_file,$(package),$($(package)_download_path),$($(package)_qtshadertools_file_name),$($(package)_qtshadertools_file_name),$($(package)_qtshadertools_sha256_hash))) && \
$(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,$(call fetch_file,$(package),$($(package)_download_path),$($(package)_qtdeclarative_file_name),$($(package)_qtdeclarative_file_name),$($(package)_qtdeclarative_sha256_hash))) && \
$(if $(filter 1,$(QT_SKIP_WEBENGINE)),true,$(call fetch_file,$(package),$($(package)_qtwebengine_download_path),$($(package)_qtwebengine_file_name),$($(package)_qtwebengine_file_name),$($(package)_qtwebengine_sha256_hash)))
endef

define $(package)_extract_cmds
  mkdir -p $($(package)_extract_dir) && \
  echo "$($(package)_sha256_hash)  $($(package)_source)" > $($(package)_extract_dir)/.$($(package)_file_name).hash && \
  echo "$($(package)_qtsvg_sha256_hash)  $($(package)_source_dir)/$($(package)_qtsvg_file_name)" >> $($(package)_extract_dir)/.$($(package)_file_name).hash && \
  echo "$($(package)_qtwebsockets_sha256_hash)  $($(package)_source_dir)/$($(package)_qtwebsockets_file_name)" >> $($(package)_extract_dir)/.$($(package)_file_name).hash && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,echo "$($(package)_qtshadertools_sha256_hash)  $($(package)_source_dir)/$($(package)_qtshadertools_file_name)" >> $($(package)_extract_dir)/.$($(package)_file_name).hash) && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,echo "$($(package)_qtdeclarative_sha256_hash)  $($(package)_source_dir)/$($(package)_qtdeclarative_file_name)" >> $($(package)_extract_dir)/.$($(package)_file_name).hash) && \
  $(if $(filter 1,$(QT_SKIP_WEBENGINE)),true,echo "$($(package)_qtwebengine_sha256_hash)  $($(package)_source_dir)/$($(package)_qtwebengine_file_name)" >> $($(package)_extract_dir)/.$($(package)_file_name).hash) && \
  $(build_SHA256SUM) -c $($(package)_extract_dir)/.$($(package)_file_name).hash && \
  mkdir qtbase && \
  $(build_TAR) --no-same-owner --strip-components=1 -xf $($(package)_source) -C qtbase && \
  mkdir qtsvg && \
  $(build_TAR) --no-same-owner --strip-components=1 -xf $($(package)_source_dir)/$($(package)_qtsvg_file_name) -C qtsvg && \
  mkdir qtwebsockets && \
  $(build_TAR) --no-same-owner --strip-components=1 -xf $($(package)_source_dir)/$($(package)_qtwebsockets_file_name) -C qtwebsockets && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,mkdir qtshadertools && $(build_TAR) --no-same-owner --strip-components=1 -xf $($(package)_source_dir)/$($(package)_qtshadertools_file_name) -C qtshadertools) && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,mkdir qtdeclarative && $(build_TAR) --no-same-owner --strip-components=1 -xf $($(package)_source_dir)/$($(package)_qtdeclarative_file_name) -C qtdeclarative) && \
  $(if $(filter 1,$(QT_SKIP_WEBENGINE)),true,mkdir qtwebengine && $(build_TAR) --no-same-owner --strip-components=1 -xf $($(package)_source_dir)/$($(package)_qtwebengine_file_name) -C qtwebengine)
endef

define $(package)_preprocess_cmds
  cp $($(package)_patch_dir)/root_CMakeLists.txt CMakeLists.txt && \
  sed -i 's|qtbase;qtsvg;qtshadertools;qtdeclarative;qtwebsockets;qtwebengine|$($(package)_qt_submodules)|' CMakeLists.txt && \
  patch -p1 -i $($(package)_patch_dir)/rcc_hardcode_timestamp.patch && \
  patch -p1 -i $($(package)_patch_dir)/windows_func_fix.patch && \
  cp $($(package)_patch_dir)/toolchain.cmake . && \
  patch -p1 -i $($(package)_patch_dir)/mingw_thread_power_throttling.patch && \
  patch -p1 -i $($(package)_patch_dir)/mingw_network_compat.patch && \
  sed -i -e 's|@cmake_system_name@|$($(package)_cmake_system_$(host_os))|' \
         -e 's|@target@|$(host)|' \
         -e 's|@host_prefix@|$(host_prefix)|' \
         -e 's|@cmake_c_flags@|$(darwin_CC)|' \
         -e 's|@cmake_cxx_flags@|$(darwin_CXX)|' \
         -e 's|@cmake_ld_flags@|$(darwin_LDFLAGS)|' \
         -e 's|@wmf_libs@|$(WMF_LIBS)|' \
      toolchain.cmake && \
  cd qtbase && \
  sed -i -e 's/qt_find_package(XKB 0.9.0 /qt_find_package(XKB 0.8.4 /' \
         -e 's/qt_find_package(XKB_COMMON_X11 0.9.0 /qt_find_package(XKB_COMMON_X11 0.8.4 /' src/gui/configure.cmake && \
  patch -p1 -i $($(package)_patch_dir)/libxau-fix.patch && \
  patch -p1 -i $($(package)_patch_dir)/fix_static_qt_darwin_camera_permissions.patch && \
  cd .. && \
  if [ "$(QT_SKIP_WEBENGINE)" != "1" ]; then \
    sed -i '/VERSION_VAR/,+1d' qtwebengine/cmake/FindGn.cmake; \
  fi && \
  if [ "$(host_os)" = "mingw32" ] && [ "$(QT_SKIP_WEBENGINE)" != "1" ]; then \
    patch_rc=0; \
    patch --batch --forward -p1 -i $($(package)_patch_dir)/mingw_qtwebengine_default_crt.patch || patch_rc=$$?; \
    if [ "$$patch_rc" -gt 1 ]; then \
      exit "$$patch_rc"; \
    fi; \
  fi
endef

define $(package)_config_cmds
  mkdir -p $(build_prefix)/qt-host $(build_prefix)/qt-host/bin $(build_prefix)/qt-host/lib/cmake && \
  mkdir -p $(host_prefix)/native/bin && \
  printf '%s\n' \
    '#!/usr/bin/env bash' \
    'set -e' \
    'PYTHONPATH_NATIVE=""' \
    'for d in "$(host_prefix)"/native/local/lib/python*/dist-packages "$(host_prefix)"/native/lib/python*/site-packages "$(host_prefix)"/native/lib/python*/dist-packages; do' \
    '  if [ -d "$$$$d" ]; then' \
    '    PYTHONPATH_NATIVE="$$$${PYTHONPATH_NATIVE}:$$$$d"' \
    '  fi' \
    'done' \
    'PYTHONPATH_NATIVE="$$$${PYTHONPATH_NATIVE#:}"' \
    'export PYTHONPATH="$$$${PYTHONPATH_NATIVE}:$$$${PYTHONPATH}"' \
    'exec /usr/bin/python3 "$$$$@"' \
    > $(host_prefix)/native/bin/python3 && \
  printf '%s\n' \
    '#!/usr/bin/env bash' \
    'set -euo pipefail' \
    'if [ -x "$(host_prefix)/native/bin/gn" ]; then' \
    '  exec "$(host_prefix)/native/bin/gn" "$$$$@"' \
    'fi' \
    'if [ -x /usr/local/bin/gn ]; then' \
    '  exec /usr/local/bin/gn "$$$$@"' \
    'fi' \
    'exec /usr/bin/gn "$$$$@"' \
    > $(build_prefix)/qt-host/bin/gn && \
  chmod +x $(build_prefix)/qt-host/bin/gn && \
  chmod +x $(host_prefix)/native/bin/python3 && \
  export OPENSSL_LIBS=${$(package)_openssl_flags_$(host_os)} && \
  export PATH="$(host_prefix)/native/bin:$(host_prefix)/bin:$${PATH}" && \
  export PYTHONPATH="$(host_prefix)/native/local/lib/python3.12/dist-packages:$(host_prefix)/native/lib/python3.12/site-packages:$${PYTHONPATH}" && \
  export CPATH="$(host_prefix)/include:$${CPATH}" && \
  export CFLAGS="-I$(host_prefix)/include $${CFLAGS}" && \
  export CXXFLAGS="-I$(host_prefix)/include $${CXXFLAGS}" && \
  export LDFLAGS="-L$(host_prefix)/lib $${LDFLAGS}" && \
  export CMAKE_PREFIX_PATH="$(host_prefix)" && \
  export CMAKE_INCLUDE_PATH="$(host_prefix)/include" && \
  export CMAKE_LIBRARY_PATH="$(host_prefix)/lib" && \
  export PKG_CONFIG_SYSROOT_DIR=/ && \
  export PKG_CONFIG_LIBDIR="$(host_prefix)/lib/pkgconfig" && \
  export QT_MAC_SDK_NO_VERSION_CHECK=1 && \
  cmake -S . -B . $($(package)_config_opts)
endef

define $(package)_build_cmds
  PYTHONPATH_NATIVE=""; \
  for d in "$(host_prefix)"/native/local/lib/python*/dist-packages "$(host_prefix)"/native/lib/python*/site-packages "$(host_prefix)"/native/lib/python*/dist-packages; do \
    if test -d "$$d"; then \
      PYTHONPATH_NATIVE="$${PYTHONPATH_NATIVE}:$$d"; \
    fi; \
  done && \
  PYTHONPATH_NATIVE="$${PYTHONPATH_NATIVE#:}" && \
  export LD_LIBRARY_PATH="$(build_prefix)/lib/:$(QT_LIBS_LIBS)" && \
  export PATH="$(host_prefix)/native/bin:$(host_prefix)/bin:$${PATH}" && \
  export PYTHONPATH="$${PYTHONPATH_NATIVE}:$${PYTHONPATH}" && \
  export PKG_CONFIG_SYSROOT_DIR=/ && \
  export PKG_CONFIG_LIBDIR="$(host_prefix)/lib/pkgconfig" && \
  export PKG_CONFIG_PATH="$(host_prefix)/lib/pkgconfig" && \
  env -u C_INCLUDE_PATH -u CPLUS_INCLUDE_PATH -u OBJC_INCLUDE_PATH -u OBJCPLUS_INCLUDE_PATH -u CPATH -u LIBRARY_PATH cmake --build . --parallel
endef

define $(package)_stage_cmds
  DESTDIR=$($(package)_staging_dir) cmake --install . --strip && \
  mkdir -p $($(package)_staging_dir)$(host_prefix)/plugins/platforms && \
  if test -f qtbase/plugins/platforms/libqwindows.a; then \
    cp qtbase/plugins/platforms/libqwindows.a $($(package)_staging_dir)$(host_prefix)/plugins/platforms/; \
  fi && \
  if test -f qtbase/plugins/platforms/qwindows.prl; then \
    cp qtbase/plugins/platforms/qwindows.prl $($(package)_staging_dir)$(host_prefix)/plugins/platforms/; \
  fi && \
  if test -f qtbase/plugins/platforms/libqdirect2d.a; then \
    cp qtbase/plugins/platforms/libqdirect2d.a $($(package)_staging_dir)$(host_prefix)/plugins/platforms/; \
  fi && \
  if test -f qtbase/plugins/platforms/qdirect2d.prl; then \
    cp qtbase/plugins/platforms/qdirect2d.prl $($(package)_staging_dir)$(host_prefix)/plugins/platforms/; \
  fi && \
  if test -d qtbase/lib/objects-Release; then \
    mkdir -p $($(package)_staging_dir)$(host_prefix)/lib && \
    cp -a qtbase/lib/objects-Release $($(package)_staging_dir)$(host_prefix)/lib/; \
  fi
endef

define $(package)_postprocess_cmds
  rm -f lib/lib*.la
endef
