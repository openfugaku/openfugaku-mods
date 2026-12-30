{ pkgs ?
    let
      locked = (builtins.fromJSON (builtins.readFile ../../../flake.lock)).nodes.nixpkgs.locked;
    in import (builtins.fetchTarball {
      url = "https://github.com/${locked.owner}/${locked.repo}/archive/${locked.rev}.tar.gz";
      sha256 = locked.narHash;
    }) { },
  hostTools ?
    let
      locked = (builtins.fromJSON (builtins.readFile ../../../flake.lock)).nodes.development.locked;
    in import (builtins.fetchTarball {
      url = "https://github.com/${locked.owner}/${locked.repo}/archive/${locked.rev}.tar.gz";
      sha256 = locked.narHash;
    }) { }
}:

let
  inherit (pkgs) lib;
  stdenv = pkgs.gcc13Stdenv;
  target = "arm-linux-gnueabi";
  hostFlags = "-O2 -std=gnu89 -fcommon -fno-strict-aliasing -fwrapv -Wno-error";
  hostCxxFlags = "-O2 -std=gnu++98 -fno-strict-aliasing -fwrapv -Wno-error";
  shared = ../macos;
  configCommit = "00b15927496058d23e6258a28d8996f87cf1f191";
  configGuess = pkgs.fetchurl {
    url = "https://raw.githubusercontent.com/chipp/gnu-config/${configCommit}/config.guess";
    sha256 = "e3d148130e9151735f8b9a8e69a70d06890ece51468a9762eb7ac0feddddcc2f";
  };
  configSub = pkgs.fetchurl {
    url = "https://raw.githubusercontent.com/chipp/gnu-config/${configCommit}/config.sub";
    sha256 = "11c54f55c3ac99e5d2c3dc2bb0bcccbf69f8223cc68f6b2438daa806cf0d16d8";
  };
  gccHashes = {
    "4.6.4" = "35af16afa0b67af9b8eb15cafb76d2bc5f568540552522f5dc2c88dd45d977e8";
    "4.6.3" = "e8f5853d4eec2f5ebaf8a72ae4d53c436aacf98153b2499f8635b48c4718a093";
    "4.5.4" = "eef3f0456db8c3d992cbb51d5d32558190bc14f3bc19383dd93acc27acc6befc";
    "4.4.7" = "5ff75116b8f763fa0fb5621af80fc6fb3ea0f1b1a57520874982f03f26cd607f";
    "4.7.4" = "92e61c6dc3a0a449e62d72a38185fda550168a86702dea07125ebd3ec3996282";
  };
  common = {
    nativeBuildInputs = [ pkgs.gnumake pkgs.gawk pkgs.bison pkgs.flex ];
    hardeningDisable = [ "all" ];
    enableParallelBuilding = true;
    dontStrip = true;
    strictDeps = true;
    LC_ALL = "C";
    LANG = "C";
    CFLAGS = hostFlags;
    CXXFLAGS = hostCxxFlags;
    MAKEINFO = "true";
    dontUpdateAutotoolsGnuConfigScripts = true;
    meta.platforms = [ "x86_64-linux" "aarch64-linux" ];
    postPatch = ''
      cp ${configGuess} config.guess
      cp ${configSub} config.sub
      chmod +x config.guess config.sub
    '';
  };
  prepareBuild = stableSort: ''
    export CC=${stdenv.cc}/bin/cc CXX=${stdenv.cc}/bin/c++
    export CFLAGS='${hostFlags}' CXXFLAGS='${hostCxxFlags}'
    export CC_FOR_BUILD="$CC" CFLAGS_FOR_BUILD="$CFLAGS"
    export LDFLAGS=""
    sourceDirectory="$PWD"
    mkdir ../build
    cd ../build
    ${lib.optionalString stableSort ''
      "$CC" $CFLAGS -c ${shared}/host-qsort.c -o "$TMPDIR/host-qsort.o"
      export LDFLAGS="$TMPDIR/host-qsort.o"
    ''}
  '';
  binutils = stdenv.mkDerivation (common // {
    pname = "camera-binutils";
    version = "2.24";
    src = pkgs.fetchurl {
      url = "https://ftp.gnu.org/gnu/binutils/binutils-2.24.tar.bz2";
      sha256 = "e5e8c5be9664e7f7f96e0d09919110ab5ad597794f5b1809871177a0f0f14137";
    };
    configurePhase = ''
      runHook preConfigure
      ${prepareBuild true}
      "$sourceDirectory/configure" --build=${stdenv.buildPlatform.config} \
        --host=${stdenv.hostPlatform.config} --target=${target} --prefix="$out" \
        --disable-nls --disable-werror MAKEINFO=true \
        CC="$CC" CFLAGS="$CFLAGS" LDFLAGS="$LDFLAGS"
      runHook postConfigure
    '';
    buildPhase = ''
      runHook preBuild
      make -j"$NIX_BUILD_CORES" MAKEINFO=true LDFLAGS="$LDFLAGS"
      runHook postBuild
    '';
    installPhase = ''
      runHook preInstall
      make install MAKEINFO=true LDFLAGS="$LDFLAGS"
      runHook postInstall
    '';
    doInstallCheck = true;
    installCheckPhase = ''
      "$out/bin/${target}-ld" --version
      "$out/bin/${target}-as" --version
      "$out/bin/${target}-objcopy" --version
      "$CC" $CFLAGS ${shared}/host-qsort.c ${shared}/test-host-qsort.c -o test-host-qsort
      ./test-host-qsort
    '';
  });
  gcc = lib.mapAttrs (version: sha256: stdenv.mkDerivation (common // {
    pname = "camera-gcc";
    inherit version;
    src = pkgs.fetchurl {
      url = "https://ftp.gnu.org/gnu/gcc/gcc-${version}/gcc-${version}.tar.bz2";
      inherit sha256;
    };
    patches = [
      (shared + "/patches/gcc-darwin-arm64-host.patch")
      (shared + "/patches/gcc-darwin-arm64-generator-abi.patch")
      (shared + "/patches/gcc-generator-callbacks.patch")
    ] ++ lib.optionals (version == "4.6.3") [
      ./patches/gcc-4.6.3-ira-object-iterator.patch
    ];
    buildInputs = [ pkgs.gmp pkgs.mpfr pkgs.libmpc ];
    configurePhase = ''
      runHook preConfigure
      ${prepareBuild (version == "4.4.7")}
      "$sourceDirectory/configure" --build=${stdenv.buildPlatform.config} \
        --host=${stdenv.hostPlatform.config} --target=${target} --prefix="$out" \
        --enable-languages=c --disable-nls --disable-multilib --disable-libssp --disable-lto \
        --disable-bootstrap --without-headers --with-gnu-as --with-gnu-ld \
        --with-as=${binutils}/bin/${target}-as --with-ld=${binutils}/bin/${target}-ld \
        --with-gmp-include=${lib.getDev pkgs.gmp}/include --with-gmp-lib=${lib.getLib pkgs.gmp}/lib \
        --with-mpfr-include=${lib.getDev pkgs.mpfr}/include --with-mpfr-lib=${lib.getLib pkgs.mpfr}/lib \
        --with-mpc-include=${lib.getDev pkgs.libmpc}/include --with-mpc-lib=${lib.getLib pkgs.libmpc}/lib \
        MAKEINFO=true \
        CC="$CC" CXX="$CXX" CFLAGS="$CFLAGS" CXXFLAGS="$CXXFLAGS" \
        LDFLAGS="''${LDFLAGS:-}"
      runHook postConfigure
    '';
    buildPhase = ''
      runHook preBuild
      make -j"$NIX_BUILD_CORES" all-gcc MAKEINFO=true LDFLAGS="''${LDFLAGS:-}"
      runHook postBuild
    '';
    installPhase = ''
      runHook preInstall
      make install-gcc MAKEINFO=true LDFLAGS="''${LDFLAGS:-}"
      runHook postInstall
    '';
    doInstallCheck = true;
    installCheckPhase = ''
      bash ${./smoke.sh} "$out/bin/${target}-gcc" ${binutils}/bin/${target}-
      ${lib.optionalString (version == "4.4.7") ''
        "$CC" $CFLAGS ${shared}/host-qsort.c ${shared}/test-host-qsort.c -o test-host-qsort
        ./test-host-qsort
      ''}
    '';
  })) gccHashes;
  toolchain = versions: pkgs.runCommand "camera-linux-toolchain-${lib.concatStringsSep "-" versions}" { } ''
    mkdir -p "$out/bin"
    ln -s ${binutils} "$out/binutils"
    ln -s ${hostTools.ninja}/bin/ninja "$out/bin/ninja"
    ln -s ${hostTools.ccache}/bin/ccache "$out/bin/ccache"
    ${lib.concatMapStringsSep "\n" (version: ''
      ln -s ${gcc.${version}} "$out/gcc-${version}"
    '') versions}
  '';
in
assert builtins.elem stdenv.hostPlatform.system [ "x86_64-linux" "aarch64-linux" ];
{
  default = toolchain [ "4.6.4" ];
  all = toolchain [ "4.6.4" "4.6.3" "4.5.4" "4.4.7" "4.7.4" ];
  binutils = toolchain [ ];
} // lib.mapAttrs' (version: _: lib.nameValuePair
  "toolchain-${lib.replaceStrings [ "." ] [ "_" ] version}"
  (toolchain [ version ])) gccHashes
