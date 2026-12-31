{
  description = "Quill · Markdown writing on Wayland";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  inputs.rune = {
    url = "github:anomalyco/rune/39ea7cfc33d755bbb93afb1bf2f3effddc081d7d";
    flake = false;
  };
  outputs = { self, nixpkgs, rune }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      inherit (pkgs) lib;
      blood = pkgs.stdenv.mkDerivation rec {
        pname = "blood";
        version = "0.0.19";
        src = pkgs.fetchurl {
          url = "https://github.com/anomalyco/blood/releases/download/v${version}/blood-${version}-linux-x86_64.tar.gz";
          hash = "sha256-HtnBoi8mpd4EkBoM0qxOXchvx03BFRIx0wzAH4ihucg=";
        };
        sourceRoot = ".";
        dontConfigure = true;
        dontBuild = true;
        dontStrip = true;
        nativeBuildInputs = [ pkgs.autoPatchelfHook ];
        installPhase = ''
          mkdir -p $out/bin
          cp -r blood blood-dev share $out/bin/
          install -Dm644 -t $out/share/doc/blood LICENSE THIRD-PARTY-NOTICES.md UNICODE-LICENSE.txt
        '';
      };
      std = pkgs.stdenv.mkDerivation {
        pname = "blood-std";
        inherit (blood) version;
        src = pkgs.fetchzip {
          url = "https://codeload.github.com/anomalyco/blood/tar.gz/refs/tags/v${blood.version}";
          extension = "tar.gz";
          hash = "sha256-fkkoHXXP4HP/PY4C1gzUXuVzPj5fdqMgUkXZyRf23iE=";
        };
        nativeBuildInputs = [ blood pkgs.clang ];
        dontFixup = true;
        buildCommand = ''
          export HOME=$TMPDIR BLOOD_CC=${pkgs.clang}/bin/clang
          cd $src
          blood build --std-store "$out"
        '';
      };
      app = pkgs.stdenv.mkDerivation {
        pname = "quill";
        version = "0.1.0";
        src = lib.cleanSource ./.;
        nativeBuildInputs = with pkgs; [ blood clang pkg-config qt6.wrapQtAppsHook rustc ];
        RUNE_MD = "${rune}/crates/rune-markdown/src/lib.rs";
        buildInputs = with pkgs; [ qt6.qtbase qt6.qtwayland ];
        qtWrapperArgs = [ "--set" "QT_QPA_PLATFORMTHEME" "xdgdesktopportal" ];
        BLOOD_STD_STORE = std;
        BLOOD_CC = "${pkgs.clang}/bin/clang";
        preBuild = "export HOME=$TMPDIR";
        doCheck = true;
        enableParallelBuilding = true;
        installFlags = [ "PREFIX=$(out)" ];
        postInstall = ''
          install -Dm644 ${rune}/LICENSE $out/share/doc/quill/Rune-LICENSE
          install -Dm644 -t $out/share/doc/quill ${blood}/share/doc/blood/*
        '';
        meta = {
          mainProgram = "quill";
          description = "A quiet, modal Markdown editor";
          platforms = [ system ];
        };
      };
    in {
      packages.${system} = { default = app; quill = app; };
      checks.${system}.default = app;
      devShells.${system}.default = pkgs.mkShell {
        inputsFrom = [ app ];
        inherit (app) BLOOD_STD_STORE BLOOD_CC RUNE_MD;
        packages = [ pkgs.clang-tools ];
      };
    };
}
