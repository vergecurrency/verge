package=native_qt
$(package)_version=6.12.1
$(package)_download_path=https://download.qt.io/official_releases/qt/6.12/$($(package)_version)/submodules
$(package)_file_name=qtbase-everywhere-src-$($(package)_version).tar.xz
$(package)_sha256_hash=cd837bb9fd631e20439a04eaa0c2f252f19ad92fdf5adf10229d0fbc2fab2d53
$(package)_qtsvg_file_name=qtsvg-everywhere-src-$($(package)_version).tar.xz
$(package)_qtsvg_sha256_hash=6a7157a9a0556a129ae6582c7fbe57a0d6c0b83083cfcbd38d5d4a93b30c46e1
$(package)_qtshadertools_file_name=qtshadertools-everywhere-src-$($(package)_version).tar.xz
$(package)_qtshadertools_sha256_hash=f8c5b9c91eca0927198918c537d1b4d515f96dc9a3b178a88a1ff1d2f85c7877
$(package)_qtdeclarative_file_name=qtdeclarative-everywhere-src-$($(package)_version).tar.xz
$(package)_qtdeclarative_sha256_hash=91853e52d7ba958bfd85ea46b5efcf4a3b28b02e7bcd0e7c97a7b797ed6d1ecc
ifneq ($(QT_SKIP_QTDECLARATIVE),1)
$(package)_extra_sources += $($(package)_qtsvg_file_name)
$(package)_extra_sources += $($(package)_qtshadertools_file_name)
$(package)_extra_sources += $($(package)_qtdeclarative_file_name)
endif

define $(package)_set_vars
$(package)_config_opts += -DBUILD_SHARED_LIBS=ON
$(package)_config_opts += -DCMAKE_INSTALL_PREFIX=$(build_prefix)/qt-host
$(package)_config_opts += -DINSTALL_LIBEXECDIR=$(build_prefix)/qt-host/bin
$(package)_config_opts += -DQT_BUILD_EXAMPLES=FALSE
$(package)_config_opts += -DQT_BUILD_TESTS=FALSE
$(package)_config_opts += -DQT_BUILD_TOOLS_BY_DEFAULT=ON
$(package)_config_opts += -DQT_BUILD_TOOLS_WHEN_CROSSCOMPILING=ON
$(package)_config_opts += -DQT_BUILD_QMLDEVTOOLS=ON
$(package)_config_opts += -DQT_GENERATE_SBOM=OFF
$(package)_config_opts += -DQT_FEATURE_dbus=OFF
$(package)_config_opts += -DQT_FEATURE_openssl=OFF
$(package)_config_opts += -DQT_FEATURE_printsupport=OFF
$(package)_config_opts += -DINPUT_opengl=desktop
$(package)_config_opts += -DQT_FEATURE_opengl=ON
$(package)_config_opts += -DQT_FEATURE_opengles2=OFF
$(package)_config_opts += -DQT_FEATURE_opengl_desktop=ON
$(package)_config_opts += -G Ninja
endef

define $(package)_extract_cmds
  mkdir -p $($(package)_extract_dir) && \
  echo "$($(package)_sha256_hash)  $($(package)_source)" > $($(package)_extract_dir)/.$($(package)_file_name).hash && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,echo "$($(package)_qtsvg_sha256_hash)  $($(package)_source_dir)/$($(package)_qtsvg_file_name)" >> $($(package)_extract_dir)/.$($(package)_file_name).hash) && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,echo "$($(package)_qtshadertools_sha256_hash)  $($(package)_source_dir)/$($(package)_qtshadertools_file_name)" >> $($(package)_extract_dir)/.$($(package)_file_name).hash) && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,echo "$($(package)_qtdeclarative_sha256_hash)  $($(package)_source_dir)/$($(package)_qtdeclarative_file_name)" >> $($(package)_extract_dir)/.$($(package)_file_name).hash) && \
  $(build_SHA256SUM) -c $($(package)_extract_dir)/.$($(package)_file_name).hash && \
  mkdir qtbase && \
  $(build_TAR) --no-same-owner --strip-components=1 -xf $($(package)_source) -C qtbase && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,mkdir qtsvg && $(build_TAR) --no-same-owner --strip-components=1 -xf $($(package)_source_dir)/$($(package)_qtsvg_file_name) -C qtsvg) && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,mkdir qtshadertools && $(build_TAR) --no-same-owner --strip-components=1 -xf $($(package)_source_dir)/$($(package)_qtshadertools_file_name) -C qtshadertools) && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,mkdir qtdeclarative && $(build_TAR) --no-same-owner --strip-components=1 -xf $($(package)_source_dir)/$($(package)_qtdeclarative_file_name) -C qtdeclarative)
endef

define $(package)_fetch_cmds
$(call fetch_file,$(package),$($(package)_download_path),$($(package)_download_file),$($(package)_file_name),$($(package)_sha256_hash)) && \
$(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,$(call fetch_file,$(package),$($(package)_download_path),$($(package)_qtsvg_file_name),$($(package)_qtsvg_file_name),$($(package)_qtsvg_sha256_hash))) && \
$(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,$(call fetch_file,$(package),$($(package)_download_path),$($(package)_qtshadertools_file_name),$($(package)_qtshadertools_file_name),$($(package)_qtshadertools_sha256_hash))) && \
$(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),true,$(call fetch_file,$(package),$($(package)_download_path),$($(package)_qtdeclarative_file_name),$($(package)_qtdeclarative_file_name),$($(package)_qtdeclarative_sha256_hash)))
endef

define $(package)_config_cmds
  cp $(PATCHES_PATH)/qt/root_CMakeLists.txt CMakeLists.txt && \
  $(if $(filter 1,$(QT_SKIP_QTDECLARATIVE)),sed -i 's|qtbase;qtsvg;qtshadertools;qtdeclarative;qtwebsockets;qtwebengine|qtbase|' CMakeLists.txt,sed -i 's|qtbase;qtsvg;qtshadertools;qtdeclarative;qtwebsockets;qtwebengine|qtbase;qtsvg;qtshadertools;qtdeclarative|' CMakeLists.txt) && \
  cmake -S . -B . $($(package)_config_opts)
endef

define $(package)_build_cmds
  cmake --build . --parallel
endef

define $(package)_stage_cmds
  DESTDIR=$($(package)_staging_dir) cmake --install . --strip
endef
