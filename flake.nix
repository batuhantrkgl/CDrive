{
  description = "Ultra-lightweight pure C99 CLI for Google Drive";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      supportedSystems = [
        "x86_64-linux"
        "aarch64-linux"
        "x86_64-darwin"
        "aarch64-darwin"
      ];
      forAllSystems = nixpkgs.lib.genAttrs supportedSystems;
    in
    {
      packages = forAllSystems (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in
        {
          default = pkgs.stdenv.mkDerivation {
            pname = "cdrive";
            version = "1.4.0";
            src = ./.;

            nativeBuildInputs = [ pkgs.pkg-config ];
            buildInputs = [ pkgs.curl pkgs.json_c ];

            makeFlags = [
              "PREFIX=$(out)"
              "BINDIR=$(out)/bin"
              "MANDIR=$(out)/share/man"
            ];

            installPhase = ''
              runHook preInstall
              make install PREFIX=$out BINDIR=$out/bin MANDIR=$out/share/man
              runHook postInstall
            '';

            meta = with pkgs.lib; {
              description = "Ultra-lightweight pure C99 Google Drive CLI";
              homepage = "https://github.com/batuhantrkgl/CDrive";
              license = licenses.mit;
              platforms = supportedSystems;
              mainProgram = "cdrive";
            };
          };
        });

      apps = forAllSystems (system: {
        default = {
          type = "app";
          program = "${self.packages.${system}.default}/bin/cdrive";
        };
      });
    };
}
