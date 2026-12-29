# Capa de conexion entre core/ (cripto+almacenamiento, sin Qt) y la
# interfaz Qt Quick/QML. Solo se compila con -DCRUSADER_BUILD_APP=ON (ver
# CMakeLists.txt raiz) para no obligar a tener Qt6 instalado solo para
# trabajar en core/.

set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Quick QuickControls2 Network)

# Sin esta llamada, qt6_add_qml_module no deja el modulo QML en un estado
# que Android pueda resolver en tiempo de ejecucion (ver el mismo problema,
# ya diagnosticado, en templar/mk3/phone/CMakeLists.txt).
qt_standard_project_setup(REQUIRES 6.5)

if(POLICY QTP0001)
  qt_policy(SET QTP0001 NEW)
endif()

qt6_add_executable(crusader_app
  src/main.cpp
  src/VaultController.cpp
  src/PasswordEntryListModel.cpp
  src/EntryFilterProxyModel.cpp
  src/BiometricBridge.cpp
  src/AutoLocker.cpp
  src/SecretClipboard.cpp
  src/SyncConfig.cpp
  src/SyncConnection.cpp
  src/SyncController.cpp
)
target_include_directories(crusader_app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../protocol/include)
target_link_libraries(crusader_app PRIVATE
  crusader_core
  Qt6::Network
  Qt6::Quick
  Qt6::QuickControls2
)

if(WIN32)
  # Sin consola, y con icono en el .exe.
  set_target_properties(crusader_app PROPERTIES WIN32_EXECUTABLE TRUE)
  enable_language(RC)
  target_sources(crusader_app PRIVATE windows/crusader.rc)
endif()

if(ANDROID)
  # Manifest propio (android/AndroidManifest.xml) en vez del que genera Qt
  # por defecto -- para fijar el package id, el nombre visible y la Activity
  # propia (CrusaderActivity, que bloquea las capturas de pantalla).
  set_target_properties(crusader_app PROPERTIES
    QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
    QT_ANDROID_TARGET_SDK_VERSION 34
  )

  # Qt empaqueta su plugin TLS pero no OpenSSL, sin el que no hay conexion con
  # el servidor. Viene con el SDK que instala Qt (componente "Android OpenSSL",
  # https://github.com/KDAB/android_openssl).
  set(_openssl_root "${ANDROID_SDK_ROOT}/android_openssl/ssl_3/${CMAKE_ANDROID_ARCH_ABI}")
  if(NOT EXISTS "${_openssl_root}/libssl_3.so")
    message(FATAL_ERROR "No se encuentra OpenSSL para Android en ${_openssl_root}.")
  endif()
  set_property(TARGET crusader_app APPEND PROPERTY QT_ANDROID_EXTRA_LIBS
    "${_openssl_root}/libcrypto_3.so"
    "${_openssl_root}/libssl_3.so"
  )
endif()

# El "pragma Singleton" dentro de Theme.qml no basta por si solo -- sin
# esta propiedad, qt6_add_qml_module lo trata como un tipo instanciable
# normal (genera "Theme 1.0 qml/theme/Theme.qml" en el qmldir en vez de
# "singleton Theme 1.0 qml/theme/Theme.qml"), y Theme.background fallaria en
# tiempo de ejecucion.
set_source_files_properties(qml/theme/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE true)

qt6_add_qml_module(crusader_app
  URI Crusader
  VERSION 1.0
  QML_FILES
    qml/Main.qml
    qml/LoginPage.qml
    qml/SetupPage.qml
    qml/EntriesPage.qml
    qml/AddEntryPage.qml
    qml/EntryDetailPage.qml
    qml/SettingsPage.qml
    qml/SyncPage.qml
    qml/DesktopHome.qml
    qml/EntryRow.qml
    qml/AppBackground.qml
    qml/SyncIcon.qml
    qml/AppButton.qml
    qml/AppTextField.qml
    qml/AppDialog.qml
    qml/ColorPickerDialog.qml
    qml/theme/Theme.qml
  RESOURCES
    qml/assets/crusader_icon.png
    qml/assets/crusader_phone_background.png
    qml/assets/crusader_phone_background_blurred.png
    qml/assets/helmet.png
    qml/assets/helmet_blurred.png
)

if(NOT ANDROID)
  add_executable(crusader_app_security_tests
    tests/test_app_security.cpp
    src/VaultController.cpp
    src/PasswordEntryListModel.cpp
    src/EntryFilterProxyModel.cpp
    src/AutoLocker.cpp
    src/SecretClipboard.cpp
  )
  target_include_directories(crusader_app_security_tests PRIVATE src)
  target_link_libraries(crusader_app_security_tests PRIVATE crusader_core Qt6::Gui)
  add_test(NAME app_security_tests COMMAND crusader_app_security_tests)
  set_tests_properties(app_security_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Dos dispositivos contra el servidor de verdad: necesita compilar los dos.
if(NOT ANDROID AND CRUSADER_BUILD_SERVER)
  add_executable(crusader_app_sync_tests
    tests/test_sync.cpp
    src/VaultController.cpp
    src/PasswordEntryListModel.cpp
    src/EntryFilterProxyModel.cpp
    src/SyncConfig.cpp
    src/SyncConnection.cpp
    src/SyncController.cpp
  )
  target_include_directories(crusader_app_sync_tests PRIVATE src)
  target_link_libraries(crusader_app_sync_tests PRIVATE
    crusader_core crusader_server_lib Qt6::Gui Qt6::Network)
  add_test(NAME app_sync_tests COMMAND crusader_app_sync_tests)
  set_tests_properties(app_sync_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
