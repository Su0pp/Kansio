{
  lib,
  stdenv,
  cmake,
  ninja,
  pkg-config,
  qt6,
  kdePackages,
  glib,
  libarchive,
  nerd-fonts,

  # Programs Kansio uses for some features. Your own come first, if you have them.
  _7zz,
  ffmpeg-headless,
  ffmpegthumbnailer,
  gitMinimal,
  poppler-utils,
  squashfsTools,
  extraPrograms ? [ ],

  withTests ? false,
}:

let
  programs = [
    _7zz # archives with a password
    ffmpeg-headless # details of music and videos
    ffmpegthumbnailer
    gitMinimal
    poppler-utils # PDF thumbnails
    squashfsTools # icons of AppImages
  ]
  ++ extraPrograms;
  iconFont = "${nerd-fonts.jetbrains-mono}/share/fonts/truetype/NerdFonts/JetBrainsMono";
  fonts = [
    "${iconFont}/JetBrainsMonoNerdFont-Regular.ttf"
    "${iconFont}/JetBrainsMonoNerdFont-Medium.ttf"
    "${iconFont}/JetBrainsMonoNerdFont-Bold.ttf"
  ];
in
stdenv.mkDerivation {
  pname = "kansio";
  version = builtins.head (
    builtins.match ".*project\\(kansio VERSION ([0-9.]+).*" (builtins.readFile ../CMakeLists.txt)
  );

  src = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions [
      ../CMakeLists.txt
      ../data
      ../qml
      ../shaders
      ../src
      ../tests
    ];
  };

  strictDeps = true;
  nativeBuildInputs = [
    cmake
    ninja
    pkg-config
    qt6.wrapQtAppsHook
  ];
  buildInputs = [
    glib
    libarchive
    qt6.qtbase
    qt6.qtdeclarative
    qt6.qtimageformats # WebP and more
    qt6.qtmultimedia # playing in Quick Look
    qt6.qtsvg
    qt6.qtwayland
    kdePackages.kimageformats # AVIF, HEIC, JPEG XL and more
  ];

  cmakeFlags = [ (lib.cmakeBool "KANSIO_TESTS" withTests) ];
  doCheck = withTests;
  nativeCheckInputs = [
    _7zz
    gitMinimal
  ];
  preCheck = ''
    export HOME=$TMPDIR QT_QPA_PLATFORM=offscreen
    export QT_PLUGIN_PATH=${qt6.qtbase}/${qt6.qtbase.qtPluginPrefix}
  '';

  qtWrapperArgs = [
    "--set"
    "KANSIO_FONTS"
    (lib.concatStringsSep ":" fonts)
    "--suffix"
    "PATH"
    ":"
    (lib.makeBinPath programs)
  ];

  # Better to notice now than when a picker doesn't open
  doInstallCheck = true;
  installCheckPhase = ''
    runHook preInstallCheck
    for f in ${lib.escapeShellArgs fonts} \
      $out/share/applications/kansio.desktop \
      $out/share/xdg-desktop-portal/portals/kansio.portal \
      $out/share/dbus-1/services/org.freedesktop.impl.portal.desktop.kansio.service \
      $out/lib/systemd/user/kansio-portal.service; do
      test -e "$f" || { echo "$f is missing"; exit 1; }
    done
    grep -q "ExecStart=$out/bin/kansio --portal" $out/lib/systemd/user/kansio-portal.service
    $out/bin/kansio --version
    QT_QPA_PLATFORM=offscreen HOME=$TMPDIR $out/bin/kansio --help
    runHook postInstallCheck
  '';

  meta = {
    description = "File manager in Tokyo Night colours";
    homepage = "https://github.com/Su0pp/Kansio";
    license = lib.licenses.gpl3Only;
    mainProgram = "kansio";
    platforms = [
      "x86_64-linux"
      "aarch64-linux"
    ];
  };
}
